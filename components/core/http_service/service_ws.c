/* components/core/http_service/websocket.c */
#include <esp_crt_bundle.h>
#include <esp_timer.h>
#include <esp_websocket_client.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>

#include "http_service.h"


/* ********************************************************** */
extern httpd_handle_t http_server;

/* Структура для сообщения в очереди (отправка через WebSocket) */
typedef struct {
  uint8_t* cbor_message; /* CBOR сообщение (владеющий) */
  size_t   cbor_len;     /* Длина CBOR сообщения */
  uint32_t timestamp_ms; /* Метка времени создания (xTaskGetTickCount() * portTICK_PERIOD_MS) */
  uint8_t  retry_count;  /* Сколько раз пытались отправить */
  uint8_t  max_retries;  /* Максимальное число попыток */
} ws_message_t;

/* ********************************************************** */
#define WS_TIMEOUT_MS 5000

/* Флаг готовности */
static bool g_ws_client_ready = false;
static bool g_ws_server_ready = false;

/* Глобальные переменные */
extern uint32_t                      DEV_FW;
static TaskHandle_t                  xHandle_websocket;
static QueueHandle_t                 g_ws_queue       = NULL;
static SemaphoreHandle_t             ws_client_mutex  = NULL;
static esp_websocket_client_handle_t websocket_client = NULL;

/* Прототипы */
static void      disconnect_ws_client_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);
static void      connect_ws_client_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);
static esp_err_t ws_client_connect(bool is_https);

/* ********************************************************** */
typedef struct {
  char*   buf;
  int     total_len;
  int     received;
  int64_t last_update;
} ws_rx_agg_t;
static ws_rx_agg_t g_ws_rx = {0};

