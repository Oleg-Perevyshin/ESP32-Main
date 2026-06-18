/* components/http_client/http_client.c */

#include "http_client.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_CLIENT)

#include <cJSON.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_tls.h>
#include <esp_websocket_client.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/dns.h>
#include <lwip/ip_addr.h>
#include <math.h>
#include <ping/ping_sock.h>
#include <stdlib.h>
#include <sys/param.h>

#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../file_storage/file_storage.h"
#include "../http_server/http_server.h"
#include "../interfaces/interfaces.h"
#include "../ota_manager/ota_manager.h"
#include "../system_console/system_console.h"
/* ********************************************************** */
/* Дескриптор задачи */
TaskHandle_t xHandle_HTTP_Client;

/* Флаг для определения обновлять ли прошивку */
interface_target_update_t target_upgrade_firmware = UPDATE_NOTHING;

FILE*              file                           = NULL;
http_client_mode_t flag_http_client_task          = HTTP_CLIENT_IDLE_TASK;

#define MAX_HTTP_CLIENT_BUFFER 2048
static char   http_client_buffer[MAX_HTTP_CLIENT_BUFFER];
static size_t output_len = 0;

/* Максимальный размер контента (байт) */
#define MAX_CONTENT_SIZE (1300 * 1024)

/* ********************************************************** */
/* Структура для передачи данных в обработчик */
typedef struct {
  const char* data_type;
} HttpUserData;
/* Обработчик HTTP клиента */
esp_err_t http_event_handler(esp_http_client_event_t* evt) {
  if(evt->user_data == NULL) { return ESP_FAIL; }
  HttpUserData* user_data      = (HttpUserData*) evt->user_data;
  static size_t content_length = 0;
  switch(evt->event_id) {
    /* Ошибка */
    case HTTP_EVENT_ERROR: {
      esp_err_t err         = esp_http_client_get_errno(evt->client);
      int       status_code = esp_http_client_get_status_code(evt->client);
      DEBUG_PRINT(LOG_ERROR, "HTTP Event", "Error: 0x%x, Status: %d, Data: %.*s", err, status_code, evt->data_len, (char*) evt->data);
      break;
    }

    /* Подключение к серверу установлено */
    case HTTP_EVENT_ON_CONNECTED: {
      WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "HTTP Client", "Device Connected to Cloud", NULL);
      break;
    }

    case HTTP_EVENT_HEADER_SENT: {
      break;
    }

    /* Обработчик заголовков */
    case HTTP_EVENT_ON_HEADER: {
      if(strcmp(evt->header_key, "Location") == 0) {
        char full_redirect_url[256];
        snprintf(full_redirect_url, sizeof(full_redirect_url), "%s", evt->header_value);
        DEBUG_PRINT(LOG_DEBUG, "HTTP Client", "Redirected to: %s", full_redirect_url);
      }

      if(strcmp(evt->header_key, "content-length") == 0 || strcmp(evt->header_key, "Content-Length") == 0 || strcmp(evt->header_key, "CONTENT-LENGTH") == 0) {
        content_length = (uint32_t) strtoul(evt->header_value, NULL, 10);
        if(content_length > MAX_CONTENT_SIZE) {
          DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Large Content: %d", content_length);
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "HTTP Client", "Large Content", NULL);
          flag_http_client_task = HTTP_CLIENT_IDLE_TASK;
        }
      }
      break;
    }

    /* Получаем данные от сервера */
    case HTTP_EVENT_ON_DATA: {
      if(output_len == 0) { memset(http_client_buffer, 0, sizeof(http_client_buffer)); }

      if(!esp_http_client_is_chunked_response(evt->client)) {
        int copy_len = 0;
        /* Получаем мета данные прошивки */
        if(strcmp(user_data->data_type, "MetaData") == 0) {
          copy_len = MIN(evt->data_len, MAX_HTTP_CLIENT_BUFFER - output_len);
          if(copy_len) {
            memcpy(http_client_buffer + output_len, evt->data, copy_len);
            output_len += copy_len;
          }
        }

        /* Загружаем прошивку, записываем данные в файл */
        else if((strcmp(user_data->data_type, "Firmware") == 0) && file) {
          fwrite(evt->data, 1, evt->data_len, file);
          output_len += evt->data_len;
          if(content_length > 0) {
            int progress = (output_len * 100) / content_length;
            if(progress % 5 == 0) {
              static int progress_old = -1;
              if(progress_old != progress) {
                progress_old = progress;
                DEBUG_PRINT(LOG_DEBUG, "Firmware Download", "%d%%", progress);
                if(target_upgrade_firmware == UPDATE_MYSELF) {
                  cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", progress);
                  if(json_progress) {
                    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "DataStream", "OK!", "DataStream", json_progress);
                    cJSON_Delete(json_progress);
                  }
                }
                if(target_upgrade_firmware == UPDATE_LORA) {
                  cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", progress);
                  if(json_progress) {
                    WEBSOCKET_PRINT(config.ModuleID, WEBSOCKET, "OK!", "DataStream", "OK!", "DataStream", json_progress);
                    cJSON_Delete(json_progress);
                  }
                }
              }
            }
          }
        }
      }
      break;
    }

    /* Завершили получать данных от сервера */
    case HTTP_EVENT_ON_FINISH: {
      /* Получили метаданные, сохраняем в NVS */
      if(strcmp(user_data->data_type, "MetaData") == 0) {
        http_client_buffer[output_len] = '\0';
        cJSON* root                    = cJSON_Parse(http_client_buffer);
        if(!root) {
          DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Response from Server: %s", http_client_buffer);
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "HTTP Client", "Invalid Response from Server", NULL);
          http_client_buffer[0] = '\0';
          break;
        }
        cJSON* dev_id = cJSON_GetObjectItem(root, "CatalogID");
        cJSON* ver_fw = cJSON_GetObjectItem(root, "VerFW");
        cJSON* crc32  = cJSON_GetObjectItem(root, "CRC32");
        if(dev_id && cJSON_IsString(dev_id) && ver_fw && cJSON_IsNumber(ver_fw) && crc32 && cJSON_IsNumber(crc32)) {
          /* Получили ответ согласно запрошенных параметров (NewDevID, NewDevFW) */
          char*    DevID = dev_id->valuestring;
          uint32_t VerFW = ver_fw->valueint;
          uint32_t CRC32 = (uint32_t) cJSON_GetNumberValue(crc32);
          set_value_to_store("NewDevID", DevID, NVS_TYPE_STR);
          set_value_to_store("NewDevFW", &VerFW, NVS_TYPE_U32);
          set_value_to_store("CrcFW", &CRC32, NVS_TYPE_U32);
          flag_nvs_task = NVS_SAVE_CONFIG_TASK;
        } else {
          DEBUG_PRINT(LOG_ERROR, "Get Metadata", "Input Data");
          cJSON_Delete(root);
          http_client_buffer[0] = '\0';
          break;
        }

        cJSON_Delete(root);
        http_client_buffer[0] = '\0';

        /* Формируем ответ */
        WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "HTTP Client", "Got New Metadata", NULL);

        /* Если установлен флаг обновления - запрашиваем прошивку с версией config.NewDevFW */
        if(target_upgrade_firmware != UPDATE_NOTHING) {
          flag_http_client_task = HTTP_CLIENT_GET_FW_BIN_TASK;
        } else {
          target_upgrade_firmware = UPDATE_NOTHING;
        }
      }

      /* Обрабатываем прошивку */
      else if(strcmp(user_data->data_type, "Firmware") == 0) {
        /* Закрываем файл после завершения загрузки */
        if(file) {
          fclose(file);
          file = NULL;
        }
        /* Сравниваем CRC32 */
        uint32_t calc_crc32 = get_crc_32(FIRMWARE_UPGRADE_PATH);
        if(calc_crc32 == config.CrcFW) {
          if(target_upgrade_firmware == UPDATE_MYSELF) {
            /* Прошивка скачана в файловую систему и проверена, запускаем обновление прошивки устройства */
            flag_ota_task = UPGRADE_YOURSELF_FROM_FILE_SYSTEM_TASK;
            DEBUG_PRINT(LOG_DEBUG, "Upgrade", "Device Firmware Loaded");
            WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Device Firmware Loaded", NULL);
            target_upgrade_firmware = UPDATE_NOTHING;
          }
          if(target_upgrade_firmware == UPDATE_CAN) {
            target_upgrade_firmware = UPDATE_NOTHING;
#if defined(CONFIG_USE_MCP2518FD)
            FDCAN_SET_UpgradeStart();
#endif
          }
#if defined(LORA_INTERFACE)
          if(target_upgrade_firmware == UPDATE_LORA) {
            /* Прошивка скачана в файловую систему и проверена, запускаем обновление прошивки модуля */
            DEBUG_PRINT(LOG_DEBUG, "Upgrade", "Module Firmware Loaded");
            WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Module Firmware Loaded", NULL);
            flag_lora_update        = 1;
            target_upgrade_firmware = UPDATE_NOTHING;
          }
#endif
        } else {
          /* CRC32 не совпадает, удаляем прошивку и прерываем обновление */
          delete_file(FIRMWARE_UPGRADE_PATH);
          DEBUG_PRINT(LOG_ERROR, "HTTP_EVENT_ON_FINISH", "Firmware CRC Not Match");
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Download Error", "Firmware CRC Not Match", NULL);
        }
      }

      /* Сбрасываем состояния */
      output_len            = 0;
      http_client_buffer[0] = '\0';
      break;
    }

    /* Подключение к серверу сброшено */
    case HTTP_EVENT_DISCONNECTED: {
      break;
    }

    /* Обработчик переадресации */
    case HTTP_EVENT_REDIRECT: {
      DEBUG_PRINT(LOG_DEBUG, "HTTP Redirect", "To: %s", evt->data);
      break;
    }

    default: {
      break;
    }
  }

  return ESP_OK;
}


