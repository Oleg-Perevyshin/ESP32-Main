/* components/http_client/ws_client.c */

#include "sdkconfig.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_CLIENT)

#include "../../main/main.h"

/* https://components.espressif.com/components/espressif/esp_websocket_client */
#include <cJSON.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_websocket_client.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/system_console/system_console.h"
#include "../file_storage/file_storage.h"
#include "../http_server/http_server.h"
#include "../interfaces/interfaces.h"
#include "../led_status/led_status.h"
#include "../modules/lora.h"
#include "../ota_manager/ota_manager.h"
#include "http_client.h"

/* ********************************************************** */
esp_websocket_client_handle_t websocket_client = NULL;

/* Дескриптор задачи */
TaskHandle_t xHandle_WebSocketClient;
TaskHandle_t xHandle_PutDataToQueue;

#define WS_QUEUE_SIZE 3
static QueueHandle_t websocket_client_queue = NULL;

/* ********************************************************** */
/* Обработчик событий WebSocket */
static void websocket_client_event_handler(void* arg, esp_event_base_t base, int32_t event_id, void* event_data) {
  esp_websocket_event_data_t* data = (esp_websocket_event_data_t*) event_data;
  switch(event_id) {
    case WEBSOCKET_EVENT_BEGIN: {
      break;
    }

    case WEBSOCKET_EVENT_CONNECTED: {
      DEBUG_PRINT(LOG_INFO, "WebSocket Client", "Connected");
      WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "WebSocket Client", "Connected", NULL);
      break;
    }

    case WEBSOCKET_EVENT_DISCONNECTED: {
      DEBUG_PRINT(LOG_WARNING, "WebSocket Client", "Disconnected With Reason: %.*s", data->data_len, data->data_ptr ? data->data_ptr : "unknown");
      WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "WebSocket Client", "Disconnected", NULL);
      break;
    }

    case WEBSOCKET_EVENT_CLOSED: {
      DEBUG_PRINT(LOG_INFO, "WebSocket Client", "Closed");
      WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "WebSocket Client", "Closed", NULL);
      break;
    }

    case WEBSOCKET_EVENT_DATA: {
      /* Игнорируем close frames */
      if(data->op_code == 0x08) break;

      /* Получаем и обрадатываем данные */
      size_t      data_length = data->data_len;
      const char* data_string = (char*) data->data_ptr;

      if(data_length < 3 || data_string == NULL) { break; }

      char* json_string = (char*) malloc(data_length + 1);
      if(json_string == NULL) {
        DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_EVENT_DATA", "Memory Allocation Failed");
        break;
      }

      memcpy(json_string, data_string, data_length);
      json_string[data_length] = '\0';

      // hexdump("RAW_WEBSOCKET_DATA", (uint8_t*) data_string, data_length);
      // DEBUG_PRINT(LOG_DEBUG, "websocket_client_event_handler", "Data Length: %d", data_length);

      cJSON*    decodedJson    = NULL;
      esp_err_t res            = decrypt_data(json_string, data_length, &decodedJson);
      free(json_string);
      if(!decodedJson) { break; }
      if(res != ESP_OK) {
        cJSON_Delete(decodedJson);
        break;
      }

      const char* header   = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(decodedJson, "HEADER"));
      const char* argument = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(decodedJson, "ARGUMENT"));
      cJSON*      value    = cJSON_GetObjectItemCaseSensitive(decodedJson, "VALUE");
      if(!header || !argument || !cJSON_IsObject(value)) {
        DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_EVENT_DATA", "Error JSON Structure");
        cJSON_Delete(decodedJson);
        break;
      }
      DEBUG_PRINT(LOG_DEBUG, "websocket_client_event_handler", "H: %s | A: %s", header, argument);

      const char* dev_sn    = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(value, "DevSN"));
      const char* module_sn = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(value, "ModuleSN"));
      if(!dev_sn || strcmp(dev_sn, config.DevSN) != 0) {
        cJSON_Delete(decodedJson);
        break;
      }

      char* value_as_string = cJSON_PrintUnformatted(value);
      if(!value_as_string) {
        DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_EVENT_DATA", "Error Create Value as String");
        cJSON_Delete(decodedJson);
        break;
      }

      DEBUG_PRINT(LOG_DEBUG, "WebSocket RX Data", "%s | %s | %s", header, argument, value_as_string);
      char sn[41]; /* Буфер для серийного номера */
      if(module_sn) snprintf(sn, sizeof(sn), "%s", module_sn);
      else snprintf(sn, sizeof(sn), "%s", dev_sn);

      if(strcmp(header, "GET") == 0) {
        ParserGET(sn, WEBSOCKET_CLOUD, argument, value_as_string);
      } else if(strcmp(header, "SET") == 0) {
        ParserSET(sn, WEBSOCKET_CLOUD, argument, value_as_string);
      } else if(strcmp(header, "OK!") == 0) {
        ParserOK(sn, WEBSOCKET_CLOUD, argument, value_as_string);
      } else if(strcmp(header, "ER!") == 0) {
        ParserER(sn, WEBSOCKET_CLOUD, argument, value_as_string);
      } else {
        DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_EVENT_DATA", "Unknown Header");
      }


      free(value_as_string);
      cJSON_Delete(decodedJson);
      break;
    }

    case WEBSOCKET_EVENT_ERROR: {
      DEBUG_PRINT(LOG_ERROR, "WebSocket Client", "Error: %.*s", data->data_len, data->data_ptr);
      WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "WebSocket Client", "Error", NULL);
      break;
    }

    case WEBSOCKET_EVENT_FINISH: {
      break;
    }

    default: break;
  }
}