/* ********************************************************** */
/* Обработчик событий WebSocket */
static void websocket_client_event_handler(void* arg, esp_event_base_t base, int32_t event_id, void* event_data) {
  esp_websocket_event_data_t* data = (esp_websocket_event_data_t*) event_data;
  switch(event_id) {
    case WEBSOCKET_EVENT_BEGIN: SC_LOG_D("WS Client", "Begin"); break;
    case WEBSOCKET_EVENT_CONNECTED: SC_LOG_D("WS Client", "Connected"); break;
    case WEBSOCKET_EVENT_DISCONNECTED: SC_LOG_D("WS Client", "Disconnected"); break;
    case WEBSOCKET_EVENT_CLOSED: SC_LOG_D("WS Client", "Closed"); break;
    case WEBSOCKET_EVENT_ERROR: SC_LOG_W("WS Client", "Error: %.*s", data->data_len, data->data_ptr); break;
    case WEBSOCKET_EVENT_FINISH: SC_LOG_D("WS Client", "Finish"); break;
    case WEBSOCKET_EVENT_DATA: {
      if(data->op_code != WS_TRANSPORT_OPCODES_TEXT && data->op_code != WS_TRANSPORT_OPCODES_BINARY) break;
      if(data->payload_offset == 0) {
        if(g_ws_rx.buf) {
          free(g_ws_rx.buf);
          memset(&g_ws_rx, 0, sizeof(g_ws_rx));
        }
        g_ws_rx.total_len = data->payload_len;
        g_ws_rx.buf       = (char*) malloc(g_ws_rx.total_len + 1);
        if(!g_ws_rx.buf) {
          SC_LOG_E("WS Client", "Failed Allocate Buff");
          break;
        }
        g_ws_rx.received = 0;
      }
      if(!g_ws_rx.buf) {
        SC_LOG_E("WS Client", "Buff Not Allocated");
        break;
      }
      if(data->payload_offset + data->data_len > g_ws_rx.total_len) {
        SC_LOG_E("WS Client", "Fragment Out Of Range");
        free(g_ws_rx.buf);
        memset(&g_ws_rx, 0, sizeof(g_ws_rx));
        break;
      }
      memcpy(g_ws_rx.buf + data->payload_offset, data->data_ptr, data->data_len);
      g_ws_rx.received += data->data_len;
      g_ws_rx.last_update = esp_timer_get_time();
      if(!data->fin || g_ws_rx.received != g_ws_rx.total_len) break;
      // Print_HEX("WS", (uint8_t*) g_ws_rx.buf, g_ws_rx.total_len);
      JSON* root = CBOR_to_JSON((uint8_t*) g_ws_rx.buf, g_ws_rx.total_len);
      if(!root) {
        SC_LOG_E("WS Client Event Handler", "Failed Parse JSON");
        break;
      }

      /* Извлекаем HEADER, ARGUMENT, VALUE и проверяем поля */
      JSON* header   = JSON_GetObjectItem(root, "HEADER");
      JSON* argument = JSON_GetObjectItem(root, "ARGUMENT");
      JSON* value    = JSON_GetObjectItem(root, "VALUE");
      if(!JSON_IsType(header, JSON_CHECK_STRING) || !JSON_IsType(argument, JSON_CHECK_STRING) || !JSON_IsType(value, JSON_CHECK_OBJECT)) {
        SC_LOG_E("WS Client Event Handler", "Missing Required JSON Fields");
        JSON_Delete(root);
        break;
      }
      const char* header_str   = header->value_str;
      const char* argument_str = argument->value_str;

      /* Проверяем DevSN (используем для авторизации) и определяем целевой SN (DevSN или ModSN) */
      JSON* dev_sn             = JSON_GetObjectItem(value, "DevSN");
      if(!JSON_IsType(dev_sn, JSON_CHECK_STRING)) {
        SC_LOG_E("WS Client Event Handler", "Missing DevSN Fields");
        JSON_Delete(root);
        break;
      }
      const char* dev_sn_str = dev_sn->value_str;
      if(!validate_serial_number(dev_sn_str) || strcmp(dev_sn_str, mcfg.DevSN) != 0) {
        SC_LOG_W("WS Client Event Handler", "Invalid DevSN %s For Device %s", dev_sn_str ? dev_sn_str : "---", mcfg.DevSN);
        JSON_Delete(root);
        break;
      }
      const char* target_sn = NULL;
      JSON*       module_sn = JSON_GetObjectItem(value, "ModSN");
      if(JSON_IsType(module_sn, JSON_CHECK_STRING)) target_sn = module_sn->value_str;
      else target_sn = dev_sn_str;

      /* Преобразуем VALUE в строку */
      char* value_str = JSON_Print(value);
      if(!value_str) {
        SC_LOG_E("WS Client Event Handler", "Failed Convert VALUE to String");
        JSON_Delete(root);
        break;
      }

      /* Маршрутизация по заголовку */
      uint8_t     h_code    = dict_find_code(header_str, header_map);
      uint16_t    a_code    = dict_find_code(argument_str, argument_map);
      meta_data_t meta_data = {.module_sn = target_sn, .a_code = a_code, .h_code = h_code};
      if(a_code != 0) {
        switch(h_code) {
          case 0: Parser_GET(IFACE_WS, &meta_data, value_str); break;
          case 1: Parser_SET(IFACE_WS, &meta_data, value_str); break;
          case 2: Parser_OK(IFACE_WS, &meta_data, value_str); break;
          case 3: Parser_ER(IFACE_WS, &meta_data, value_str); break;
          default: SC_LOG_W("WS Client", "Unknown Header: %s", header_str); break;
        }
      } else SC_LOG_W("WS Client", "Unknown Argument");

      /* Освобождаем память */
      if(value_str) free(value_str);
      JSON_Delete(root);

      if(g_ws_rx.buf) free(g_ws_rx.buf);
      memset(&g_ws_rx, 0, sizeof(g_ws_rx));
      break;
    }
    default: break;
  }
}

