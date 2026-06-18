#include "wifi_service.h"

#include <esp_event.h>
#include <esp_sntp.h>
#include <freertos/FreeRTOS.h>
#include <lwip/ip4_addr.h>
#include <string.h>
#include <sys/_types.h>

#include "config_service.h"
#include "esp_wifi_types_generic.h"
#include "http_service.h"
#include "system_console.h"

/* ********************************************************** */
extern uint32_t DEV_FW;

#define SNTP_SYNC_INTERVAL_MS (60 * 60 * 1000) /* Период автосинхронихации 1 час */
static bool s_time_synced = false;

/* The event group allows multiple bits for each event, but we only care about two events:
 * - we are connected to the AP with an IP
 * - we failed to connect after the maximum amount of retries */
#define WIFI_RECONNECT_BIT     BIT0
#define WIFI_CHANGE_MODE_BIT   BIT1

/* Максимальное число переподключений к точке доступа */
#define WIFI_STA_MAXIMUM_RETRY 10

/* Контекст компонента */
typedef struct {
  TaskHandle_t manager_task;
  wifi_mode_t  current_mode;
  esp_netif_t* netif_sta;
  esp_netif_t* netif_ap;
  bool         initialized;
} wifi_service_ctx_t;

static wifi_service_ctx_t           wifi_service                = {0};
static esp_event_handler_instance_t wifi_event_handler_instance = NULL;
static esp_event_handler_instance_t ip_event_handler_instance   = NULL;
/* Группа событий FreeRTOS для оповещения о требуемом действии */
static EventGroupHandle_t s_wifi_event_group;
/* Счетчик переподключений к точке доступа */
static int s_retry_num = 0;

/* ********************************************************** */
/* Преобразование wifi_mode_t в строку */
static const char* wifi_mode_to_string(wifi_mode_t mode) {
  switch(mode) {
    case WIFI_MODE_NULL: return "WIFI_MODE_NULL";
    case WIFI_MODE_STA: return "WIFI_MODE_STA";
    case WIFI_MODE_AP: return "WIFI_MODE_AP";
    case WIFI_MODE_APSTA: return "WIFI_MODE_APSTA";
    case WIFI_MODE_NAN: return "WIFI_MODE_NAN";
    case WIFI_MODE_MAX: return "WIFI_MODE_MAX";
    default: return "UNKNOWN";
  }
}

/* ********************************************************** */
/* Проверка сетевого подключения (WiFi + IP) */
bool Check_Network_Connection(void) {
  wifi_ap_record_t ap_info;
  if(esp_wifi_sta_get_ap_info(&ap_info) != ESP_OK) return false;
  esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if(!netif) return false;
  esp_netif_ip_info_t ip_info;
  if(esp_netif_get_ip_info(netif, &ip_info) != ESP_OK) return false;
  return (ip_info.ip.addr != 0);
}

/* ********************************************************** */
/* Колбэк синхронизации времени */
static void sntp_sync_time_cb(struct timeval* tv) {
  s_time_synced = true;
  time_t    now = time(NULL);
  struct tm time_info;
  localtime_r(&now, &time_info);
  char time_str[64];
  strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
  SC_LOG_I("SNTP Sync", "Time Synchronized: %s", time_str);
  esp_sntp_set_sync_interval(SNTP_SYNC_INTERVAL_MS);
}

/* Инициализация SNTP */
void WiFi_Init_SNTP(void) {
  wifi_mode_t mode;
  if(esp_wifi_get_mode(&mode) != ESP_OK || (mode != WIFI_MODE_STA && mode != WIFI_MODE_APSTA)) {
    return SC_LOG_W("SNTP Init", "SNTP Not Available In Current Mode");
  }
  WiFi_Deinit_SNTP();
  static bool tz_set = false;
  if(!tz_set) {
    setenv("TZ", "UTC-3", 1);
    tzset();
    tz_set = true;
  }
  sntp_set_time_sync_notification_cb(sntp_sync_time_cb);
  esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_setservername(1, "europe.pool.ntp.org");
  esp_sntp_set_sync_interval(5000);
  esp_sntp_set_sync_mode(SNTP_SYNC_MODE_IMMED);
  esp_sntp_init();
  SC_LOG_I("SNTP Init", "");
}

