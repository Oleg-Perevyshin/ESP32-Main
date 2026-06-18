/* components/core/http_service/http_client.c */
#include <esp_crc.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <inttypes.h>

#include "http_service.h"


/* ********************************************************** */
#ifndef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#error "MBEDTLS_CERTIFICATE_BUNDLE must be enabled in sdkconfig"
#endif
#ifndef CONFIG_ESP_TLS_USING_MBEDTLS
#error "ESP_TLS_USING_MBEDTLS must be enabled"
#endif

/* Константы */
#define HTTP_BUF_SIZE                4096
#define HTTP_TX_BUF_SIZE             2048
#define HTTP_TIMEOUT_MS              15000
#define HTTP_MAX_REDIRECT            2
#define HTTP_TASK_STACK              4096
#define HTTP_FW_TASK_STACK           8192
#define HTTP_USE_HTTP_IF_HTTPS_FAILS 1
#define HTTP_PROTOCOL_RETRY_DELAY_MS 500

extern const char* DEV_ID;

/* Структура запросов */
typedef enum {
  HTTP_REQ_HEALTHCHECK,
  HTTP_REQ_DEV_METADATA,
  HTTP_REQ_FIRMWARE,
  HTTP_REQ_MAX,
} http_req_type_t;

/* Структура контекста */
typedef struct {
  /* Основные параметры запроса */
  const char* domain;
  const char* catalog_id;
  /* Callback'и */
  http_progress_callback_t progress_cb;
  /* Состояние */
  FILE*  file_handle;
  size_t bytes_received;
  /* Числовые параметры (упакованы) */
  uint32_t type : 8;
  uint32_t expected_crc;
  size_t   total_file_size;
  /* Буфер ответа */
  char*  response_buffer;
  size_t buffer_size;
} http_ctx_t;

/* Вспомогательные функции */
static inline bool is_network_available(void) { return Check_Network_Connection(); }

/* Парсеры ответов */
static esp_err_t parse_healthcheck_response(const char* response, http_result_t* result) {
  JSON* root = JSON_Parse(response);
  if(!root) {
    SC_LOG_W("HTTP Client", "Failed Parse Healthcheck Response");
    return ESP_FAIL;
  }
  JSON* status   = JSON_GetObjectItem(root, "Status");
  JSON* database = JSON_GetObjectItem(root, "Database");
  if(JSON_IsType(status, JSON_CHECK_STRING) && JSON_IsType(database, JSON_CHECK_STRING)) {
    if(strcmp(status->value_str, "OK") != 0 || strcmp(database->value_str, "Connected") != 0) {
      SC_LOG_W("HTTP Client", "Server Health Invalid");
      JSON_Delete(root);
      return ESP_FAIL;
    }
  } else {
    JSON_Delete(root);
    SC_LOG_W("HTTP Client", "Invalid Healthcheck JSON Object");
    return ESP_FAIL;
  }
  SC_LOG_I("HTTP Client", "Server Healthcheck OK");
  JSON_Delete(root);
  return ESP_OK;
}

static esp_err_t parse_metadata_response(const char* response, http_result_t* result) {
  JSON* root = JSON_Parse(response);
  if(!root) {
    SC_LOG_W("HTTP Client", "Failed Parse Metadata Response");
    return ESP_FAIL;
  }
  JSON* catalog_id = JSON_GetObjectItem(root, "CatalogID");
  JSON* ver_fw     = JSON_GetObjectItem(root, "VerFW");
  JSON* file_size  = JSON_GetObjectItem(root, "FileSize");
  JSON* crc32      = JSON_GetObjectItem(root, "CRC32");
  if(!JSON_IsType(catalog_id, JSON_CHECK_STRING) || !JSON_IsType(ver_fw, JSON_CHECK_NUMBER) || !JSON_IsType(file_size, JSON_CHECK_NUMBER) ||
     !JSON_IsType(crc32, JSON_CHECK_NUMBER)) {
    SC_LOG_W("HTTP Client", "Invalid Metadata JSON Object");
    JSON_Delete(root);
    return ESP_FAIL;
  }
  result->total_file_size = (size_t) file_size->value_num;
  result->crc32           = (uint32_t) crc32->value_num;
  mcfg.ModFW              = ver_fw->value_num;
  snprintf(mcfg.PathFW, sizeof(mcfg.PathFW), "/storage/%s.bin", catalog_id->value_str);
  SC_LOG_D("HTTP Client", "Metadata | CatalogID: %s, VerFW: %d, FileSize: %d, CRC32: 0x%08X", catalog_id->value_str, ver_fw->value_num,
           file_size->value_num, crc32->value_num);
  JSON_Delete(root);
  return ESP_OK;
}