/* ********************************************************** */
/* Инициализация и подключение WebSocket */
static esp_err_t ws_client_connect(bool is_https) {
  esp_websocket_client_handle_t current_client = NULL;

  /* Весь блок проверки существующего клиента под мьютексом */
  if(ws_client_mutex) xSemaphoreTake(ws_client_mutex, portMAX_DELAY);

  current_client = websocket_client;

  /* Если клиент существует, пытаемся использовать его */
  if(current_client) {
    /* Проверка - может уже подключен */
    if(esp_websocket_client_is_connected(current_client)) {
      if(ws_client_mutex) xSemaphoreGive(ws_client_mutex);
      SC_LOG_D("WS Client Connect", "Already Connected");
      return ESP_OK;
    }

    /* Пытаемся переподключить существующий клиент */
    SC_LOG_W("WS Client Connect", "Client Exists (0x%p), Attempting Connection", current_client);
    esp_err_t err = esp_websocket_client_start(current_client);

    if(err == ESP_OK) {
      /* Даем время на установку соединения */
      vTaskDelay(pdMS_TO_TICKS(500));
      if(esp_websocket_client_is_connected(current_client)) {
        if(ws_client_mutex) xSemaphoreGive(ws_client_mutex);
        SC_LOG_I("WS Client Connect", "Reconnected Successfully");
        return ESP_OK;
      }
    }

    /* Не удалось переподключить - уничтожаем клиент */
    SC_LOG_W("WS Client Connect", "Reconnection Failed (err=0x%X), Cleaning Up", err);
    esp_websocket_client_stop(current_client);
    esp_websocket_client_destroy(current_client);
    websocket_client = NULL;
    /* current_client теперь невалидный, не используем его */
  }

  /* Освобождаем мьютекс - клиент гарантированно NULL */
  if(ws_client_mutex) xSemaphoreGive(ws_client_mutex);

  /* Даем время на завершение очистки */
  vTaskDelay(pdMS_TO_TICKS(100));

  /* Формируем URL */
  char   url[256];
  size_t url_length = snprintf(url, sizeof(url), "%s%s/ws?DevSN=%s&DevName=%s&DevFW=%lu", is_https ? "wss://" : "ws://", mcfg.SrvDomain, mcfg.DevSN,
                               mcfg.DevName, DEV_FW);
  if(url_length <= 0 || url_length >= sizeof(url)) {
    SC_LOG_E("WS Client Connect", "URL Too Long");
    return ESP_FAIL;
  }
  SC_LOG_I("WS Client Connect", "%s", url);

  /* Настраиваем, создаем нового клиента */
  esp_websocket_client_config_t ws_cfg = {
      .uri                         = url,
      .transport                   = is_https ? WEBSOCKET_TRANSPORT_OVER_SSL : WEBSOCKET_TRANSPORT_OVER_TCP,
      /* SSL настройки */
      .cert_pem                    = is_https ? ISRG_ROOT_X1_PEM : NULL,
      .crt_bundle_attach           = NULL,
      .use_global_ca_store         = false,
      // .cert_pem                    = NULL,
      // .crt_bundle_attach           = is_https ? esp_crt_bundle_attach : NULL,
      // .use_global_ca_store         = false,
      .skip_cert_common_name_check = !is_https,

      /* Таймауты и переподключение */
      .disable_auto_reconnect      = false,
      .reconnect_timeout_ms        = WS_TIMEOUT_MS,
      .network_timeout_ms          = 60000,
      .enable_close_reconnect      = true,
      /* Keep-alive и ping-pong */
      .keep_alive_enable           = true,
      .ping_interval_sec           = 30,
      .pingpong_timeout_sec        = 15,
      .disable_pingpong_discon     = false,
      /* Параметры задачи */
      .task_name                   = "WS Client",
      .task_prio                   = 8,
      .task_stack                  = 8192,
      .buffer_size                 = 6144,
      .user_context                = NULL,
  };
  esp_websocket_client_handle_t new_client = esp_websocket_client_init(&ws_cfg);
  if(!new_client) {
    SC_LOG_E("WS Client Connect", "Init Failed");
    return ESP_FAIL;
  }

  /* Регистрируем обработчик событий */
  esp_err_t err = esp_websocket_register_events(new_client, WEBSOCKET_EVENT_ANY, websocket_client_event_handler, NULL);
  if(err != ESP_OK) {
    SC_LOG_E("WS Client Connect", "Failed Register Events: 0x%X (%s)", err, esp_err_to_name(err));
    esp_websocket_client_destroy(new_client);
    return err;
  }

  /* Сохраняем новый клиент под мьютексом */
  if(ws_client_mutex) xSemaphoreTake(ws_client_mutex, portMAX_DELAY);
  websocket_client = new_client;
  if(ws_client_mutex) xSemaphoreGive(ws_client_mutex);

  /* Запуск подключения */
  err = esp_websocket_client_start(new_client);
  if(err != ESP_OK) {
    SC_LOG_E("WS Client Connect", "Failed Start: 0x%X (%s)", err, esp_err_to_name(err));
    esp_websocket_client_stop(new_client);
    esp_websocket_client_destroy(new_client);
    if(ws_client_mutex) xSemaphoreTake(ws_client_mutex, portMAX_DELAY);
    websocket_client = NULL;
    if(ws_client_mutex) xSemaphoreGive(ws_client_mutex);
    return err;
  }
  return ESP_OK;
}