/* Деинициализация SNTP */
void WiFi_Deinit_SNTP(void) {
  sntp_sync_status_t sync_status = sntp_get_sync_status();
  if(sync_status != SNTP_SYNC_STATUS_RESET || s_time_synced) {
    esp_sntp_stop();
    s_time_synced = false;
    SC_LOG_I("SNTP DeInit", "");
  } else SC_LOG_D("SNTP DeInit", "SNTP Not Running, Skipping");
}

/* Получить локальное время */
esp_err_t WiFi_Get_Local_Time(struct tm* time_info) {
  if(time_info == NULL) return ESP_ERR_INVALID_ARG;
  if(!s_time_synced) return ESP_ERR_NOT_FOUND;
  time_t now = time(NULL);
  if(now < 0) return ESP_FAIL;
  struct tm* tm_info = localtime(&now);
  if(tm_info == NULL) return ESP_FAIL;
  *time_info = *tm_info;
  return ESP_OK;
}

/* ********************************************************** */
/* ********************************************************** */
/* Применяем настройки STA */
static esp_err_t wifi_apply_sta_config(void) {
  wifi_config_t wifi_config = {0};
  strlcpy((char*) wifi_config.sta.ssid, mcfg.StaSSID, sizeof(wifi_config.sta.ssid));
  if(strlen(mcfg.StaPSK) >= 8 && strlen(mcfg.StaPSK) <= 63) {
    strlcpy((char*) wifi_config.sta.password, mcfg.StaPSK, sizeof(wifi_config.sta.password));
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
  } else {
    wifi_config.sta.password[0]        = '\0';
    wifi_config.sta.threshold.authmode = WIFI_AUTH_OPEN;
  }
  esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
  if(err != ESP_OK) SC_LOG_W("WiFi Apply STA Config", "Warning: %s", esp_err_to_name(err));
  if(mcfg.IPMode == WIFI_STA_IP_STATIC && wifi_service.netif_sta != NULL) {
    esp_netif_dhcpc_stop(wifi_service.netif_sta);
    esp_netif_ip_info_t ip_info;
    ip_info.ip.addr      = ipaddr_addr(mcfg.StaIP);
    ip_info.netmask.addr = ipaddr_addr(mcfg.StaMS);
    ip_info.gw.addr      = ipaddr_addr(mcfg.StaGW);
    esp_netif_set_ip_info(wifi_service.netif_sta, &ip_info);

    esp_netif_dns_info_t dns_info;
    dns_info.ip.u_addr.ip4.addr = ipaddr_addr("8.8.8.8");
    dns_info.ip.type            = ESP_IPADDR_TYPE_V4;
    esp_netif_set_dns_info(wifi_service.netif_sta, ESP_NETIF_DNS_MAIN, &dns_info);
  }
  return err;
}

/* Применяем настройки AP */
static esp_err_t wifi_apply_ap_config(void) {
  if(wifi_service.netif_ap == NULL) return ESP_ERR_INVALID_STATE;
  wifi_config_t wifi_config = {0};
  strlcpy((char*) wifi_config.ap.ssid, mcfg.ApSSID, sizeof(wifi_config.ap.ssid));
  if(strlen(mcfg.ApPSK) > 0) {
    strlcpy((char*) wifi_config.ap.password, mcfg.ApPSK, sizeof(wifi_config.ap.password));
    wifi_config.ap.authmode = WIFI_AUTH_WPA_WPA2_PSK;
  } else {
    wifi_config.ap.password[0] = '\0';
    wifi_config.ap.authmode    = WIFI_AUTH_OPEN;
  }
  wifi_config.ap.channel        = 7;
  wifi_config.ap.max_connection = 3;
  esp_err_t err                 = esp_wifi_set_config(WIFI_IF_AP, &wifi_config);
  if(err != ESP_OK) SC_LOG_W("WiFi Apply AP Config", "Warning: %s", esp_err_to_name(err));
  esp_netif_ip_info_t ap_info;
  ap_info.ip.addr      = ipaddr_addr(mcfg.ApIP);
  ap_info.netmask.addr = ipaddr_addr(mcfg.ApMS);
  ap_info.gw.addr      = ipaddr_addr(mcfg.ApGW);
  esp_netif_dhcps_stop(wifi_service.netif_ap);
  esp_netif_set_ip_info(wifi_service.netif_ap, &ap_info);
  if(mcfg.CapPortal == 1) {
    char uri[32];
    snprintf(uri, sizeof(uri), "http://%s", mcfg.ApIP);
    esp_netif_dhcps_option(wifi_service.netif_ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, uri, strlen(uri));
  }
  esp_netif_dhcps_start(wifi_service.netif_ap);
  return err;
}