static void progress_log_callback(uint8_t percent) {
  static uint8_t last_logged = 0;
  if(percent % 5 == 0 && percent != last_logged) {
    SC_LOG_I("Firmware Download", "Progress: %d%% For %s", percent, mcfg.ModSN);
    last_logged       = percent;

    JSON* module_list = GetModuleList(ALL_MODULES, "CFG.ModList", percent);
    if(module_list) {
      meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
      WS_Send(&meta_data, module_list, LOG_INFO, "Firmware Download", "...");
      JSON_Delete(module_list);
    } else SC_LOG_E("Firmware Download", "Create module_list");
  }
}

/* Обработчик событий HTTP */
static esp_err_t http_event_handler(esp_http_client_event_t* evt) {
  http_ctx_t* ctx = (http_ctx_t*) evt->user_data;
  if(!ctx) return ESP_FAIL;

  switch(evt->event_id) {
    case HTTP_EVENT_ON_DATA: {
      if(evt->data_len == 0) break;
      if(ctx->type == HTTP_REQ_HEALTHCHECK || ctx->type == HTTP_REQ_DEV_METADATA) {
        size_t new_size = ctx->buffer_size + evt->data_len + 1;
        char*  new_buf  = realloc(ctx->response_buffer, new_size);
        if(!new_buf) return ESP_ERR_NO_MEM;
        ctx->response_buffer = new_buf;
        memcpy(ctx->response_buffer + ctx->buffer_size, evt->data, evt->data_len);
        ctx->buffer_size += evt->data_len;
        ctx->response_buffer[ctx->buffer_size] = '\0';
      }

      else if(ctx->type == HTTP_REQ_FIRMWARE && ctx->file_handle) {
        size_t written = fwrite(evt->data, 1, evt->data_len, ctx->file_handle);
        if(written != evt->data_len) return ESP_FAIL;
        ctx->bytes_received += written;
        if(ctx->total_file_size > 0 && ctx->progress_cb) ctx->progress_cb((ctx->bytes_received * 100) / ctx->total_file_size);
      }
      break;
    }

    case HTTP_EVENT_DISCONNECTED:
      if(ctx->file_handle) {
        fclose(ctx->file_handle);
        ctx->file_handle = NULL;
      }
      break;

    case HTTP_EVENT_ERROR: SC_LOG_E("HTTP Event Handler", ""); break;

    default: break;
  }
  return ESP_OK;
}