/* ********************************************************** */
/* Формируем сообщение и отправляем в очередь */
esp_err_t WS_Send(void* meta_data, JSON* value, const char* log_level, const char* title, const char* message) {
  /* Проверяем готовность WS клиента */
  if(!g_ws_client_ready && !g_ws_server_ready) return ESP_ERR_INVALID_STATE;

  /* Подготавливаем данные */
  meta_data_t* metadata  = (meta_data_t*) meta_data;
  const char*  module_sn = metadata->module_sn;
  const char*  header    = dict_find_str(metadata->h_code, header_map);
  const char*  argument  = dict_find_str(metadata->a_code, argument_map);
  /* Проверяем входные данные */
  if(!module_sn || !header || !argument || !title || !message) {
    SC_LOG_E("WS Send", "Invalid Input Data: ModSN: %s | H: %s | A: %s | T: %s | M: %s", module_sn, header, argument, title, message);
    return ESP_ERR_INVALID_ARG;
  }

  /* Создаем основной JSON-объект для VALUE */
  JSON* value_object = JSON_CreateObject();
  if(!value_object) {
    SC_LOG_E("WS Send", "Failed Create Value Object");
    return ESP_FAIL;
  }

  /* Добавляем базовые поля в объект value */
  JSON_AddStringToObject(value_object, "DevSN", mcfg.DevSN);
  JSON_AddStringToObject(value_object, "ModSN", module_sn);
  JSON_AddStringToObject(value_object, "Title", title);
  JSON_AddStringToObject(value_object, "Message", message);

  /* Обрабатываем value (payload) */
  JSON*       value_copy = value ? JSON_Duplicate(value) : JSON_CreateObject();
  log_level_t msg_level  = LOG_LEVEL_INFO;
  if(strcmp(log_level, LOG_ERROR) == 0) msg_level = LOG_LEVEL_ERROR;
  else if(strcmp(log_level, LOG_WARNING) == 0) msg_level = LOG_LEVEL_WARNING;
  else if(strcmp(log_level, LOG_INFO) == 0) msg_level = LOG_LEVEL_INFO;
  else if(strcmp(log_level, LOG_DEBUG) == 0) msg_level = LOG_LEVEL_DEBUG;
  if(msg_level <= mcfg.WSLogLevel) {
    static char time_str[64];
    struct tm   time_info;
    esp_err_t   err = WiFi_Get_Local_Time(&time_info);
    if(err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
      SC_LOG_W("WS Send", "Get Local Time");
      JSON_Delete(value_copy);
      JSON_Delete(value_object);
    }
    strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
    uint16_t option_str_length = strlen(title) + strlen(message) + strlen("Title:  | Message : ") + 1;
    char     option_str[option_str_length];
    snprintf(option_str, sizeof(option_str), "Title: %s | Message : %s", title, message);
    const char* log_type =
        (msg_level == LOG_LEVEL_INFO || msg_level == LOG_LEVEL_DEBUG) ? LOG_INFO : ((msg_level == LOG_LEVEL_WARNING) ? LOG_WARNING : LOG_ERROR);
    Option options[1] = {
        {.log_level = log_type, .timestamp = time_str, .type = TYPE_STRING, .str_value = option_str},
    };
    JSON* result_array = create_json_data(value_copy, "CFG.Log", options, sizeof(options) / sizeof(options[0]));
    if(!result_array) {
      SC_LOG_E("WS Send", "Add Option");
      JSON_Delete(value_copy);
      JSON_Delete(value_object);
    }
  }
  JSON_AddItemToObject(value_object, "Payload", value_copy);

  /* Создаем главный JSON объект и преобразуем в строку */
  JSON* root_object = JSON_CreateObject();
  if(!root_object) {
    SC_LOG_E("WS Send", "Failed Create Root Object");
    JSON_Delete(value_object);
    return ESP_FAIL;
  }
  JSON_AddStringToObject(root_object, "HEADER", header);
  JSON_AddStringToObject(root_object, "ARGUMENT", argument);
  JSON_AddItemToObject(root_object, "VALUE", value_object);

  /* Конвертируем в CBOR */
  size_t   cbor_len  = 0;
  uint8_t* cbor_data = JSON_to_CBOR(root_object, &cbor_len);
  // Print_HEX(argument, cbor_data, cbor_len);
  JSON_Delete(root_object);
  if(!cbor_data) {
    SC_LOG_E("WS Send", "Failed Create CBOR");
    return ESP_FAIL;
  }
  ws_message_t msg = {
      .cbor_message = cbor_data,
      .cbor_len     = cbor_len,
      .timestamp_ms = pdTICKS_TO_MS(xTaskGetTickCount()),
      .retry_count  = 0,
      .max_retries  = 3,
  };

  /* Отправляем в очередь */
  if(xQueueSend(g_ws_queue, &msg, pdMS_TO_TICKS(100)) != pdTRUE) {
    ws_message_t old_msg;
    if(xQueueReceive(g_ws_queue, &old_msg, 0) == pdTRUE) {
      if(old_msg.cbor_message) free(old_msg.cbor_message);
      SC_LOG_W("WS Send", "Dropped Old Message, Queue Full");
      if(xQueueSend(g_ws_queue, &msg, 0) != pdTRUE) {
        free(cbor_data);
        SC_LOG_E("WS Send", "Queue Still Full, Message Dropped");
        return ESP_FAIL;
      }
    } else {
      free(cbor_data);
      SC_LOG_E("WS Send", "Queue Full, Message Dropped");
      return ESP_FAIL;
    }
  }
  return ESP_OK;
}