/* ********************************************************** */
/* Выполнение запроса к серверу */
static esp_err_t http_request_to_server(bool is_https, bool is_module, const char* server_certificate, const char* data_type, const char* redirect_url) {
  HttpUserData* user_data = malloc(sizeof(HttpUserData));
  if(user_data == NULL) { return ESP_FAIL; }
  user_data->data_type = data_type;


  /* Формируем URL */
  char   url[256]      = {0};
  size_t url_length    = 0;
  if(is_module) {
    char module_id[13];  // 12 символов + терминатор '\0'
    // Копируем максимум 12 символов
    strncpy(module_id, config.ModuleSN, 12);
    module_id[12] = '\0';  // Обязательно добавляем терминатор
    url_length    = snprintf(url, sizeof(url), "%s%s/api/catalog_file?CatalogID=%s&DataType=%s&VerFW=%u&Language=ru", is_https ? "https://" : "http://",
                             CONFIG_USE_SERVER_HOST, module_id, data_type, (unsigned int) config.ModuleFW);
  } else {
    url_length = snprintf(url, sizeof(url), "%s%s/api/catalog_file?CatalogID=%s&DataType=%s&VerFW=%u&Language=ru", is_https ? "https://" : "http://",
                          CONFIG_USE_SERVER_HOST, config.NewDevID, data_type, (unsigned int) config.NewDevFW);
  }
  if(url_length <= 0 || url_length >= sizeof(url)) {
    DEBUG_PRINT(LOG_ERROR, "HTTP Client", "URL too Long");
    return ESP_FAIL;
  }

  DEBUG_PRINT(LOG_INFO, "HTTP Client", "Connecting to: %s", url);

  /* Конфигурация клиента */
  esp_http_client_config_t http_config = {
      .url                         = redirect_url == NULL ? url : redirect_url,
      .event_handler               = http_event_handler,
      .method                      = HTTP_METHOD_GET,                         /* Запрос типа GET */
      .timeout_ms                  = 10000,                                   /* Таймаут передачи */
      .buffer_size                 = 4096,                                    /* Устанавливаем размер буфера */
      .disable_auto_redirect       = false,                                   /* Разрешить редиректы */
      .max_redirection_count       = 3,
      .transport_type              = is_https ? HTTP_TRANSPORT_OVER_SSL : HTTP_TRANSPORT_OVER_TCP,
      .cert_pem                    = is_https ? server_certificate : NULL,    /* Сертификат сервера */
      .crt_bundle_attach           = is_https ? esp_crt_bundle_attach : NULL, /* Общие сертификаты */
      .skip_cert_common_name_check = false,                                   /* Выключить проверку CN */
      .keep_alive_enable           = true,                                    /* Закрыть соединение сразу после отправки всех данных */
      .keep_alive_idle             = 5,
      .keep_alive_interval         = 5,
      .keep_alive_count            = 3,
      .is_async                    = false, /* Блокировка задачи на время выполнения обмена с сервером */
      .user_data                   = user_data,
  };
  esp_http_client_handle_t http_client = esp_http_client_init(&http_config);
  if(http_client == NULL) {
    DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Init Client");
    return ESP_FAIL;
  }

  /* Установка заголовков */
  esp_http_client_set_header(http_client, "Accept", "application/json");
  esp_http_client_set_header(http_client, "Content-Type", "application/json");
  esp_http_client_set_header(http_client, "User-Agent", "ESP32_HTTP_Client");
  esp_http_client_set_header(http_client, "Connection", "keep-alive");

  esp_err_t err         = esp_http_client_perform(http_client);
  int       status_code = esp_http_client_get_status_code(http_client);

  esp_http_client_cleanup(http_client);
  free(user_data);

  /* Обработка результата */
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Request Failed: 0x%x (%s), Status: %d", err, esp_err_to_name(err), status_code);
  } else if(status_code >= 400) {
    DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Server Error: %d", status_code);
    err = ESP_FAIL;
  }
  return err;
}

