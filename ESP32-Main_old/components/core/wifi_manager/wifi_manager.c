/* components/wifi_manager/wifi_manager.c */

#include "wifi_manager.h"

#if defined(CONFIG_USE_WIFI_MANAGER)

#include <cJSON.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <lwip/ip4_addr.h>
#include <time.h>

#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/system_console/system_console.h"
#include "../led_status/led_status.h"

/* ********************************************************** */
// WIFI_MODE_NULL = 0
// WIFI_MODE_STA = 1
// WIFI_MODE_AP = 2
// WIFI_MODE_APSTA = 3
// WIFI_MODE_MAX = 5
/* ********************************************************** */
/* Дескрипторы задач */
TaskHandle_t xHandle_WiFi_Manager;
TaskHandle_t xHandle_AP_Scan;

esp_netif_t* netif_sta = NULL;
esp_netif_t* netif_ap  = NULL;

esp_event_handler_instance_t instance_sta_start;
esp_event_handler_instance_t instance_got_ip;
esp_event_handler_instance_t instance_any;

found_ap_t aps[MAX_AP_NUM];

/* Временная переменная для хранения итогового режима работы WiFi */
uint8_t TARGET_WIFI_MODE;

/* Признак синхронизации времени */
bool time_synced = false;


/* Получение текущего времени */
void initialize_sntp(void) {
  setenv("TZ", "UTC+3", 1);
  tzset();

  esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "by.pool.ntp.org");     /* Белорусский сервер */
  esp_sntp_setservername(1, "europe.pool.ntp.org"); /* Европейский пул */
  esp_sntp_setservername(2, "pool.ntp.org");        /* Глобальный пул */
  esp_sntp_init();
  /* Ждем синхронизации (макс. 10 секунд) */
  int       retry       = 0;
  const int retry_count = 15;
  while(sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET && ++retry < retry_count) {
    DEBUG_PRINT(LOG_DEBUG, "Init SNTP", "Waiting For System Time to be Set... (%d/%d)", retry, retry_count);
    vTaskDelay(1000 / portTICK_PERIOD_MS);
  }
  if(retry == retry_count) {
    DEBUG_PRINT(LOG_ERROR, "Init SNTP", "Failed to Sync Time via NTP");
    time_synced = false;
  } else {
    time_t now;
    time(&now);
    struct tm timeinfo;
    localtime_r(&now, &timeinfo);
    DEBUG_PRINT(LOG_INFO, "Init SNTP", "Time Synced: %s", asctime(&timeinfo));
    time_synced = true;
  }
}