/* Задача отправки сообщений из очереди с повторными попытками */
static void websocket_sender_task(void* pvParameters) {
  /* Ждем инициализации очереди */
  while(!g_ws_client_ready && !g_ws_server_ready) vTaskDelay(pdMS_TO_TICKS(250));

  ws_message_t msg = {0};
  while(1) {
    if(xQueueReceive(g_ws_queue, &msg, portMAX_DELAY) != pdTRUE) continue;

    /* Проверка данных и подготовка перед отправкой */
    if(!msg.cbor_message || msg.cbor_len == 0) {
      SC_LOG_W("WS Sender", "Invalid CBOR Message");
      if(msg.cbor_message) free(msg.cbor_message);
      continue;
    }
    uint32_t start_time  = pdTICKS_TO_MS(xTaskGetTickCount());
    bool     client_sent = false;
    bool     server_sent = false;

    /* Основной цикл повторных попыток */
    for(int attempt = 0; attempt <= msg.max_retries; attempt++) {
      /* Проверка таймаута */
      uint32_t now = pdTICKS_TO_MS(xTaskGetTickCount());
      if((now - start_time) > WS_TIMEOUT_MS) {
        SC_LOG_W("WS Sender", "Timeout After %d ms", WS_TIMEOUT_MS);
        break;
      }

      /* ОТПРАВКА КЛИЕНТУ (в облако) */
      if(!client_sent) {
        esp_websocket_client_handle_t client = websocket_client;
        if(client && esp_websocket_client_is_connected(client) &&
           esp_websocket_client_send_bin(client, (char*) msg.cbor_message, msg.cbor_len, pdMS_TO_TICKS(1000)) != -1) {
          client_sent = true;
        }
      }

      /* ОТПРАВКА СЕРВЕРУ (локальные клиенты) */
      if(!server_sent) {
        size_t         fds = CONFIG_LWIP_MAX_LISTENING_TCP;
        int            client_fds[fds];
        httpd_handle_t server = http_server;
        if(httpd_get_client_list(server, &fds, client_fds) == ESP_OK) {
          httpd_ws_frame_t ws_pkt      = {.type = HTTPD_WS_TYPE_BINARY, .payload = msg.cbor_message, .len = msg.cbor_len};
          bool             has_clients = false;
          bool             all_ok      = true;
          for(size_t i = 0; i < fds; i++) {
            if(httpd_ws_get_fd_info(server, client_fds[i]) == HTTPD_WS_CLIENT_WEBSOCKET) {
              has_clients = true;
              if(httpd_ws_send_frame_async(server, client_fds[i], &ws_pkt) != ESP_OK) {
                all_ok = false;
                SC_LOG_W("WS Sender", "Failed Client %d", client_fds[i]);
              }
            }
          }
          if(!has_clients || all_ok) server_sent = true; /* Считается успешным если отправилось клиентам или нет клиентов */
        }
      }

      /* Если оба интерфейса отправили - выходим */
      if(client_sent && server_sent) break;

      /* Если не все отправили и есть еще попытки */
      if(attempt < msg.max_retries) {
        int delay_ms = 100 * (attempt + 1);
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
      }
    }

    /* Освобождаем CBOR буфер */
    if(msg.cbor_message) free(msg.cbor_message);
    memset(&msg, 0, sizeof(msg));
  }

  SC_LOG_E("WS Sender", "Task Stopped");
  vTaskDelete(NULL);
}