/* Задача HTTP клиента */
static void Task_HTTP_Client_Manager(void* pvParameters) {
  vTaskSuspend(xHandle_HTTP_Client);
  (void) pvParameters;
  bool is_https = false;

  while(1) {
    if(time_synced == false) {
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }
    switch(flag_http_client_task) {
      /* Проверяем подключение к интернету */
      case HTTP_CLIENT_CHECK_CONNECT_TASK: {
        flag_http_client_task  = HTTP_CLIENT_IDLE_TASK;
        esp_err_t https_result = ESP_FAIL;
        esp_err_t http_result  = ESP_FAIL;

        /* Пытаемся выполнить запрос по протоколу HTTPS с сертификатом */
        char* cert             = read_file(SERVER_CERTIFICATE_PATH);
        if(cert) {
          https_result = http_request_to_server(true, false, cert, "MetaData", NULL);
          free(cert);
          if(https_result == ESP_OK) {
            is_https              = true;
            flag_http_client_task = HTTP_CLIENT_START_WEBSOCKET_TASK;
            DEBUG_PRINT(LOG_INFO, "HTTP Client", "HTTPS Server Available");
            break;
          }
        }

        /* Если запрос по протоколу HTTPS не прошел - пробуем HTTP */
        vTaskDelay(pdMS_TO_TICKS(500));
        http_result = http_request_to_server(false, false, NULL, "MetaData", NULL);
        if(http_result == ESP_OK) {
          is_https              = false;
          flag_http_client_task = HTTP_CLIENT_START_WEBSOCKET_TASK;
          DEBUG_PRINT(LOG_INFO, "HTTP Client", "HTTP Server Available");
          break;
        }

        /* Сервер не доступен */
        DEBUG_PRINT(LOG_ERROR, "HTTP Client", is_https ? "HTTPS Server not Available" : "HTTP Server not Available");
        break;
      }

        /* Инициализация WS после успешного подключения к серверу (получили метаданные) */
      case HTTP_CLIENT_START_WEBSOCKET_TASK: {
        flag_http_client_task = HTTP_CLIENT_IDLE_TASK;
        Init_WebSocket_Client(is_https);
        break;
      }

      /* Получаем метаданные по запросу */
      /* SERVER_URL/api/catalog_file?CatalogID=FFFF&DataType=MetaData&VerFW=0.2&Language=ru */
      /* Ответ от сервера такого вида {"CatalogID":"F001","CRC32":1265750912,"VerFW":"0.1"} */
      case HTTP_CLIENT_GET_META_DATA_TASK: {
        flag_http_client_task  = HTTP_CLIENT_IDLE_TASK;
        esp_err_t https_result = ESP_FAIL;
        esp_err_t http_result  = ESP_FAIL;

        /* Пытаемся выполнить запрос по протоколу HTTPS с сертификатом */
        char* cert             = read_file(SERVER_CERTIFICATE_PATH);
        if(cert) {
          https_result = http_request_to_server(true, false, cert, "MetaData", NULL);
          free(cert);
          if(https_result == ESP_OK) {
            DEBUG_PRINT(LOG_DEBUG, "HTTP Client", "OK HTTPS Request MetaData");
            is_https = true;
            break;
          }
        }

        /* Если запрос по протоколу HTTPS не прошел - пробуем HTTP */
        vTaskDelay(pdMS_TO_TICKS(500));
        http_result = http_request_to_server(false, false, NULL, "MetaData", NULL);
        if(http_result == ESP_OK) {
          DEBUG_PRINT(LOG_DEBUG, "HTTP Client", " OK HTTP Request MetaData");
          is_https = false;
          break;
        }

        /* Сервер не доступен */
        DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Server not Available. HTTPS: %s, HTTP: %s", esp_err_to_name(https_result), esp_err_to_name(http_result));
        break;
      }

      case HTTP_CLIENT_GET_META_DATA_MODULE_TASK: {
        flag_http_client_task  = HTTP_CLIENT_IDLE_TASK;
        esp_err_t https_result = ESP_FAIL;
        esp_err_t http_result  = ESP_FAIL;

        /* Пытаемся выполнить запрос по протоколу HTTPS с сертификатом */
        char* cert             = read_file(SERVER_CERTIFICATE_PATH);
        if(cert) {
          https_result = http_request_to_server(true, true, cert, "MetaData", NULL);
          free(cert);
          if(https_result == ESP_OK) {
            DEBUG_PRINT(LOG_DEBUG, "HTTP Client", "OK HTTPS Request MetaData");
            is_https = true;
            break;
          }
        }

        /* Если запрос по протоколу HTTPS не прошел - пробуем HTTP */
        vTaskDelay(pdMS_TO_TICKS(500));
        http_result = http_request_to_server(false, true, NULL, "MetaData", NULL);
        if(http_result == ESP_OK) {
          DEBUG_PRINT(LOG_DEBUG, "HTTP Client", " OK HTTP Request MetaData");
          is_https = false;
          break;
        }

        /* Сервер не доступен */
        DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Server not Available. HTTPS: %s, HTTP: %s", esp_err_to_name(https_result), esp_err_to_name(http_result));
        break;
      }

      /* Получаем прошивку */
      /* SERVER_URL/api/catalog_file?CatalogID=FFFF&DataType=Firmware&VerFW=0.3&Language=ru) */
      case HTTP_CLIENT_GET_FW_BIN_TASK: {
        DEBUG_PRINT(LOG_DEBUG, "HTTP_CLIENT_GET_DEVICE_FW_BIN_TASK", "");
        flag_http_client_task  = HTTP_CLIENT_IDLE_TASK;
        esp_err_t https_result = ESP_FAIL;
        esp_err_t http_result  = ESP_FAIL;
        // target_upgrade_firmware = UPDATE_NOTHING;

        /* Открываем файл для записи (в бинарном режиме) */
        file                   = fopen(FIRMWARE_UPGRADE_PATH, "wb");
        if(!file) {
          DEBUG_PRINT(LOG_ERROR, "HTTP Client", "File Open for Writing: %s", FIRMWARE_UPGRADE_PATH);
          break;
        }

        /* Пытаемся выполнить запрос по протоколу HTTPS с сертификатом */
        char* cert = read_file(SERVER_CERTIFICATE_PATH);
        if(cert) {
          https_result = http_request_to_server(true, false, cert, "Firmware", NULL);
          free(cert);
          if(https_result == ESP_OK) {
            DEBUG_PRINT(LOG_INFO, "HTTP Client", "HTTPS Request Firmware");
            is_https = true;
            fclose(file);
            file = NULL;
            break;
          }
        }

        /* Если запрос по протоколу HTTPS не прошел - пробуем HTTP */
        vTaskDelay(pdMS_TO_TICKS(500));
        http_result = http_request_to_server(false, false, NULL, "Firmware", NULL);
        if(http_result == ESP_OK) {
          DEBUG_PRINT(LOG_INFO, "HTTP Client", "HTTP Request Firmware");
          is_https = false;
          fclose(file);
          file = NULL;
          break;
        }

        /* Сервер не доступен */
        DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Server not Available. HTTPS: %s, HTTP: %s", esp_err_to_name(https_result), esp_err_to_name(http_result));
        fclose(file);
        file = NULL;
        break;
      }

      default: flag_http_client_task = HTTP_CLIENT_IDLE_TASK; break;
    }
    /* Простой задачи */
    vTaskDelay(pdMS_TO_TICKS(250));
  }

  DEBUG_PRINT(LOG_ERROR, "HTTP Client", "Task Stopped");
  vTaskDelete(NULL);
}