/* ********************************************************** */
/* Отключение WebSocket */
void websocket_disconnect() {
  vTaskSuspend(xHandle_WebSocketClient);
  if(websocket_client) {
    esp_websocket_client_stop(websocket_client);
    esp_websocket_client_destroy(websocket_client);
    websocket_client = NULL;
  }
  DEBUG_PRINT(LOG_INFO, "DeInit WebSocket Client", "");
}

/* Инициализация и подключение WebSocket */
esp_err_t websocket_connect(bool is_https) {
  if(websocket_client && esp_websocket_client_is_connected(websocket_client)) {
    return ESP_OK;
  } else if(websocket_client && !esp_websocket_client_is_connected(websocket_client)) {
    websocket_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  /* Формируем URL */
  char   url[256];
  size_t url_length = snprintf(url, sizeof(url), "%s%s/ws?DevSN=%s&DevName=%s&DevFW=%d", is_https ? "wss://" : "ws://", CONFIG_USE_SERVER_HOST, config.DevSN,
                               config.DevName, CONFIG_USE_DEV_FW);

  if(url_length <= 0 || url_length >= sizeof(url)) {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Client", "URL too Long");
    return ESP_FAIL;
  }

  DEBUG_PRINT(LOG_DEBUG, "WebSocket Client", "Connecting to: %s", url);

  /* Конфигурация клиента */
  esp_websocket_client_config_t ws_cfg = {
      .uri                         = url,
      .transport                   = is_https ? WEBSOCKET_TRANSPORT_OVER_SSL : WEBSOCKET_TRANSPORT_OVER_TCP,
      .disable_auto_reconnect      = false,
      .reconnect_timeout_ms        = 10000,
      .network_timeout_ms          = 30000,
      .keep_alive_enable           = true,
      .ping_interval_sec           = 30,
      .skip_cert_common_name_check = false,
      .crt_bundle_attach           = is_https ? esp_crt_bundle_attach : NULL,
      .task_prio                   = 5,
      .task_stack                  = 6 * 1024,
      .buffer_size                 = 8 * 1024,
  };

  websocket_client = esp_websocket_client_init(&ws_cfg);
  if(!websocket_client) {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Client", "Init Failed");
    return ESP_FAIL;
  }

  /* Регистрация обработчика событий */
  esp_err_t err = esp_websocket_register_events(websocket_client, WEBSOCKET_EVENT_ANY, websocket_client_event_handler, NULL);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Client", "Failed Register Events: 0x%x", err);
    esp_websocket_client_destroy(websocket_client);
    websocket_client = NULL;
    return err;
  }

  /* Запуск подключения */
  err = esp_websocket_client_start(websocket_client);
  if(err != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Client", "Failed Start: 0x%x (%s)", err, esp_err_to_name(err));
    esp_websocket_client_destroy(websocket_client);
    websocket_client = NULL;
    return err;
  }

  return ESP_OK;
}

/* Проверка соединения с сервером */
void check_websocket_connect() {
  if(websocket_client && esp_websocket_client_is_connected(websocket_client)) {
    DEBUG_PRINT(LOG_INFO, "WebSocket Client", "Connected to Cloud");
  } else {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Client", "Disconnected");
  }
}