/* Полная очистка ресурсов */
static esp_err_t wifi_full_cleanup(void) {
  vTaskDelay(pdMS_TO_TICKS(50));
  wifi_mode_t mode;
  if(esp_wifi_get_mode(&mode) != ESP_OK) mode = WIFI_MODE_NULL;
  if(mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  esp_err_t err = esp_wifi_stop();
  if(err != ESP_OK && err != ESP_ERR_WIFI_NOT_STARTED && err != ESP_ERR_WIFI_NOT_INIT)
    SC_LOG_W("WiFi Cleanup", "esp_wifi_stop: %s", esp_err_to_name(err));
  vTaskDelay(pdMS_TO_TICKS(100));
  if(wifi_event_handler_instance != NULL) {
    esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler_instance);
    wifi_event_handler_instance = NULL;
  }
  if(ip_event_handler_instance != NULL) {
    esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, ip_event_handler_instance);
    ip_event_handler_instance = NULL;
  }
  vTaskDelay(pdMS_TO_TICKS(100));
  if((mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) && wifi_service.netif_sta != NULL) {
    esp_netif_destroy(wifi_service.netif_sta);
    wifi_service.netif_sta = NULL;
  }
  if((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) && wifi_service.netif_ap != NULL) {
    esp_netif_destroy(wifi_service.netif_ap);
    wifi_service.netif_ap = NULL;
  }
  vTaskDelay(pdMS_TO_TICKS(100));
  esp_wifi_set_mode(WIFI_MODE_NULL);
  err = esp_wifi_deinit();
  if(err != ESP_OK && err != ESP_ERR_WIFI_NOT_INIT) SC_LOG_W("WiFi Cleanup", "esp_wifi_deinit: %s", esp_err_to_name(err));
  vTaskDelay(pdMS_TO_TICKS(100));
  wifi_service.current_mode = WIFI_MODE_NULL;
  s_retry_num               = 0;
  SC_LOG_D("WiFi Cleanup", "Cleanup Completed");
  return ESP_OK;
}