/* ********************************************************** */
/* ********************************************************** */
/* WEBSOCKET CLIENT */
/* Остановка WS Client */
static void disconnect_ws_client_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  SC_LOG_I("WS Client", "Network Disonnected");
  if(!g_ws_client_ready) return;

  /* Сохраняем текущий клиент */
  esp_websocket_client_handle_t client_to_destroy = websocket_client;
  websocket_client                                = NULL;

  /* Останавливаем и уничтожаем WebSocket клиент */
  if(client_to_destroy) {
    esp_websocket_client_stop(client_to_destroy);
    esp_websocket_client_destroy(client_to_destroy);
    SC_LOG_D("WS Client", "WS Client Destroyed");
  }

  /* Очищаем очередь сообщений */
  if(g_ws_queue) {
    ws_message_t msg;
    while(xQueueReceive(g_ws_queue, &msg, 0) == pdTRUE) {
      if(msg.cbor_message) free(msg.cbor_message);
      memset(&msg, 0, sizeof(msg));
    }
  }

  /* Приостанавливаем задачу отправки */
  if(xHandle_websocket) {
    vTaskSuspend(xHandle_websocket);
    SC_LOG_I("WS Client Suspend", "");
  }
}

/* Запуск WS Client */
static void connect_ws_client_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  if(!g_ws_client_ready) return;
  if(xHandle_websocket) {
    vTaskResume(xHandle_websocket);
    SC_LOG_D("WS Client", "Sender Task Resumed");
  }

  /* Подключаемся к серверу, пробуем WSS */
  vTaskDelay(pdMS_TO_TICKS(1000));
  esp_err_t ret = ws_client_connect(true);
  if(ret == ESP_OK) {
    int       wait_ms     = 0;
    const int max_wait_ms = WS_TIMEOUT_MS;
    bool      connected   = false;
    while(wait_ms < max_wait_ms) {
      esp_websocket_client_handle_t client = NULL;
      if(ws_client_mutex) xSemaphoreTake(ws_client_mutex, portMAX_DELAY);
      client = websocket_client;
      if(ws_client_mutex) xSemaphoreGive(ws_client_mutex);
      if(client && esp_websocket_client_is_connected(client)) {
        connected = true;
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(250));
      wait_ms += 250;
    }
    if(connected) return SC_LOG_I("WS Client", "WSS Connected");

    /* Отключаем неудачное WSS подключение, пытаемся по WS */
    esp_websocket_client_handle_t client_to_stop = NULL;
    if(ws_client_mutex) xSemaphoreTake(ws_client_mutex, portMAX_DELAY);
    client_to_stop   = websocket_client;
    websocket_client = NULL;
    if(ws_client_mutex) xSemaphoreGive(ws_client_mutex);
    if(client_to_stop) {
      esp_websocket_client_stop(client_to_stop);
      esp_websocket_client_destroy(client_to_stop);
    }
    if(g_ws_queue) {
      ws_message_t msg;
      while(xQueueReceive(g_ws_queue, &msg, 0) == pdTRUE) {
        if(msg.cbor_message) free(msg.cbor_message);
        memset(&msg, 0, sizeof(msg));
      }
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }

  /* Пробуем WS */
  ret = ws_client_connect(false);
  if(ret != ESP_OK) SC_LOG_E("WS Client", "WS Connection Failed: 0x%X", ret);
}