/* Выполнение HTTP запроса */
/* Изменить в perform_request */
static esp_err_t perform_request(http_ctx_t* ctx, http_result_t* result) {
  if(!ctx || !result) return ESP_ERR_INVALID_ARG;
  static const char* const url_tmpl[] = {
      [HTTP_REQ_HEALTHCHECK]  = "%s://%s/healthcheck",
      [HTTP_REQ_DEV_METADATA] = "%s://%s/api/catalog_file?CatalogID=%s&DataType=MetaData&VerFW=%d&Language=ru",
      [HTTP_REQ_FIRMWARE]     = "%s://%s/api/catalog_file?CatalogID=%s&DataType=Firmware&VerFW=%d&Language=ru",
  };
  if(ctx->type >= HTTP_REQ_MAX || !url_tmpl[ctx->type]) return ESP_ERR_NOT_SUPPORTED;
  char        url[512];
  esp_err_t   err           = ESP_FAIL;
  int         status_code   = 0;
  const char* protocols[]   = {"https", "http"};
  const int   num_protocols = sizeof(protocols) / sizeof(protocols[0]);

  for(int i = 0; i < num_protocols; i++) {
    int len;
    if(ctx->type == HTTP_REQ_HEALTHCHECK) len = snprintf(url, sizeof(url), url_tmpl[ctx->type], protocols[i], ctx->domain);
    else len = snprintf(url, sizeof(url), url_tmpl[ctx->type], protocols[i], ctx->domain, ctx->catalog_id ? ctx->catalog_id : "", mcfg.ModFW);

    if(len >= (int) sizeof(url)) {
      SC_LOG_E("HTTP Client", "URL Too Long");
      continue;
    }

    SC_LOG_D("HTTP Client URL", "%s", url);

    /* Инициализация файла для firmware (только при первом запросе) */
    if(i == 0 && ctx->type == HTTP_REQ_FIRMWARE) {
      ctx->file_handle = fopen(mcfg.PathFW, "wb");
      if(!ctx->file_handle) {
        SC_LOG_E("HTTP Client", "Firmware File Open");
        return ESP_FAIL;
      }
      ctx->bytes_received = 0;
    }

    esp_http_client_config_t http_cfg = {
        .url                   = url,
        .method                = HTTP_METHOD_GET,
        .cert_pem              = (i == 0) ? ISRG_ROOT_X1_PEM : NULL, /* Используем корневой сертификат */
        .crt_bundle_attach     = NULL,                               /* Отключаем bundle */
        .use_global_ca_store   = false,                              /* Отключаем глобальное хранилище */

        // .crt_bundle_attach     = (i == 0) ? esp_crt_bundle_attach : NULL,
        // .use_global_ca_store   = (i == 0),

        .common_name           = ctx->domain,
        .timeout_ms            = HTTP_TIMEOUT_MS, /* Таймаут передачи */
        .max_redirection_count = HTTP_MAX_REDIRECT,
        .transport_type        = (i == 0) ? HTTP_TRANSPORT_OVER_SSL : HTTP_TRANSPORT_OVER_TCP,
        .event_handler         = http_event_handler,
        .user_data             = ctx,
        .buffer_size           = HTTP_BUF_SIZE, /* Устанавливаем размер буфера */
        .buffer_size_tx        = HTTP_TX_BUF_SIZE,
        .is_async              = false,         /* Блокировка задачи на время выполнения обмена с сервером */
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if(!client) {
      if(i == num_protocols - 1 && ctx->file_handle) {
        fclose(ctx->file_handle);
        ctx->file_handle = NULL;
      }
      continue;
    }
    esp_http_client_set_header(client, "User-Agent", "ESP32-HTTP");
    err         = esp_http_client_perform(client);
    status_code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    if(err == ESP_OK) break;
    vTaskDelay(pdMS_TO_TICKS(HTTP_PROTOCOL_RETRY_DELAY_MS));
  }

  /* Заполнение результата */
  memset(result, 0, sizeof(http_result_t));
  result->status_code = status_code;
  if(err == ESP_OK && status_code == 200 && ctx->response_buffer) {
    switch(ctx->type) {
      case HTTP_REQ_HEALTHCHECK: err = parse_healthcheck_response(ctx->response_buffer, result); break;
      case HTTP_REQ_DEV_METADATA: err = parse_metadata_response(ctx->response_buffer, result); break;
      case HTTP_REQ_FIRMWARE: {
        SC_LOG_I("HTTP Client | Firmware", "Bytes Received: %d", ctx->bytes_received);
        break;
      }
      default: break;
    }
  }

  return err;
}

/* Задача для получения прошивки */
static void http_task_get_firmware(void* arg) {
  if(!is_network_available()) {
    vTaskDelete(NULL);
    return;
  }
  SC_LOG_I("HTTP Client", "Get Metadata");
  http_ctx_t* ctx = calloc(1, sizeof(http_ctx_t));
  if(!ctx) {
    vTaskDelete(NULL);
    return;
  };
  ctx->type            = HTTP_REQ_DEV_METADATA;
  ctx->domain          = mcfg.SrvDomain;
  ctx->catalog_id      = mcfg.CatModID;
  ctx->progress_cb     = NULL;
  http_result_t result = {0};
  esp_err_t     err    = perform_request(ctx, &result);
  if(err != ESP_OK || result.status_code != 200) {
    if(ctx) free(ctx);
    SC_LOG_W("HTTP Client", "Metadata Perform Request Failed | Task Delete");
    meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_ER, .a_code = A_DATA};
    WS_Send(&meta_data, NULL, LOG_WARNING, "System", "Upgrade Module Firmware");
    vTaskDelete(NULL);
    return;
  }
  ctx->total_file_size = result.total_file_size;
  ctx->expected_crc    = result.crc32;

  SC_LOG_I("HTTP Client", "Get Firmware");
  ctx->type        = HTTP_REQ_FIRMWARE;
  ctx->domain      = mcfg.SrvDomain;
  ctx->catalog_id  = mcfg.CatModID;
  ctx->progress_cb = progress_log_callback;
  err              = perform_request(ctx, &result);
  if(err != ESP_OK || result.status_code != 200) {
    if(ctx) free(ctx);
    SC_LOG_W("HTTP Client", "Firmware Perform Request Failed | Task Delete");
    meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_ER, .a_code = A_DATA};
    WS_Send(&meta_data, NULL, LOG_WARNING, "System", "Upgrade Module Firmware");
    vTaskDelete(NULL);
    return;
  }
  free(ctx->response_buffer);
  if(ctx->file_handle) {
    fclose(ctx->file_handle);
    ctx->file_handle = NULL;
  }
  ctx->response_buffer    = NULL;
  ctx->buffer_size        = 0;
  ctx->bytes_received     = 0;

  result.bytes_received   = ctx->bytes_received;
  result.total_size       = ctx->total_file_size;
  uint32_t calculated_crc = get_crc32file_espidf(mcfg.PathFW);
  if(calculated_crc != ctx->expected_crc) {
    SC_LOG_E("HTTP Client | Firmware", "CRC Mismatch: 0x%08X != 0x%08X", ctx->expected_crc, calculated_crc);
    Delete_File(mcfg.PathFW, false);
    memset(mcfg.CatModID, 0, sizeof(mcfg.CatModID));
    memset(mcfg.ModSN, 0, sizeof(mcfg.ModSN));
    mcfg.ModFW = 1;
  }
  JSON*       fs_info   = File_System_Info();
  meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
  if(fs_info) {
    JSON* object     = JSON_CreateObject();
    meta_data.h_code = H_OK;
    JSON_AddItemToObject(object, "CFG.FSInfo", fs_info);
    struct tm time_info;
    if(WiFi_Get_Local_Time(&time_info) != ESP_OK) { return; }
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
    Option options[1] = {
        {.name = "Download Progress", .timestamp = time_str, .type = TYPE_NUMBER, .int_value = 0, .info = ""},
    };
    JSON* result_array = create_json_data(object, "CFG.Progress", options, sizeof(options) / sizeof(options[0]));
    if(result_array) {
      vTaskDelay(pdMS_TO_TICKS(100));
      WS_Send(&meta_data, object, LOG_INFO, "System", "Got File System Info");
    }
    if(object) JSON_Delete(object);
  }

  Config_Save_NVS("CFG");

  if(ctx) free(ctx);
  vTaskDelete(NULL);
}