/* Обработчик событий WiFi */
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  /* Проверка: если бит смены режима установлен - пропускаем событие */
  EventBits_t current_bits = xEventGroupGetBits(s_wifi_event_group);
  if(current_bits & WIFI_CHANGE_MODE_BIT) return;
  if(event_base == WIFI_EVENT) {
    switch(event_id) {
      case WIFI_EVENT_STA_START: {
        SC_LOG_I("WiFi Event", "STA Started");
        esp_wifi_connect();
        break;
      }
      case WIFI_EVENT_STA_CONNECTED: {
        SC_LOG_I("WiFi Event", "STA Connected");
        s_retry_num = 0;
        break;
      }
      case WIFI_EVENT_STA_DISCONNECTED: {
        wifi_event_sta_disconnected_t* event = (wifi_event_sta_disconnected_t*) event_data;
        SC_LOG_W("WiFi Event", "STA Disconnected, Reason: %d", event->reason);
        if(event->reason == WIFI_REASON_ASSOC_LEAVE) return SC_LOG_I("WiFi Event", "Association Leave - No Auto Reconnect");
        if(s_retry_num < WIFI_STA_MAXIMUM_RETRY) {
          esp_wifi_connect();
          s_retry_num++;
          SC_LOG_W("WiFi Event", "Retry to connect to the AP");
        } else {
          SC_LOG_E("WiFi Event", "Max Reconnect Attempts Reached");
          if(mcfg.CapPortal != 1 && mcfg.WiFiMode != WIFI_MODE_APSTA) {
            mcfg.CapPortal = 1;
            mcfg.WiFiMode  = WIFI_MODE_APSTA;
            Config_Save_NVS("CFG");
            Restart_Device();
          }
          wifi_service.current_mode = mcfg.WiFiMode;
          xEventGroupSetBits(s_wifi_event_group, WIFI_RECONNECT_BIT);
        }
        break;
      }
      case WIFI_EVENT_AP_START: SC_LOG_I("WiFi Event", "AP Started"); break;
      case WIFI_EVENT_AP_STOP: SC_LOG_I("WiFi Event", "AP Stopped"); break;
      case WIFI_EVENT_AP_STACONNECTED: {
        wifi_event_ap_staconnected_t* event = (wifi_event_ap_staconnected_t*) event_data;
        SC_LOG_I("WiFi Event", "Station Connected, AID: %d", event->aid);
        break;
      }
      case WIFI_EVENT_AP_STADISCONNECTED: {
        wifi_event_ap_stadisconnected_t* event = (wifi_event_ap_stadisconnected_t*) event_data;
        SC_LOG_I("WiFi Event", "Station Disconnected, AID: %d", event->aid);
        break;
      }
    }
  } else if(event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    wifi_mode_t mode;
    if(esp_wifi_get_mode(&mode) != ESP_OK) return;
    if(mode == WIFI_MODE_APSTA) {
      ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
      snprintf(mcfg.StaIP, sizeof(mcfg.StaIP), IPSTR, IP2STR(&event->ip_info.ip));
      snprintf(mcfg.StaMS, sizeof(mcfg.StaMS), IPSTR, IP2STR(&event->ip_info.netmask));
      snprintf(mcfg.StaGW, sizeof(mcfg.StaGW), IPSTR, IP2STR(&event->ip_info.gw));
      mcfg.CapPortal = 0;
      mcfg.WiFiMode  = WIFI_MODE_STA;
      update_module_list(IFACE_ROOT_MODULE, mcfg.StaIP, mcfg.DevSN, mcfg.DevName, DEV_FW, NULL);
      SC_LOG_I("WiFi Event", "Got IP");
      Restart_Device();
    } else {
      WiFi_Init_SNTP();
      ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
      snprintf(mcfg.StaIP, sizeof(mcfg.StaIP), IPSTR, IP2STR(&event->ip_info.ip));
      snprintf(mcfg.StaMS, sizeof(mcfg.StaMS), IPSTR, IP2STR(&event->ip_info.netmask));
      snprintf(mcfg.StaGW, sizeof(mcfg.StaGW), IPSTR, IP2STR(&event->ip_info.gw));
      update_module_list(IFACE_ROOT_MODULE, mcfg.StaIP, mcfg.DevSN, mcfg.DevName, DEV_FW, NULL);
    }
    s_retry_num = 0;
    SC_LOG_I("WiFi Event", "Got IP: %s, MS: %s, GW: %s", mcfg.StaIP, mcfg.StaMS, mcfg.StaGW);
  }
}