/* ********************************************************** */
/* Обработчик событий WiFi */
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  /* Обработчики событий для AP */
  if(event_base == WIFI_EVENT) {
    switch(event_id) {
      /* Обработчики событий для AP */
      case WIFI_EVENT_AP_START:
        // DEBUG_PRINT(LOG_DEBUG, "Event WiFi AP Start", "");
        break;
      case WIFI_EVENT_AP_STACONNECTED: {
        wifi_event_ap_staconnected_t* event = (wifi_event_ap_staconnected_t*) event_data;
        DEBUG_PRINT(LOG_DEBUG, "Event WiFi AP Client Connected", "Station Join, AID = %d", event->aid);
        break;
      }
      case WIFI_EVENT_AP_STADISCONNECTED: {
        wifi_event_ap_stadisconnected_t* event = (wifi_event_ap_stadisconnected_t*) event_data;
        DEBUG_PRINT(LOG_DEBUG, "Event WiFi AP Client Disconnected", "Station Leave, AID = %d, reason=%d", event->aid, event->reason);
        break;
      }
      case WIFI_EVENT_AP_STOP:
        // DEBUG_PRINT(LOG_DEBUG, "Event WiFi AP Stop", "");
        break;

      /* Обработчики событий для STA */
      case WIFI_EVENT_STA_START:
        // DEBUG_PRINT(LOG_DEBUG, "Event WiFi STA Start", "");
        esp_wifi_disconnect();
        esp_wifi_connect();
        break;
      case WIFI_EVENT_STA_CONNECTED:
        // DEBUG_PRINT(LOG_DEBUG, "Event WiFi STA Connected", "");
        break;
      case WIFI_EVENT_STA_DISCONNECTED:
        esp_wifi_disconnect();
        if(TARGET_WIFI_MODE == WIFI_MODE_STA) {
          // config.WiFiMode = WIFI_MODE_AP;
          // config.CapPortal = 2;
          // flag_nvs_task = NVS_SAVE_CONFIG_TASK;
          DEBUG_PRINT(LOG_DEBUG, "Event WiFi STA Disconnected", "");
          restart();
        }
        break;
      case WIFI_EVENT_STA_STOP:
        // DEBUG_PRINT(LOG_DEBUG, "Event WiFi STA Stop", "");
        break;
    }
  } else if(event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP && event_data != NULL) {
    /* Проверяем текущий режим и переключаемся, если необходимо */
    if(TARGET_WIFI_MODE == WIFI_MODE_APSTA) {
      config.WiFiMode  = WIFI_MODE_STA; /* Переключаем на STA */
      TARGET_WIFI_MODE = WIFI_MODE_STA; /* Обновляем целевой режим */
      flag_nvs_task    = NVS_SAVE_CONFIG_TASK;
      // DEBUG_PRINT(LOG_DEBUG, "Event WiFi STA GotIP", "Change of Mode APSTA => STA");
      restart();
    }
    ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
    snprintf(config.StaIP, sizeof(config.StaIP), "%d.%d.%d.%d", IP2STR(&event->ip_info.ip));
    snprintf(config.StaMS, sizeof(config.StaMS), "%d.%d.%d.%d", IP2STR(&event->ip_info.netmask));
    snprintf(config.StaGW, sizeof(config.StaGW), "%d.%d.%d.%d", IP2STR(&event->ip_info.gw));
    flag_nvs_task = NVS_SAVE_CONFIG_TASK;
    DEBUG_PRINT(LOG_DEBUG, "Event WiFi STA GotIP", "IP: %d.%d.%d.%d | MS: %d.%d.%d.%d | GW: %d.%d.%d.%d", IP2STR(&event->ip_info.ip),
                IP2STR(&event->ip_info.netmask), IP2STR(&event->ip_info.gw));
    initialize_sntp();
  }
}


/* ********************************************************** */
/* Функция для сканирования точек доступа */
esp_err_t perform_wifi_scan() {
  static wifi_ap_record_t ap_records[MAX_AP_NUM];
  uint16_t                ap_count = 0;

  /* Конфигурация сканирования */
  wifi_scan_config_t scan_config   = {.ssid        = NULL,
                                      .bssid       = NULL,
                                      .channel     = 0,
                                      .show_hidden = false,
                                      .scan_type   = WIFI_SCAN_TYPE_ACTIVE,
                                      .scan_time   = {.active = {.min = 20, .max = 100}, .passive = 0}};

  esp_err_t err                    = esp_wifi_scan_start(&scan_config, true);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi", "Failed to start scan, error: %s", esp_err_to_name(err));
    return err;
  }

  err = esp_wifi_scan_get_ap_num(&ap_count);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi", "Failed to get AP count, error: %s", esp_err_to_name(err));
    return err;
  }

  err = esp_wifi_scan_get_ap_records(&ap_count, ap_records);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi", "Failed to get AP records, error: %s", esp_err_to_name(err));
    return err;
  }

  /* Очищаем предыдущие данные */
  memset(aps, 0, sizeof(aps));

  /* Обрабатываем найденные точки доступа */
  for(int i = 0; i < ap_count && i < MAX_AP_NUM; i++) {
    if(ap_records[i].rssi > -75) {
      strncpy(aps[i].SSID, (const char*) ap_records[i].ssid, sizeof(aps[i].SSID) - 1);
      aps[i].SSID[sizeof(aps[i].SSID) - 1] = '\0';
      aps[i].RSSI                          = ap_records[i].rssi;
      aps[i].Channel                       = ap_records[i].primary;
    }
  }

  return ESP_OK;
}


