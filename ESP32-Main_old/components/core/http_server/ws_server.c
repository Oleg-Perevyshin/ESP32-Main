/* components/http_server/ws_server.c */

#include "../../main/main.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_SERVER)

#include <cJSON.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/system_console/system_console.h"
#include "http_server.h"

/* ********************************************************** */
/* Дескриптор задачи */
TaskHandle_t xHandle_WebSocketServer;

#define WS_QUEUE_SIZE 3
static QueueHandle_t websocket_server_queue = NULL;

/* Структура для отправки сообщения в WebSocket */
typedef struct {
  httpd_req_t* req;
} ws_server_context_t;
ws_server_context_t ws_server_context;

/* ********************************************************** */
/* Обработчик для WebSocket (сохранение контекста соединения, обработка принятых пакетов) */
esp_err_t ws_handler(httpd_req_t* req) {
  /* Сохранение контекста подключения для метода GET */
  if(req->method == HTTP_GET) {
    ws_server_context.req = req;
    DEBUG_PRINT(LOG_INFO, "ws_handler", "New Connected, req: %p", req);
    return ESP_OK;
  }

  /* Получаем длину кадра и проверяем пакет */
  httpd_ws_frame_t ws_pkt;
  memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));

  esp_err_t res = httpd_ws_recv_frame(req, &ws_pkt, 0);
  if(res != ESP_OK || ws_pkt.len == 0 || ws_pkt.type != HTTPD_WS_TYPE_BINARY) return ESP_FAIL;

  /* Проверка на закрытие соединения */
  if(ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
    DEBUG_PRINT(LOG_INFO, "ws_handler", "WebSocket Server Connect Closed");
    if(ws_server_context.req) ws_server_context.req = NULL;
    return ESP_OK;
  }

  /* Выделяем буфер для пакета */
  uint8_t* buf = calloc(1, ws_pkt.len + 1);
  if(!buf) {
    DEBUG_PRINT(LOG_ERROR, "ws_handler", "Memory Allocation Failed");
    return ESP_ERR_NO_MEM;
  }
  ws_pkt.payload = buf;

  /* Получаем пакет */
  res            = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
  if(res != ESP_OK) {
    free(buf);
    DEBUG_PRINT(LOG_ERROR, "ws_handler", "Receive Frame");
    return res;
  }

  /* Обработка зашифрованного пакета */
  cJSON* decodedJson = NULL;
  res                = decrypt_data((char*) ws_pkt.payload, ws_pkt.len, &decodedJson);
  free(buf);
  if(res != ESP_OK) { return res; }

  /* Извлекаем HEADER, ARGUMENT и VALUE */
  const char* header          = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(decodedJson, "HEADER"));
  const char* argument        = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(decodedJson, "ARGUMENT"));
  cJSON*      value           = cJSON_GetObjectItemCaseSensitive(decodedJson, "VALUE");
  char*       value_as_string = NULL;

  if(cJSON_IsObject(value) || cJSON_IsArray(value) || cJSON_IsNull(value)) {
    value_as_string = cJSON_PrintUnformatted(value);
    if(!value_as_string) {
      cJSON_Delete(decodedJson);
      DEBUG_PRINT(LOG_ERROR, "ws_handler", "Convert VALUE to String");
      return ESP_FAIL;
    }
  } else {
    DEBUG_PRINT(LOG_ERROR, "ws_handler", "VALUE is not Object or Null");
    cJSON_Delete(decodedJson);
    return ESP_FAIL;
  }

  /* Проверяем наличие заголовка и аргумента */
  if(!header || !argument) {
    free(value_as_string);
    cJSON_Delete(decodedJson);
    DEBUG_PRINT(LOG_ERROR, "ws_handler", "JSON Structure");
    return ESP_FAIL;
  }

  const char* dev_sn    = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(value, "DevSN"));
  const char* module_sn = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(value, "ModuleSN"));
  if(!dev_sn || strcmp(dev_sn, config.DevSN) != 0 || !module_sn) {
    cJSON_Delete(decodedJson);
    return ESP_FAIL;
  }

  if(strcmp(header, "GET") == 0) {
    ParserGET(module_sn, WEBSOCKET_LOCAL, argument, value_as_string);
  } else if(strcmp(header, "SET") == 0) {
    ParserSET(module_sn, WEBSOCKET_LOCAL, argument, value_as_string);
  } else if(strcmp(header, "OK!") == 0) {
    ParserOK(module_sn, WEBSOCKET_LOCAL, argument, value_as_string);
  } else if(strcmp(header, "ER!") == 0) {
    ParserER(module_sn, WEBSOCKET_LOCAL, argument, value_as_string);
  } else {
    DEBUG_PRINT(LOG_ERROR, "WS HEADER", "Unknown Header");
  }

  /* Освобождаем память */
  free(value_as_string);
  cJSON_Delete(decodedJson);

  return ESP_OK;
}