/* Изменить режим работы WiFi */
static esp_err_t wifi_perform_mode_change(void) {
  wifi_mode_t target_mode = WIFI_MODE_NULL;
  target_mode             = wifi_service.current_mode;
  SC_LOG_I("WiFi Mode Change", "New Mode: %s", wifi_mode_to_string(target_mode));
  if(target_mode == WIFI_MODE_NULL) {
    SC_LOG_I("WiFi Mode Change", "Disabling WiFi");
    WiFi_Deinit_SNTP();
    return wifi_full_cleanup();
  }
  wifi_full_cleanup();
  esp_err_t err = esp_netif_init();
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Mode Change", "Failed esp_netif_init: %s", esp_err_to_name(err));
    return err;
  }
  if(target_mode == WIFI_MODE_STA || target_mode == WIFI_MODE_APSTA) {
    wifi_service.netif_sta = esp_netif_create_default_wifi_sta();
    if(wifi_service.netif_sta == NULL) {
      SC_LOG_E("WiFi Mode Change", "Failed Create STA netif");
      wifi_full_cleanup();
      return ESP_FAIL;
    }
    esp_netif_set_hostname(wifi_service.netif_sta, mcfg.HostName);
  }
  if(target_mode == WIFI_MODE_AP || target_mode == WIFI_MODE_APSTA) {
    wifi_service.netif_ap = esp_netif_create_default_wifi_ap();
    if(wifi_service.netif_ap == NULL) {
      SC_LOG_E("WiFi Mode Change", "Failed Create AP netif");
      wifi_full_cleanup();
      return ESP_FAIL;
    }
  }
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  err                    = esp_wifi_init(&cfg);
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Mode Change", "Failed esp_wifi_init: %s", esp_err_to_name(err));
    wifi_full_cleanup();
    return err;
  }
  wifi_mode_t esp_mode = WIFI_MODE_NULL;
  switch(target_mode) {
    case WIFI_MODE_STA: esp_mode = WIFI_MODE_STA; break;
    case WIFI_MODE_AP: esp_mode = WIFI_MODE_AP; break;
    case WIFI_MODE_APSTA: esp_mode = WIFI_MODE_APSTA; break;
    default: break;
  }
  err = esp_wifi_set_mode(esp_mode);
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Mode Change", "Failed esp_wifi_set_mode: %s", esp_err_to_name(err));
    wifi_full_cleanup();
    return err;
  }
  if(target_mode == WIFI_MODE_STA || target_mode == WIFI_MODE_APSTA) wifi_apply_sta_config();
  if(target_mode == WIFI_MODE_AP || target_mode == WIFI_MODE_APSTA) wifi_apply_ap_config();
  err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &wifi_event_handler_instance);
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Mode Change", "Failed Register WiFi Events: %s", esp_err_to_name(err));
    wifi_full_cleanup();
    return err;
  }
  err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &ip_event_handler_instance);
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Mode Change", "Failed Register IP Events: %s", esp_err_to_name(err));
    wifi_full_cleanup();
    return err;
  }
  err = esp_wifi_start();
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Mode Change", "Failed esp_wifi_start: %s", esp_err_to_name(err));
    wifi_full_cleanup();
    return err;
  }
  s_retry_num = 0;
  esp_wifi_set_ps(WIFI_PS_NONE);
  SC_LOG_I("WiFi Mode Change", "Started Mode: %s", wifi_mode_to_string(target_mode));
  return ESP_OK;
}