/* Выключить WiFi */
static esp_err_t start_disable_mode(uint8_t isMode) {
  wifi_mode_t mode;
  esp_wifi_get_mode(&mode);
  if(mode == WIFI_MODE_NULL) { return ESP_OK; }

  /* Отключение в зависимости от режима */
  if(mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  /* Останавливаем блок управления WiFi */
  esp_wifi_stop();
  vTaskDelay(pdMS_TO_TICKS(100));

  /* Удаление обработчиков событий */
  esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, instance_got_ip);
  esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_STA_START, instance_sta_start);
  esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, instance_any);
  vTaskDelay(pdMS_TO_TICKS(100));

  /* Освобождаем все ресурсы и останавливаем задачу WiFi */
  vTaskDelay(pdMS_TO_TICKS(100));

  /* Очистка сетевых интерфейсов */
  if((mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) && netif_sta) {
    esp_wifi_clear_default_wifi_driver_and_handlers(netif_sta);
    esp_netif_destroy_default_wifi(netif_sta);
    netif_sta = NULL;
  }
  if((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) && netif_ap) {
    esp_wifi_clear_default_wifi_driver_and_handlers(netif_ap);
    esp_netif_destroy_default_wifi(netif_ap);
    netif_ap = NULL;
  }
  vTaskDelay(pdMS_TO_TICKS(100));

  /* Установка режима */
  esp_wifi_set_mode(WIFI_MODE_NULL);
  if(isMode) {
    config.WiFiMode = WIFI_MODE_NULL;
    flag_nvs_task   = NVS_SAVE_CONFIG_TASK;
    DEBUG_PRINT(LOG_INFO, "Init WiFi", "Disable Mode");
  }

  return ESP_OK;
}


/* ********************************************************** */
/* Запуск режима STA */
static esp_err_t start_sta_mode(void) {
  /* Проверка текущего режима WiFi, если целевой - выходим, если новый - запускаем через выключение */
  wifi_mode_t mode;
  esp_wifi_get_mode(&mode);
  if(mode == WIFI_MODE_STA) { return ESP_OK; }

  esp_err_t err = ESP_OK;

  /* Отключаем WiFi */
  err           = start_disable_mode(false);
  if(err != ESP_OK) { return ESP_FAIL; }

  /* Инициализация подсистемы сетевых интерфейсов */
  err = esp_netif_init();
  if(err == ESP_FAIL) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_netif_init, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Установка настроек по умолчанию */
  netif_sta              = esp_netif_create_default_wifi_sta();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  err                    = esp_wifi_init(&cfg);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_wifi_init, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка имени Хоста */
  err = esp_netif_set_hostname(netif_sta, config.HostName);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_netif_set_hostname, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Регистрация обработчиков событий */
  err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &instance_any);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "Register Event ANY_ID, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &instance_got_ip);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "Register Event GOT_IP, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  err = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_START, &wifi_event_handler, NULL, &instance_sta_start);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "Register Event STA_START, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Установка режима работы */
  err = esp_wifi_set_mode(WIFI_MODE_STA);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_wifi_set_mode, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка STA */
  wifi_config_t sta_config = {0};
  strlcpy((char*) sta_config.sta.ssid, config.StaSSID, sizeof(config.StaSSID));
  if(strlen(config.StaPSK) < 8 || strlen(config.StaPSK) > 63) {
    DEBUG_PRINT(LOG_DEBUG, "WiFi STA", "Password Length 8...63 Characters, Set Empty Password");
    strlcpy((char*) sta_config.sta.password, "", sizeof(sta_config.sta.password));
    sta_config.sta.threshold.authmode = WIFI_AUTH_OPEN;
  } else {
    strlcpy((char*) sta_config.sta.password, config.StaPSK, sizeof(sta_config.sta.password));
    sta_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
  }

  err = esp_wifi_set_config(WIFI_IF_STA, &sta_config);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_wifi_set_config, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка параметров IP */
  if(config.IPMode == WIFI_STA_IP_STATIC) {
    err = esp_netif_dhcpc_stop(netif_sta);
    if(err != ESP_OK || err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
      DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_netif_dhcpc_stop, err: %s", esp_err_to_name(err));
      return ESP_FAIL;
    }
    esp_netif_ip_info_t sta_data = {0};
    sta_data.ip.addr             = (uint32_t) ipaddr_addr(config.StaIP);
    sta_data.netmask.addr        = (uint32_t) ipaddr_addr(config.StaMS);
    sta_data.gw.addr             = (uint32_t) ipaddr_addr(config.StaGW);
    err                          = esp_netif_set_ip_info(netif_sta, &sta_data);
    if(err != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_netif_set_ip_info, err: %s", esp_err_to_name(err));
      return ESP_FAIL;
    }
  }

  /* Запуск WiFi */
  err = esp_wifi_start();
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi STA", "esp_wifi_start, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  DEBUG_PRINT(LOG_INFO, "Init WiFi", "STA Mode | StaSSID: %s | StaPSK: %s", config.StaSSID, config.StaPSK);
  return ESP_OK;
}