/* ********************************************************** */
/* Обработчик событий WiFi */
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  if(event_id == WIFI_EVENT_STA_DISCONNECTED) websocket_disconnect();
}

/* ********************************************************** */
/* Формируем сообщение и отправляем в очередь */
esp_err_t websocket_client_send_to_queue(websockets_encrypted_message_t* message) {
  /* Проверяем входные данные и существование очереди */
  if(!message || !message->encrypted_data || message->length_data == 0) {
    DEBUG_PRINT(LOG_WARNING, "WebSocket Client Send", "Invalid Message");
    return ESP_FAIL;
  }
  if(websocket_client_queue == NULL) {
    DEBUG_PRINT(LOG_WARNING, "WebSocket Client Send", "Queue Not Initialized");
    return ESP_FAIL;
  }

  /* Создаём копию буфера и формируем копию структуры */
  uint8_t* data_copy = malloc(message->length_data);
  if(!data_copy) {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Client Send", "Memory Allocation Failed");
    return ESP_FAIL;
  }
  memcpy(data_copy, message->encrypted_data, message->length_data);
  websockets_encrypted_message_t msg_copy = {
      .encrypted_data = data_copy,
      .length_data    = message->length_data,
      .timestamp_ms   = message->timestamp_ms,
      .retry_count    = message->retry_count,
      .max_retries    = message->max_retries,
  };

  /* Пытаемся положить в очередь */
  if(xQueueSend(websocket_client_queue, &msg_copy, pdMS_TO_TICKS(100)) != pdTRUE) {
    websockets_encrypted_message_t dropped;
    if(xQueueReceive(websocket_client_queue, &dropped, 0) == pdTRUE) {
      free(dropped.encrypted_data); /* Удаляем самый старый пакет */
      DEBUG_PRINT(LOG_WARNING, "WebSocket Client Send", "Dropped Old Message");
      if(xQueueSend(websocket_client_queue, &msg_copy, 0) != pdTRUE) {
        free(data_copy);
        DEBUG_PRINT(LOG_ERROR, "WebSocket Client Send", "Failed Insert New Message");
        return ESP_FAIL;
      }
    } else {
      free(data_copy);
      DEBUG_PRINT(LOG_ERROR, "WebSocket Client Send", "Queue Full, Drop New");
      return ESP_FAIL;
    }
  }
  return ESP_OK;
}

/* Задача отправки сообщений из очереди с повторными попытками */
static void Task_WebSocketClient_Send(void* pvParameters) {
  vTaskSuspend(xHandle_WebSocketClient);
  websockets_encrypted_message_t message;

  /* Ждем инициализации очереди */
  while(websocket_client_queue == NULL) { vTaskDelay(pdMS_TO_TICKS(100)); }

  while(1) {
    if(xQueueReceive(websocket_client_queue, &message, portMAX_DELAY) == pdTRUE) {
      bool message_sent = false;

      /* Проверка входных данных */
      if(message.encrypted_data == NULL || message.length_data == 0) {
        DEBUG_PRINT(LOG_ERROR, "Task WebSocketClient Send", "Invalid Encrypted Data");
        goto cleanup;
      }

      /* Цикл повторных попыток */
      while(message.retry_count < message.max_retries && !message_sent) {
        /* Проверка на устаревание */
        uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;
        if(now - message.timestamp_ms > 5000) {
          DEBUG_PRINT(LOG_WARNING, "WS Client Send", "Dropped Stale Packet (age %u ms)", now - message.timestamp_ms);
          break;
        }

        /* Проверка соединения */
        if(!websocket_client || !esp_websocket_client_is_connected(websocket_client)) {
          DEBUG_PRINT(LOG_WARNING, "WebSocket Client Send", "No Client or Connection");
          break;
        }

        /* Отправка бинарного пакета */
        int res = esp_websocket_client_send_bin(websocket_client, (const char*) message.encrypted_data, message.length_data, portMAX_DELAY);
        if(res == -1) {
          message.retry_count++;
          if(message.retry_count < message.max_retries) {
            DEBUG_PRINT(LOG_WARNING, "WebSocket Client Send", "Send Failed, Retry %d/%d", message.retry_count, message.max_retries);
            vTaskDelay(pdMS_TO_TICKS(100 * message.retry_count));
          } else {
            DEBUG_PRINT(LOG_ERROR, "WebSocket Client Send", "Failed After %d Attempts", message.max_retries);
          }
        } else {
          message_sent = true;
          // DEBUG_PRINT(LOG_DEBUG, "WebSocket Client Send", "Message Sent (%zu bytes)", message.length_data);
        }
      }

    cleanup:
      /* Освобождаем зашифрованные данные */
      free(message.encrypted_data);
    }
  }
}