/* Задача менеджера WiFi */
static void wifi_manager_task(void* arg) {
  vTaskDelay(pdMS_TO_TICKS(2000));
  wifi_perform_mode_change();
  while(1) {
    /* Ожидание установления соединения (бит WIFI_CONNECTED_BIT) или сбоя соединения в течение максимального
    количества повторных попыток (бит WIFI_FAIL_BIT). Биты устанавливаются обработчиком событий (см. выше). */
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_CHANGE_MODE_BIT | WIFI_RECONNECT_BIT, pdFALSE, pdFALSE, portMAX_DELAY);
    if(bits & WIFI_CHANGE_MODE_BIT) {
      wifi_perform_mode_change(); /* Очищаем бит после обработки - разблокируем события */
      xEventGroupClearBits(s_wifi_event_group, WIFI_CHANGE_MODE_BIT);
    } else if(bits & WIFI_RECONNECT_BIT) {
      SC_LOG_I("WiFi Manager", "Reconnect Requested");
      wifi_mode_t mode;
      if(esp_wifi_get_mode(&mode) == ESP_OK && (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA)) {
        esp_wifi_disconnect();
        wifi_apply_sta_config();
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_wifi_connect();
        s_retry_num = 0;
      }
      xEventGroupClearBits(s_wifi_event_group, WIFI_RECONNECT_BIT);
    } else {
      SC_LOG_I("WiFi Manager", "Unexpected Event");
    }
  }

  SC_LOG_E("WiFi Manager", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация сервиса WiFi */
void Init_WiFi_Service(uint8_t task_priority, size_t task_stack_size) {
  // vTaskDelay(pdMS_TO_TICKS(10));
  if(wifi_service.initialized) return SC_LOG_D("Init WiFi", "Already Init");
  wifi_service.initialized  = true;
  wifi_service.current_mode = mcfg.WiFiMode;
  wifi_service.netif_sta    = NULL;
  wifi_service.netif_ap     = NULL;

  /* Создание группы для оповещения о требуемом действии */
  s_wifi_event_group        = xEventGroupCreate();

  if(xTaskCreate(wifi_manager_task, "WiFi Manager", task_stack_size, NULL, task_priority, &wifi_service.manager_task) != pdPASS) {
    memset(&wifi_service, 0, sizeof(wifi_service_ctx_t));
    Fatal_Error("Init WiFi", "Failed Create Task");
  }
  wifi_event_handler_instance = NULL;
  ip_event_handler_instance   = NULL;
  vTaskDelay(pdMS_TO_TICKS(250));
  SC_LOG_I("Init WiFi", "");
}

/* ********************************************************** */
/* Callback на изменение режима работы WiFi */
void WiFi_Callback_Mode_Changed(void) {
  SC_LOG_D("WiFi Callback", "Mode Changed: %u", mcfg.WiFiMode);
  wifi_service.current_mode = mcfg.WiFiMode;
  /* Проверка: инициализирован ли event group */
  if(s_wifi_event_group) { xEventGroupSetBits(s_wifi_event_group, WIFI_CHANGE_MODE_BIT); }
}

/* Callback на изменение StaSSID */
void WiFi_Callback_STA_Changed(void) {
  SC_LOG_D("WiFi Callback", "STA Parameters Changed");
  wifi_mode_t mode;
  if(esp_wifi_get_mode(&mode) != ESP_OK) return;
  if((mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA)) {
    wifi_apply_sta_config();
    if(s_wifi_event_group) xEventGroupSetBits(s_wifi_event_group, WIFI_RECONNECT_BIT);
  }
}

/* Callback на изменение ApSSID */
void WiFi_Callback_AP_Changed(void) {
  SC_LOG_D("WiFi Callback", "AP Parameters Changed");
  wifi_mode_t mode;
  if(esp_wifi_get_mode(&mode) != ESP_OK) return;
  if(mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) { wifi_apply_ap_config(); }
}

/* ********************************************************** */
/* ********************************************************** */
/* Контекст для асинхронного сканирования точек доступа */
#define MAX_AP_NUM 20
typedef struct {
  iface_t          output_if;
  uint16_t         ap_count;
  wifi_ap_record_t ap_records[MAX_AP_NUM];
} wifi_scan_result_t;

static wifi_scan_result_t           s_scan_result                 = {0};
static bool                         s_scan_in_progress            = false;
static esp_event_handler_instance_t s_scan_event_handler_instance = NULL;

/* Задача для обработки результатов сканирования */
static void scan_process_task(void* arg) {
  wifi_scan_result_t* result = (wifi_scan_result_t*) arg;
  JSON*               root   = JSON_CreateObject();
  if(!root) goto cleanup;
  JSON* ap_array = JSON_CreateArray();
  if(!ap_array) {
    JSON_Delete(root);
    goto cleanup;
  }
  JSON* current_ap = JSON_CreateObject();
  if(current_ap) {
    JSON_AddStringToObject(current_ap, "id", "StaSSID-1");
    JSON_AddStringToObject(current_ap, "name", mcfg.StaSSID);
    JSON_AddStringToObject(current_ap, "value", mcfg.StaSSID);
    JSON_AddStringToObject(current_ap, "class", "bg-green");
    JSON_AddItemToArray(ap_array, current_ap);
  }
  int index = 2;
  for(int i = 0; i < result->ap_count; i++) {
    if(result->ap_records[i].rssi > -75 && strlen((char*) result->ap_records[i].ssid) > 0) {
      JSON* ap_obj = JSON_CreateObject();
      if(!ap_obj) continue;
      char id[11];
      snprintf(id, sizeof(id), "StaSSID-%d", index++);
      char name_buffer[64];
      snprintf(name_buffer, sizeof(name_buffer), "%s (RSSI: %d, Ch: %d)", result->ap_records[i].ssid, result->ap_records[i].rssi,
               result->ap_records[i].primary);
      JSON_AddStringToObject(ap_obj, "id", id);
      JSON_AddStringToObject(ap_obj, "name", name_buffer);
      JSON_AddStringToObject(ap_obj, "value", (char*) result->ap_records[i].ssid);
      JSON_AddStringToObject(ap_obj, "class", "bg-gray");
      JSON_AddItemToArray(ap_array, ap_obj);
    }
  }
  JSON_AddItemToObject(root, "CFG.StaSSID-S", ap_array);
  char*       json_str  = JSON_Print(root);
  meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
  if(json_str) {
    switch(result->output_if) {
      case IFACE_SC: SC_LOG_I("WiFi Scan Result", "%s", json_str); break;
      case IFACE_WS: WS_Send(&meta_data, root, LOG_INFO, "System", "Got APs List"); break;
      default: SC_LOG_D("WiFi Scan Result", "%s", json_str); break;
    }
    free(json_str);
  }
  if(root) JSON_Delete(root);
cleanup:
  s_scan_in_progress = false;
  vTaskDelete(NULL);
}

/* Обработчик события завершения сканирования */
static void wifi_scan_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  if(event_base == WIFI_EVENT && event_id == WIFI_EVENT_SCAN_DONE) {
    if(s_scan_in_progress) {
      esp_err_t err = esp_wifi_scan_get_ap_num(&s_scan_result.ap_count);
      if(err != ESP_OK) {
        SC_LOG_E("WiFi Scan", "Get AP Count Failed: %s", esp_err_to_name(err));
        goto cleanup;
      }
      if(s_scan_result.ap_count > MAX_AP_NUM) s_scan_result.ap_count = MAX_AP_NUM;
      err = esp_wifi_scan_get_ap_records(&s_scan_result.ap_count, s_scan_result.ap_records);
      if(err != ESP_OK) {
        SC_LOG_E("WiFi Scan", "Get AP Records Failed: %s", esp_err_to_name(err));
        goto cleanup;
      }
      if(xTaskCreate(scan_process_task, "Scan APs", 4096, &s_scan_result, 3, NULL) != pdPASS) SC_LOG_E("WiFi Scan", "Create Scan APs Task");
    }
  cleanup:
    esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, s_scan_event_handler_instance);
    s_scan_event_handler_instance = NULL;
  }
}