/* Задача для получения статуса сервера */
static void http_task_get_status(void* arg) {
  if(!is_network_available()) {
    vTaskDelete(NULL);
    return;
  }
  SC_LOG_I("http task", "Get Server Status");
  http_ctx_t* ctx = calloc(1, sizeof(http_ctx_t));
  if(!ctx) {
    vTaskDelete(NULL);
    return;
  };
  ctx->type            = HTTP_REQ_HEALTHCHECK;
  ctx->domain          = mcfg.SrvDomain;
  http_result_t result = {0};
  esp_err_t     err    = perform_request(ctx, &result);
  if(err != ESP_OK || result.status_code != 200) {
    if(ctx) free(ctx);
    vTaskDelete(NULL);
    return;
  }
  if(ctx) free(ctx);
  vTaskDelete(NULL);
}

/* Публичные API */
esp_err_t HTTP_Get_ServerStatus() {
  if(xTaskCreate(http_task_get_status, "HTTP_Check", HTTP_TASK_STACK, NULL, 5, NULL) != pdPASS) { return ESP_FAIL; }
  return ESP_OK;
}

/* Запуск задачи скачивания прошивки */
void HTTP_Download_Firmware() {
  if(xTaskCreate(http_task_get_firmware, "HTTP_FW", HTTP_FW_TASK_STACK, NULL, 5, NULL) != pdPASS) {
    return SC_LOG_E("HTTP_Download_Firmware", "Failed Create Task");
  }
}

void Init_HTTP_Client(void) { SC_LOG_I("Init HTTP Client", ""); }