// static void Task_PutToQueue(void* pvParameters) {
//   vTaskSuspend(xHandle_PutDataToQueue);
//   static uint32_t counter = 0;
//   while(1) {
//     counter++;
//     // Генерация строки из случайных символов A-Z
//     // int  length          = random_range(100, 1999);  // переменная длина от 100 до 2000
//     int  length          = 2000;                   // переменная длина от 100 до 2000
//     char value_str[2001] = {0};                    // буфер под строку + '\0'
//     for(int i = 0; i < length && i < sizeof(value_str) - 1; i++) {
//       value_str[i] = 'A' + (random_range(0, 25));  // символ от 'A' до 'Z'
//     }
//     cJSON* fict_data = cJSON_CreateObject();
//     if(!fict_data) return;
//     cJSON_AddNumberToObject(fict_data, "Counter", counter);
//     cJSON_AddStringToObject(fict_data, "Value", value_str);
//     char* fict_data_str = cJSON_PrintUnformatted(fict_data);
//     if(!fict_data_str) {
//       DEBUG_PRINT(LOG_ERROR, "Fict Data Sending", "Invalid JSON");
//       cJSON_Delete(fict_data);
//       return;
//     }
//     WEBSOCKET_PRINT(0xFF, WEBSOCKET_CLOUD, "SET", "Stream", "Hello", "Inna", fict_data);
//     free(fict_data_str);
//     cJSON_Delete(fict_data);
//     vTaskDelay(pdMS_TO_TICKS(200));
//   }
// }

/* ********************************************************** */
/* Инициализация WebSocket Client клиента */
void Init_WebSocket_Client(bool is_https) {
  /* Проверяем и создаем очередь если нужно */
  if(websocket_client_queue == NULL) {
    websocket_client_queue = xQueueCreate(WS_QUEUE_SIZE, sizeof(websockets_encrypted_message_t));
    if(!websocket_client_queue) { fatal_error("Init WebSocket Client", "Queue Not Created"); }
    DEBUG_PRINT(LOG_DEBUG, "Init WebSocket Client", "Queue Created");
  }

  /* Проверяем и создаем задачу если нужно */
  if(xHandle_WebSocketClient == NULL) {
    if(xTaskCreate(Task_WebSocketClient_Send, "Task WebSocket Client Send", 6 * 1024, NULL, tskIDLE_PRIORITY + 2, &xHandle_WebSocketClient) != pdPASS) {
      vQueueDelete(websocket_client_queue);
      websocket_client_queue = NULL;
      fatal_error("Init WebSocket Client", "Task Not Created");
    }
    // if(xTaskCreate(Task_PutToQueue, "Task Put To Queue", 4096, NULL, tskIDLE_PRIORITY + 2, &xHandle_PutDataToQueue) != pdPASS) {
    //   vQueueDelete(websocket_client_queue);
    //   websocket_client_queue = NULL;
    //   fatal_error("Init WebSocket Client", "Task Not Created");
    // }
    DEBUG_PRINT(LOG_DEBUG, "Init WebSocket Client", "Task Created");
  }


  /* Регистрация обработчиков событий (однократно) */
  static bool handlers_registered = false;
  if(!handlers_registered) {
    esp_err_t ret = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &wifi_event_handler, NULL);
    if(ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) { DEBUG_PRINT(LOG_WARNING, "Init WebSocket Client", "Event registration: %s", esp_err_to_name(ret)); }
    handlers_registered = true;
  }

  /* Подключаемся только если не подключены */
  if(!websocket_client || !esp_websocket_client_is_connected(websocket_client)) {
    if(websocket_connect(is_https) != ESP_OK) {
      DEBUG_PRINT(LOG_WARNING, "Init WebSocket Client", "Connection Failed");
      return;
    }
  }

  vTaskResume(xHandle_WebSocketClient);
  // vTaskResume(xHandle_PutDataToQueue);

  DEBUG_PRINT(LOG_INFO, "Init WebSocket Client", "");
}

#endif