/* ********************************************************** */
/* Запуск режима AP */
static esp_err_t start_ap_mode(void) {
  /* Проверка текущего режима WiFi, если целевой - выходим, если новый - запускаем через выключение */
  wifi_mode_t mode;
  esp_wifi_get_mode(&mode);
  if(mode == WIFI_MODE_AP) { return ESP_OK; }

  esp_err_t err = ESP_OK;

  /* Отключаем WiFi */
  err           = start_disable_mode(false);
  if(err != ESP_OK) { return ESP_FAIL; }

  /* Инициализация подсистемы сетевых интерфейсов */
  err = esp_netif_init();
  if(err == ESP_FAIL) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_netif_init, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Установка настроек по умолчанию */
  netif_ap               = esp_netif_create_default_wifi_ap();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  err                    = esp_wifi_init(&cfg);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_wifi_init, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Регистрация обработчиков событий */
  err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &instance_any);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "Register Event ANY_ID, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Установка режима работы */
  err = esp_wifi_set_mode(WIFI_MODE_AP);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_wifi_set_mode, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка AP */
  wifi_config_t ap_config = {0};
  strlcpy((char*) ap_config.ap.ssid, config.ApSSID, sizeof(config.ApSSID));
  strlcpy((char*) ap_config.ap.password, config.ApPSK, sizeof(config.ApPSK));
  ap_config.ap.ssid_len = strlen(config.ApSSID), ap_config.ap.channel = 7;
  ap_config.ap.authmode         = WIFI_AUTH_WPA_WPA2_PSK;
  ap_config.ap.max_connection   = 3;
  ap_config.ap.pmf_cfg.required = false;
  if(strlen(config.ApPSK) == 0) ap_config.ap.authmode = WIFI_AUTH_OPEN;
  err = esp_wifi_set_config(WIFI_IF_AP, &ap_config);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_wifi_set_config, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  esp_netif_ip_info_t ap_data = {0};
  ap_data.ip.addr             = ipaddr_addr(config.ApIP);
  ap_data.netmask.addr        = ipaddr_addr(config.ApMS);
  ap_data.gw.addr             = ipaddr_addr(config.ApGW);
  err                         = esp_netif_dhcps_stop(netif_ap);
  if(err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_netif_dhcps_stop, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  if(config.CapPortal == 2) {
    char captiveportal_uri[23] = {0};
    snprintf(captiveportal_uri, sizeof(captiveportal_uri), "http://%s", config.ApIP);
    err = esp_netif_dhcps_option(netif_ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, captiveportal_uri, strlen(captiveportal_uri));
    if(err != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_netif_dhcps_option, err: %s", esp_err_to_name(err));
      return ESP_FAIL;
    }
  }
  err = esp_netif_set_ip_info(netif_ap, &ap_data);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_netif_set_ip_info, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  err = esp_netif_dhcps_start(netif_ap);
  if(err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_netif_set_ip_info, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Запуск WiFi */
  err = esp_wifi_start();
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_wifi_start, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  DEBUG_PRINT(LOG_INFO, "Init WiFi", "AP Mode | ApSSID: %s | ApPSK: %s", config.ApSSID, config.ApPSK);
  return ESP_OK;
}


/* ********************************************************** */
/* Запуск режима APSTA */
static esp_err_t start_ap_sta_mode(void) {
  /* Проверка текущего режима WiFi, если целевой - выходим, если новый - запускаем через выключение */
  wifi_mode_t mode;
  esp_wifi_get_mode(&mode);
  if(mode == WIFI_MODE_APSTA) { return ESP_OK; }

  esp_err_t err = ESP_OK;

  /* Отключаем WiFi */
  err           = start_disable_mode(false);
  if(err != ESP_OK) { return ESP_FAIL; }

  /* Инициализация подсистемы сетевых интерфейсов */
  err = esp_netif_init();
  if(err == ESP_FAIL) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_netif_init, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Установка настроек по умолчанию */
  netif_ap               = esp_netif_create_default_wifi_ap();
  netif_sta              = esp_netif_create_default_wifi_sta();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  err                    = esp_wifi_init(&cfg);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_wifi_init, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка имени Хоста */
  err = esp_netif_set_hostname(netif_sta, config.HostName);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_netif_set_hostname, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Регистрация обработчиков событий */
  err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &instance_any);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "Register Event ANY_ID, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &instance_got_ip);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "Register Event GOT_IP, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  err = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_START, &wifi_event_handler, NULL, &instance_sta_start);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "Register Event STA_START, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Установка режима работы */
  err = esp_wifi_set_mode(WIFI_MODE_APSTA);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_wifi_set_mode, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка AP */
  wifi_config_t ap_config = {0};
  strlcpy((char*) ap_config.ap.ssid, config.ApSSID, sizeof(config.ApSSID));
  strlcpy((char*) ap_config.ap.password, config.ApPSK, sizeof(config.ApPSK));
  ap_config.ap.ssid_len = strlen(config.ApSSID), ap_config.ap.channel = 7;
  ap_config.ap.authmode         = WIFI_AUTH_WPA_WPA2_PSK;
  ap_config.ap.max_connection   = 3;
  ap_config.ap.pmf_cfg.required = false;
  if(strlen(config.ApPSK) == 0) { ap_config.ap.authmode = WIFI_AUTH_OPEN; }
  err = esp_wifi_set_config(WIFI_IF_AP, &ap_config);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_wifi_set_config, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  esp_netif_ip_info_t ap_data = {0};
  ap_data.ip.addr             = ipaddr_addr(config.ApIP);
  ap_data.netmask.addr        = ipaddr_addr(config.ApMS);
  ap_data.gw.addr             = ipaddr_addr(config.ApGW);
  err                         = esp_netif_dhcps_stop(netif_ap);
  if(err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_netif_dhcps_stop, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  if(config.CapPortal == 2) {
    char captiveportal_uri[23] = {0};
    snprintf(captiveportal_uri, sizeof(captiveportal_uri), "http://%s", config.ApIP);
    err = esp_netif_dhcps_option(netif_ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, captiveportal_uri, strlen(captiveportal_uri));
    if(err != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "WiFi AP", "esp_netif_dhcps_option, err: %s", esp_err_to_name(err));
      return ESP_FAIL;
    }
  }
  err = esp_netif_set_ip_info(netif_ap, &ap_data);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_netif_set_ip_info, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }
  err = esp_netif_dhcps_start(netif_ap);
  if(err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_netif_set_ip_info, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка STA */
  wifi_config_t sta_config = {0};
  strlcpy((char*) sta_config.sta.ssid, config.StaSSID, sizeof(config.StaSSID));
  if(strlen(config.StaPSK) < 8 || strlen(config.StaPSK) > 63) {
    DEBUG_PRINT(LOG_DEBUG, "WiFi APSTA", "Password Length 8...63 Characters, Empty Password Set");
    strlcpy((char*) sta_config.sta.password, "", sizeof(config.StaPSK));
    sta_config.sta.threshold.authmode = WIFI_AUTH_OPEN;
  } else {
    strlcpy((char*) sta_config.sta.password, config.StaPSK, sizeof(config.StaPSK));
    sta_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
  }

  err = esp_wifi_set_config(WIFI_IF_STA, &sta_config);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_wifi_set_config, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  /* Настройка параметров IP */
  if(config.IPMode == WIFI_STA_IP_STATIC) {
    err = esp_netif_dhcpc_stop(netif_sta);
    if(err != ESP_OK || err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
      DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_netif_dhcpc_stop, err: %s", esp_err_to_name(err));
      return ESP_FAIL;
    }
    esp_netif_ip_info_t sta_data = {0};
    memset(&sta_data, 0, sizeof(esp_netif_ip_info_t));
    sta_data.ip.addr      = (uint32_t) ipaddr_addr(config.StaIP);
    sta_data.netmask.addr = (uint32_t) ipaddr_addr(config.ApMS);
    sta_data.gw.addr      = (uint32_t) ipaddr_addr(config.ApGW);
    err                   = esp_netif_set_ip_info(netif_sta, &sta_data);
    if(err != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_netif_set_ip_info, err: %s", esp_err_to_name(err));
      return ESP_FAIL;
    }
  }

  /* Запуск WiFi */
  err = esp_wifi_start();
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WiFi APSTA", "esp_wifi_start, err: %s", esp_err_to_name(err));
    return ESP_FAIL;
  }

  DEBUG_PRINT(LOG_INFO, "Init WiFi", "APSTA Mode | ApSSID: %s | ApPSK: %s | StaSSID: %s | StaPSK: %s", config.ApSSID, config.ApPSK, config.StaSSID,
              config.StaPSK);
  return ESP_OK;
}