/* ********************************************************** */
/* ********************************************************** */
/* WEBSOCKET SERVER */
/* Инициализация Web Socket */
void Init_WebSocket(void) {
  /* Создать мьютекс для защиты глобальных переменных */
  ws_client_mutex = xSemaphoreCreateMutex();
  if(!ws_client_mutex) Fatal_Error("Init WebSocket", "Mutex Creation Failed");

  /* Создаем очередь на 4 сообщения */
  g_ws_queue = xQueueCreate(4, sizeof(ws_message_t));
  if(!g_ws_queue) Fatal_Error("Init WebSocket", "Queue Not Created");

  /* Регистрируем обработчики событий и создаем задачу отправки */
  esp_err_t err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_STOP, &disconnect_ws_client_handler, NULL);
  if(err != ESP_OK) Fatal_Error("Init WebSocket", "Event Registration STA Stop");
  err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &disconnect_ws_client_handler, NULL);
  if(err != ESP_OK) Fatal_Error("Init WebSocket", "Event Registration STA Disconnected");
  err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &connect_ws_client_handler, NULL);
  if(err != ESP_OK) Fatal_Error("Init WebSocket", "Event Registration STA Got IP Address");
  if(xTaskCreate(websocket_sender_task, "WebSocket Sender Task", 6144, NULL, 16, &xHandle_websocket) != pdPASS) {
    vQueueDelete(g_ws_queue);
    g_ws_queue = NULL;
    Fatal_Error("Init WebSocket", "Task Not Created");
  }

  /* Устанавливаем флаги готовности */
  g_ws_client_ready = true;
  g_ws_server_ready = true;

  vTaskResume(xHandle_websocket);
  SC_LOG_I("Init WebSocket", "");
}