/* Асинхронное сканирование с выводом в указанный интерфейс */
esp_err_t GetAPsList_Async(iface_t interface) {
  wifi_mode_t mode;
  if(esp_wifi_get_mode(&mode) != ESP_OK || (mode != WIFI_MODE_STA && mode != WIFI_MODE_APSTA)) {
    SC_LOG_W("WiFi Scan APs", "Scanning Not Possible");
    return ESP_ERR_INVALID_STATE;
  }
  if(s_scan_in_progress || s_scan_event_handler_instance != NULL) return ESP_ERR_INVALID_STATE;
  esp_err_t err =
      esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, &wifi_scan_event_handler, NULL, &s_scan_event_handler_instance);
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Scan APs", "Failed Register Event Handler: %s", esp_err_to_name(err));
    return err;
  }
  s_scan_result.output_if        = interface;
  s_scan_result.ap_count         = 0;
  s_scan_in_progress             = true;
  wifi_scan_config_t scan_config = {
      .ssid        = NULL,
      .bssid       = NULL,
      .channel     = 0,
      .show_hidden = false,
      .scan_type   = WIFI_SCAN_TYPE_ACTIVE,
      .scan_time =
          {
              .active  = {.min = 20, .max = 100},
              .passive = 0,
          },
  };
  err = esp_wifi_scan_start(&scan_config, false);
  if(err != ESP_OK) {
    SC_LOG_E("WiFi Scan APs", "Scan Start Failed: %s", esp_err_to_name(err));
    esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, s_scan_event_handler_instance);
    s_scan_event_handler_instance = NULL;
    s_scan_in_progress            = false;
    return err;
  }
  SC_LOG_I("WiFi Scan APs", "Async Scan Started");
  return ESP_OK;
}