/* ********************************************************** */
/* Формируем сообщение и отправляем в очередь */
esp_err_t websocket_server_send_to_queue(websockets_encrypted_message_t* message) {
  /* Проверяем входные данные */
  if(!message || !message->encrypted_data || message->length_data == 0) {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Server Send", "Invalid Message");
    return ESP_FAIL;
  }

  /* Создаём копию буфера и формируем копию структуры */
  uint8_t* data_copy = malloc(message->length_data);
  if(!data_copy) {
    DEBUG_PRINT(LOG_ERROR, "WebSocket Server Send", "Memory Allocation Failed");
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

  if(websocket_server_queue) {
    /* Пытаемся положить в очередь */
    if(xQueueSend(websocket_server_queue, &msg_copy, pdMS_TO_TICKS(100)) != pdTRUE) {
      websockets_encrypted_message_t dropped;
      if(xQueueReceive(websocket_server_queue, &dropped, 0) == pdTRUE) {
        free(dropped.encrypted_data); /* Удаляем самый старый пакет */
        DEBUG_PRINT(LOG_WARNING, "WebSocket Server Send", "Dropped Old Message");
        if(xQueueSend(websocket_server_queue, &msg_copy, 0) != pdTRUE) {
          free(data_copy);
          DEBUG_PRINT(LOG_ERROR, "WebSocket Server Send", "Failed Insert New Message");
          return ESP_FAIL;
        }
      } else {
        free(data_copy);
        DEBUG_PRINT(LOG_ERROR, "WebSocket Server Send", "Queue Full, Drop New");
        return ESP_FAIL;
      }
    }
  }
  return ESP_OK;
}

/* Задача отправки сообщений из очереди с повторными попытками */
static void Task_WebSocketServer_Send(void* pvParameters) {
  websockets_encrypted_message_t message;

  while(1) {
    if(xQueueReceive(websocket_server_queue, &message, portMAX_DELAY) == pdTRUE) {
      bool message_sent = false;

      /* Проверка входных данных */
      if(message.encrypted_data == NULL || message.length_data == 0) {
        DEBUG_PRINT(LOG_ERROR, "Task WebSocketServer Send", "Invalid Encrypted Data");
        goto cleanup;
      }

      /* Цикл повторных попыток */
      while(message.retry_count < message.max_retries && !message_sent) {
        /* Проверка на устаревание */
        uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;
        if(now - message.timestamp_ms > 5000) {
          DEBUG_PRINT(LOG_WARNING, "WS Send", "Dropped Stale Packet (age %u ms)", now - message.timestamp_ms);
          break; /* Выходим, не отправляем */
        }

        /* Получаем список клиентов */
        size_t         fds = CONFIG_LWIP_MAX_LISTENING_TCP;
        int            client_fds[fds];
        httpd_handle_t server_handle = http_server;

        if(httpd_get_client_list(server_handle, &fds, client_fds) != ESP_OK) {
          message.retry_count++;
          if(message.retry_count < message.max_retries) vTaskDelay(pdMS_TO_TICKS(100 * message.retry_count));
          continue;
        }

        /* Создаем WebSocket пакет */
        httpd_ws_frame_t ws_pkt    = {.type = HTTPD_WS_TYPE_BINARY, .payload = message.encrypted_data, .len = message.length_data};

        /* Отправляем сообщение всем WebSocket клиентам */
        bool send_success          = true;
        bool has_websocket_clients = false;

        for(size_t i = 0; i < fds; i++) {
          int client_info = httpd_ws_get_fd_info(server_handle, client_fds[i]);
          if(client_info == HTTPD_WS_CLIENT_WEBSOCKET) {
            has_websocket_clients = true;
            if(httpd_ws_send_frame_async(server_handle, client_fds[i], &ws_pkt) != ESP_OK) {
              send_success = false;
              DEBUG_PRINT(LOG_WARNING, "Task WebSocketServer Send", "Failed Send to Client %d", client_fds[i]);
            }
          }
        }

        /* Если нет WebSocket клиентов или отправка успешна - выходим из цикла */
        if(!has_websocket_clients) {
          DEBUG_PRINT(LOG_DEBUG, "Task WebSocketServer Send", "No WebSocket Clients Connected");
          message_sent = true; /* Не считаем ошибкой - просто нет клиентов */
        } else if(send_success) {
          message_sent = true;
          DEBUG_PRINT(LOG_DEBUG, "Task WebSocketServer Send", "Message Sent to %zu Clients", fds);
        } else {
          message.retry_count++;
          if(message.retry_count < message.max_retries) {
            DEBUG_PRINT(LOG_DEBUG, "Task WebSocketServer Send", "Retry %d/%d", message.retry_count, message.max_retries);
            vTaskDelay(pdMS_TO_TICKS(100 * message.retry_count));
          }
        }
      }

      /* Логируем ошибку если все попытки не удались */
      if(!message_sent) { DEBUG_PRINT(LOG_WARNING, "Task WebSocketServer Send", "Failed After %d Attempts", message.max_retries); }

    cleanup:
      /* Освобождаем зашифрованные данные */
      free(message.encrypted_data);
    }
  }
}

/* ********************************************************** */
/* Инициализация WebSocket Server */
esp_err_t Init_WebSocket_Server(void) {
  /* Создаем очередь на 3 сообщения */
  websocket_server_queue = xQueueCreate(WS_QUEUE_SIZE, sizeof(websockets_encrypted_message_t));
  if(!websocket_server_queue) fatal_error("Init WebSocket Server", "Queue Not Created");

  /* Создаем задачу обработки */
  if(xTaskCreate(Task_WebSocketServer_Send, "Task WebSocket Server Send", 4096, NULL, tskIDLE_PRIORITY + 1, &xHandle_WebSocketServer) != pdPASS) {
    fatal_error("Init WebSocket Server", "Task Not Created");
  }
  DEBUG_PRINT(LOG_INFO, "Init WebSocket Server", "");
  return ESP_OK;
}

#endif