/* ********************************************************** */
/* Задача менеджера WiFi (проверка и переключение режимов) */
static void Task_WiFi_Manager(void* arg) {
  TARGET_WIFI_MODE             = config.WiFiMode;
  static uint8_t old_wifi_mode = WIFI_MODE_NULL;

  while(1) {
    if(old_wifi_mode != config.WiFiMode) {
      old_wifi_mode = config.WiFiMode;
      switch(old_wifi_mode) {
        case WIFI_MODE_NULL:
          if(start_disable_mode(true) != ESP_OK) { DEBUG_PRINT(LOG_ERROR, "Init WiFi", "Disable"); }
          break;

        case WIFI_MODE_STA:
          if(start_sta_mode() != ESP_OK) { DEBUG_PRINT(LOG_ERROR, "Init WiFi", "STA Mode"); }
          break;

        case WIFI_MODE_AP:
          if(start_ap_mode() != ESP_OK) { DEBUG_PRINT(LOG_ERROR, "Init WiFi", "AP Mode"); }
          break;

        case WIFI_MODE_APSTA:
          if(start_ap_sta_mode() != ESP_OK) { DEBUG_PRINT(LOG_ERROR, "Init WiFi", "APSTA Mode"); }
          break;

        default: DEBUG_PRINT(LOG_ERROR, "Invalid WiFi Mode", ""); break;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }

  DEBUG_PRINT(LOG_ERROR, "WiFi", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Инициализация менеджера WiFi */
void Init_WiFi_Manager(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) { fatal_error("Init WiFi", "Invalid Input Data"); }

  /* Отключаем режим энергосбережения */
  esp_wifi_set_ps(WIFI_PS_NONE);

  /* Запускаем задачу отслеживания и переключения режимов WiFi */
  if(xTaskCreate(Task_WiFi_Manager, "Task WiFi", task_size, NULL, priority, &xHandle_WiFi_Manager) != pdPASS) {
    fatal_error("Init WiFi", "Task WiFi Not Started");
  }
}

#endif