/* ********************************************************** */
/* Остановка HTTP клиента */
static void disconnect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  target_upgrade_firmware = UPDATE_NOTHING;        /* Отключаем получение файла прошивки */
  flag_http_client_task   = HTTP_CLIENT_IDLE_TASK; /* Сбрасываем менеджер */
  vTaskSuspend(xHandle_HTTP_Client);               /* Отсанавливаем менеджер */
  DEBUG_PRINT(LOG_INFO, "DeInit HTTP Client", "");
}

/* Запуск HTTP клиента */
static void connect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  target_upgrade_firmware = UPDATE_NOTHING;                 /* Отключаем получение файла прошивки */
  flag_http_client_task   = HTTP_CLIENT_CHECK_CONNECT_TASK; /* Проверяем доступность сервера */
  vTaskResume(xHandle_HTTP_Client);                         /* Запускаем менеджер */
  DEBUG_PRINT(LOG_INFO, "Init HTTP Client", "");
}


/* ********************************************************** */
/* Инициализация HTTP клиента */
void Init_HTTP_Client(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) fatal_error("Init HTTP Client", "Invalid Input Data");

  /* Регистрируем обработчики событий */
  if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &disconnect_handler, NULL) != ESP_OK) {
    fatal_error("Init HTTP Client", "Event Registration STA Disconnected");
  }
  if(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &connect_handler, NULL) != ESP_OK) {
    fatal_error("Init HTTP Client", "Event Registration STA Got IP Address");
  }

  /* Запуск задачи периодической проверки обновлений на сервере */
  if(xTaskCreate(Task_HTTP_Client_Manager, "Task_HTTP_Client_Manager", task_size, NULL, priority, &xHandle_HTTP_Client) != pdPASS) {
    fatal_error("Init HTTP Client", "Task Not Started");
  }

  DEBUG_PRINT(LOG_INFO, "PreInit HTTP Client", "");
}

#endif