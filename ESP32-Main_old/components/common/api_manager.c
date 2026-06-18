/* components/api_manager/api_manager.c */

// #include <esp_wifi.h>
#include <esp_attr.h>
#include <mbedtls/base64.h>
#include <stdio.h>
#include <string.h>

#include "../../main/main.h"
#include "../core/file_storage/file_storage.h"
#include "../core/http_client/http_client.h"
#include "../core/http_server/http_server.h"
#include "../core/led_status/led_status.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/ota_manager/ota_manager.h"
#include "../core/udp_manager/udp_manager.h"
#include "../core/wifi_manager/wifi_manager.h"
#include "../interfaces/interfaces.h"
#include "../modules/lora.h"
#include "../system_console/system_console.h"
#include "common.h"

#define CHUNK_SIZE 1024

/* ********************************************************** */
/* Дескриптор задачи */
TaskHandle_t xHandle_API;

// Глобальная структура для управления загрузкой файлов
typedef struct {
  FILE*              file;
  char               path[64];
  size_t             total_size;
  size_t             bytes_received;
  uint8_t            module_id;
  uint8_t            source_request;
  esp_timer_handle_t timer;
  _lock_t            lock;  // Защита от одновременного доступа
} file_upload_t;
static file_upload_t active_upload = {0};

void init_upload_timer(void);
void upload_timeout_cb(void* arg);
void start_upload_timer(uint32_t timeout_ms);
void reset_upload_timer(uint32_t timeout_ms);
void stop_upload_timer(void);
void delete_upload_timer(void);

// Инициализация
void upload_init(void) {
  _lock_init(&active_upload.lock);
  active_upload.file    = NULL;
  active_upload.path[0] = '\0';
}

// Получаем блокировку для безопасного доступа
static bool upload_lock(void) {
  if(_lock_try_acquire(&active_upload.lock) != 0) { return false; }
  return true;
}

static void upload_unlock(void) { _lock_release(&active_upload.lock); }

// Вспомогательная функция для отправки информации о ФС
static void send_filesystem_info(uint8_t module_id, uint8_t source_request) {
  cJSON* fs_info = cJSON_CreateObject();
  if(!fs_info) return;

  cJSON* files_array = filesystem_info();
  if(!files_array) {
    cJSON_Delete(fs_info);
    return;
  }

  cJSON_AddItemToObject(fs_info, "FSList", files_array);
  cJSON_AddNumberToObject(fs_info, "FSTotal", config.FSTotal);
  cJSON_AddNumberToObject(fs_info, "FSUsed", config.FSUsed);
  cJSON_AddNumberToObject(fs_info, "FSFree", config.FSFree);

  char* fs_info_str = cJSON_PrintUnformatted(fs_info);
  if(!fs_info_str) {
    DEBUG_PRINT(LOG_ERROR, "FSInfo", "Invalid JSON");
    cJSON_Delete(fs_info);
    return;
  }

  DEBUG_PRINT(LOG_DEBUG, "FSInfo", "%s", fs_info_str);
  WEBSOCKET_PRINT(module_id, source_request, "OK!", "Data", "System", "FS Info", fs_info);

  free(fs_info_str);
  cJSON_Delete(fs_info);
}

/* ********************************************************** */
/* Интеграция содержимого файлов в прошивку */
// extern const unsigned char api_start[] asm("_binary_api_start");
// extern const unsigned char api_end[] asm("_binary_api_end");

/* ********************************************************** */
/* Обработчики запросов GET */
void ParserGET(const char* module_sn, uint8_t source_request, const char* argument, const char* value) {
  uint8_t module_id = get_module_id_by_sn(module_sn);
  DEBUG_PRINT(LOG_DEBUG, "ParserGET", "ModuleSN: %s | Source: %d | Argument: %s | Value: %s", module_sn, source_request, argument, value);

  /* Проверяем подключение к серверу через WebSocket - CheckWebSocket */
#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_CLIENT)
  if(strcmp(argument, "CheckWebSocket") == 0) check_websocket_connect();
#endif

  /* Возвращаем массива найденных устройств в локальной сети - DeviceList */
#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_UDP_MANAGER)
  if(strcmp(argument, "DeviceList") == 0) {
    cJSON* device_array = cJSON_CreateArray();
    if(device_array == NULL) {
      DEBUG_PRINT(LOG_ERROR, "DeviceList", "Failed to create JSON array");
      return;
    }
    for(size_t i = 0; i < device_count; i++) {
      cJSON* json_device = cJSON_CreateObject();
      if(json_device == NULL) {
        DEBUG_PRINT(LOG_ERROR, "DeviceList", "Create JSON Object for Device");
        cJSON_Delete(device_array);
        return;
      }
      cJSON_AddStringToObject(json_device, "DevIP", devices[i].DevIP);
      cJSON_AddStringToObject(json_device, "DevSN", devices[i].DevSN);
      cJSON_AddStringToObject(json_device, "DevName", devices[i].DevName);
      cJSON_AddStringToObject(json_device, "DevTag", devices[i].DevTag);
      cJSON_AddItemToArray(device_array, json_device);
    }
    char* dev_list = cJSON_PrintUnformatted(device_array);
    if(!dev_list) {
      DEBUG_PRINT(LOG_ERROR, "DeviceList", "Failed to print JSON");
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "Data", "DeviceList", "Not Available", NULL);
      return;
    }
    DEBUG_PRINT(LOG_DEBUG, "DeviceList", dev_list);
    WEBSOCKET_PRINT(module_id, source_request, "OK!", "Data", "", "", device_array);
    free(dev_list);
    cJSON_Delete(device_array);
  }
#endif

  /* Возвращаем список найденных точек доступа - APList */
#if defined(CONFIG_USE_WIFI_MANAGER)
  if(strcmp(argument, "APList") == 0) {
    cJSON* ap_list = cJSON_CreateObject();
    if(ap_list == NULL) {
      DEBUG_PRINT(LOG_ERROR, "APList", "Failed to Create JSON Object");
      return;
    }
    perform_wifi_scan();
    cJSON_AddStringToObject(ap_list, "DevSN", config.DevSN);
    size_t option_count = 0;
    for(int i = 0; i < MAX_AP_NUM; i++) {
      if(strlen(aps[i].SSID) > 0) option_count++;
    }
    if(option_count == 0) {
      DEBUG_PRINT(LOG_DEBUG, "APList", "Not Available");
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "Data", "StaSSID", "Not Available", NULL);
      cJSON_Delete(ap_list);
      return;
    }
    Option* options = calloc(option_count + 1, sizeof(Option));
    if(!options) {
      DEBUG_PRINT(LOG_ERROR, "APList", "Memory Allocation Failed");
      cJSON_Delete(ap_list);
      return;
    }
    size_t index     = 0;
    options[index++] = (Option) {.name = config.StaSSID, .type = TYPE_STRING, .str_value = config.StaSSID, .class = ""};
    for(int i = 0; i < MAX_AP_NUM; i++) {
      if(strlen(aps[i].SSID) > 0) { options[index++] = (Option) {.name = aps[i].SSID, .type = TYPE_STRING, .str_value = aps[i].SSID, .class = ""}; }
    }
    cJSON* result = add_options_to_module_config(ap_list, "StaSSID-S", options, index);
    free(options);
    if(!result) {
      DEBUG_PRINT(LOG_ERROR, "APList", "Add StaSSID-S");
      cJSON_Delete(ap_list);
      return;
    }
    char* ap_list_str = cJSON_PrintUnformatted(ap_list);
    if(!ap_list_str) {
      DEBUG_PRINT(LOG_ERROR, "APList", "Invalid JSON");
      cJSON_Delete(ap_list);
      return;
    }
    DEBUG_PRINT(LOG_DEBUG, "APList", ap_list_str);
    WEBSOCKET_PRINT(module_id, source_request, "OK!", "Data", "System", "Got AP List", ap_list);
    free(ap_list_str);
    cJSON_Delete(ap_list);
  }
#endif

/* Возвращаем данные о файловой системе и ее содержимое - FSInfo */
#if defined(CONFIG_USE_FILE_SYSTEM)
  if(strcmp(argument, "FSInfo") == 0) {
    cJSON* fs_info = cJSON_CreateObject();
    if(!fs_info) return;
    cJSON* files_array = filesystem_info();
    if(!files_array) {
      cJSON_Delete(fs_info);
      return;
    }
    cJSON_AddItemToObject(fs_info, "FSList", files_array);
    cJSON_AddNumberToObject(fs_info, "FSTotal", config.FSTotal);
    cJSON_AddNumberToObject(fs_info, "FSUsed", config.FSUsed);
    cJSON_AddNumberToObject(fs_info, "FSFree", config.FSFree);
    char* fs_info_str = cJSON_PrintUnformatted(fs_info);
    if(!fs_info_str) {
      DEBUG_PRINT(LOG_ERROR, "FSInfo", "Invalid JSON");
      cJSON_Delete(fs_info);
      return;
    }
    DEBUG_PRINT(LOG_DEBUG, "FSInfo", fs_info_str);
    WEBSOCKET_PRINT(module_id, source_request, "OK!", "Data", "System", "FS Info", fs_info);
    free(fs_info_str);
    cJSON_Delete(fs_info);
  }
#endif

  /* Список модулей в изделии */
  if(strcmp(argument, "ModuleList") == 0) {
    cJSON* module_list = get_module_list_with_port(ALL_MODULES, true);
    if(module_list == NULL) return;
    char* module_list_str = cJSON_PrintUnformatted(module_list);
    if(module_list_str == NULL) {
      DEBUG_PRINT(LOG_ERROR, "FSInfo", "Invalid JSON");
      cJSON_Delete(module_list);
      return;
    }
    DEBUG_PRINT(LOG_DEBUG, "ModuleList", module_list_str);
    WEBSOCKET_PRINT(module_id, source_request, "OK!", "ModuleList", "", "", module_list);
    free(module_list_str);
    cJSON_Delete(module_list);
  }

  /* Краткая информация о модуле */
  if(strcmp(argument, "ModuleInfo") == 0) {
    cJSON* module_info = get_module_list_with_port(LOCAL_MODULE, true);
    if(module_info == NULL) return;
    char* module_info_str = cJSON_PrintUnformatted(module_info);
    if(module_info_str == NULL) {
      DEBUG_PRINT(LOG_ERROR, "FSInfo", "Invalid JSON");
      cJSON_Delete(module_info);
      return;
    }
    DEBUG_PRINT(LOG_DEBUG, "ModuleInfo", module_info_str);
    WEBSOCKET_PRINT(module_id, source_request, "OK!", "ModuleInfo", "", "", module_info);
    cJSON_Delete(module_info);
    char* base64_data = NULL;
#if defined(CONFIG_USE_MCP2518FD)
    size_t encoded_len = encode_base64(&base64_data, module_info_str);
    if(encoded_len > 0 && base64_data != NULL) {
      prepare_can_identifier("OK!", "ModuleInfo", module_id, 0);
      can_print("OK!", "ModuleInfo", (const uint8_t*) base64_data, encoded_len);
    }
#endif
#if defined(LORA_INTERFACE)
    lora_print("GET", "ModuleInfo", NULL, 0);
#endif
    if(base64_data) free(base64_data);
    if(module_info_str) free(module_info_str);
  }

  /* Возвращаем настройки модуля */
  if(strcmp(argument, "ModuleConfig") == 0) {
    cJSON* module_config = print_basic_config();
    if(!module_config) return;
    char* module_config_str = cJSON_PrintUnformatted(module_config);
    if(!module_config_str) {
      DEBUG_PRINT(LOG_ERROR, "ModuleConfig", "Invalid JSON");
      cJSON_Delete(module_config);
      return;
    }
    DEBUG_PRINT(LOG_INFO, "ModuleConfig", module_config_str);
    WEBSOCKET_PRINT(module_id, source_request, "OK!", "Data", "", "", module_config);
    free(module_config_str);
    cJSON_Delete(module_config);
  }
}

/* ********************************************************** */
/* Обработчики запросов SET */
void ParserSET(const char* module_sn, uint8_t source_request, const char* argument, const char* value) {
  uint8_t module_id    = get_module_id_by_sn(module_sn);
  // DEBUG_PRINT(LOG_DEBUG, "ParserSET", "ModuleSN: %s | Source: %d | Argument: %s | Value: %s", module_sn, source_request, argument, value);

  cJSON*   root        = cJSON_Parse(value);
  cJSON*   changed     = NULL;
  uint8_t* binary_data = NULL;
  if(root == NULL) {
    DEBUG_PRINT(LOG_ERROR, "ParserSET", "JSON Parse is NULL");
    return;
  }

  /* Перезагрузить устройство */
  if(strcmp(argument, "Restart") == 0) {
    cJSON_Delete(root);
    restart();
  }

  /* Сбросить настройки по умолчанию */
  if(strcmp(argument, "DefaultConfig") == 0) {
    flag_nvs_task = NVS_RESET_CONFIG_TASK;
    goto cleanup;
  }

  if(strcmp(argument, "UploadStart") == 0) {
    cJSON* file_name = cJSON_GetObjectItem(root, "FileName");
    cJSON* file_size = cJSON_GetObjectItem(root, "FileSize");

    // Одна строка с полной информацией
    DEBUG_PRINT(LOG_DEBUG, "UploadStart", "file_name: %p, is_string: %d, value: '%s', len: %d, raw: %s", file_name, file_name ? cJSON_IsString(file_name) : 0,
                file_name ? file_name->valuestring : "NULL", file_name ? strlen(file_name->valuestring) : 0, file_name ? cJSON_Print(file_name) : "NULL");

    if(!upload_lock()) {
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadStart", "System", "Upload busy", NULL);
      goto cleanup;
    }

    // Очищаем предыдущую загрузку, если есть
    if(active_upload.file) {
      fclose(active_upload.file);
      active_upload.file = NULL;
    }

    if(file_name && cJSON_IsString(file_name) && strlen(file_name->valuestring) > 0 && strlen(file_name->valuestring) < 15) {
      // Проверяем корректность имени файла
      const char* fname = file_name->valuestring;
      bool        valid = true;
      for(int i = 0; fname[i]; i++) {
        if(fname[i] == '\\' || fname[i] == '/' || fname[i] == ':' || fname[i] == '*' || fname[i] == '?' || fname[i] == '"' || fname[i] == '<' ||
           fname[i] == '>' || fname[i] == '|') {
          valid = false;
          break;
        }
      }

      if(!valid) {
        WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadStart", "System", "Invalid file name", NULL);
        upload_unlock();
        goto cleanup;
      }

      // Формируем путь
      int written = snprintf(active_upload.path, sizeof(active_upload.path), "/storage/%s", file_name->valuestring);
      if(written >= sizeof(active_upload.path)) {
        WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadStart", "System", "Path too long", NULL);
        upload_unlock();
        goto cleanup;
      }

      // Открываем файл для записи (бинарный режим)
      active_upload.file = fopen(active_upload.path, "wb");
      if(!active_upload.file) {
        DEBUG_PRINT(LOG_ERROR, "UploadStart", "Failed to open file: %s", active_upload.path);
        WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadStart", "System", "Failed to open file", NULL);
        upload_unlock();
        goto cleanup;
      }

      // Устанавливаем буферизацию для лучшей производительности
      setvbuf(active_upload.file, NULL, _IOFBF, 4096);  // 4KB буфер

      active_upload.total_size     = 0;
      active_upload.bytes_received = 0;
    } else {
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadStart", "System", "Invalid file name and length", NULL);
      upload_unlock();
      goto cleanup;
    }

    if(file_size && cJSON_IsNumber(file_size)) {
      if(config.FSFree < file_size->valueint) {
        fclose(active_upload.file);
        active_upload.file = NULL;
        DEBUG_PRINT(LOG_ERROR, "UploadStart", "No free space: need %d, have %d", file_size->valueint, config.FSFree);
        WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadStart", "System", "No free space", NULL);
        upload_unlock();
        goto cleanup;
      }

      active_upload.total_size     = file_size->valueint;
      active_upload.bytes_received = 0;
      active_upload.module_id      = module_id;
      active_upload.source_request = source_request;

      DEBUG_PRINT(LOG_DEBUG, "UploadStart", "File: %s, Size: %d", file_name->valuestring, file_size->valueint);
    }

    upload_unlock();

    /* Создаем объект для настроек */
    cJSON* upload_start = cJSON_CreateObject();
    if(!upload_start) { goto cleanup; }

    /* Добавляем данные из структуры в объект для настроек */
    cJSON_AddNumberToObject(upload_start, "ChunkSize", CHUNK_SIZE);
    cJSON_AddNumberToObject(upload_start, "MaxFileSize", config.FSFree);

    char* upload_start_str = cJSON_PrintUnformatted(upload_start);
    if(!upload_start_str) {
      DEBUG_PRINT(LOG_ERROR, "UploadStart", "Invalid JSON");
      cJSON_Delete(upload_start);
      goto cleanup;
    }

    WEBSOCKET_PRINT(module_id, source_request, "OK!", "UploadStart", "System", "Upload Started", upload_start);
    free(upload_start_str);
    cJSON_Delete(upload_start);

    init_upload_timer();       // Инициализируем таймер один раз
    start_upload_timer(5000);  // 5 секунд

    goto cleanup;
  }

  if(strcmp(argument, "UploadProcess") == 0) {
    stop_upload_timer();  // останавливаем вместо удаления

    if(!upload_lock()) {
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "Upload busy", NULL);
      goto cleanup;
    }

    // Проверяем, что файл открыт
    if(!active_upload.file) {
      DEBUG_PRINT(LOG_ERROR, "UploadProcess", "No active upload");
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "No active upload", NULL);
      upload_unlock();
      goto cleanup;
    }

    cJSON* chunk_index = cJSON_GetObjectItem(root, "ChunkIndex");
    cJSON* data        = cJSON_GetObjectItem(root, "Data");

    if(!(chunk_index && cJSON_IsNumber(chunk_index) && data && cJSON_IsString(data))) {
      DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Invalid JSON");
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "Invalid JSON", NULL);

      // Аварийное завершение
      fclose(active_upload.file);
      active_upload.file = NULL;
      remove(active_upload.path);
      upload_unlock();
      goto cleanup;
    }

    // Проверяем, не превышен ли общий размер
    const char* base64_data = data->valuestring;
    size_t      base64_len  = strlen(base64_data);
    size_t      decoded_len = 0;

    // Определяем размер декодированных данных
    int result              = mbedtls_base64_decode(NULL, 0, &decoded_len, (const unsigned char*) base64_data, base64_len);
    if(result != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) {
      DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Base64 size check failed: %d", result);
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "Base64 error", NULL);
      upload_unlock();
      goto cleanup;
    }

    // Проверяем, не превысим ли общий размер
    if((active_upload.bytes_received + decoded_len) > active_upload.total_size) {
      DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Size exceeded: %d + %d > %d", active_upload.bytes_received, decoded_len, active_upload.total_size);
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "File size exceeded", NULL);

      fclose(active_upload.file);
      active_upload.file = NULL;
      remove(active_upload.path);
      upload_unlock();
      goto cleanup;
    }

    // Декодируем Base64
    uint8_t* decoded_buffer = (uint8_t*) malloc(decoded_len);
    if(decoded_buffer == NULL) {
      DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Memory allocation failed: %d bytes", decoded_len);
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "Memory error", NULL);
      upload_unlock();
      goto cleanup;
    }

    size_t actual_decoded_len = 0;
    result                    = mbedtls_base64_decode(decoded_buffer, decoded_len, &actual_decoded_len, (const unsigned char*) base64_data, base64_len);

    if(result != 0) {
      DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Base64 decode error: %d", result);
      free(decoded_buffer);
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "Base64 decode failed", NULL);
      upload_unlock();
      goto cleanup;
    }

    // ЗАПИСЫВАЕМ В ФАЙЛ
    size_t bytes_written = fwrite(decoded_buffer, 1, actual_decoded_len, active_upload.file);

    // Проверяем, была ли ошибка записи
    if(ferror(active_upload.file)) {
      DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Write error: %d", ferror(active_upload.file));
      free(decoded_buffer);

      fclose(active_upload.file);
      active_upload.file = NULL;
      remove(active_upload.path);

      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadProcess", "System", "Write error", NULL);
      upload_unlock();
      goto cleanup;
    }

    // Сбрасываем буфер на диск (опционально, для надежности)
    fflush(active_upload.file);

    free(decoded_buffer);

    // Обновляем счетчик
    active_upload.bytes_received += bytes_written;

    DEBUG_PRINT(LOG_DEBUG, "UploadProcess", "Chunk %d: wrote %d/%d bytes, total: %d/%d", chunk_index->valueint, bytes_written, actual_decoded_len,
                active_upload.bytes_received, active_upload.total_size);

    // Отправляем прогресс
    float progress = 0.0f;
    if(active_upload.total_size > 0) {
      progress = ((float) active_upload.bytes_received / active_upload.total_size) * 100.0f;
      if(progress > 100.0f) progress = 100.0f;
    }

    cJSON* upload_process = cJSON_CreateObject();
    if(upload_process) {
      cJSON_AddNumberToObject(upload_process, "ChunkIndex", chunk_index->valueint);
      cJSON_AddNumberToObject(upload_process, "Progress", progress);
      cJSON_AddNumberToObject(upload_process, "Received", active_upload.bytes_received);
      cJSON_AddNumberToObject(upload_process, "Total", active_upload.total_size);

      char* upload_process_str = cJSON_PrintUnformatted(upload_process);
      if(upload_process_str) {
        WEBSOCKET_PRINT(module_id, source_request, "OK!", "UploadProcess", "System", "Upload Process", upload_process);
        free(upload_process_str);
      }
      cJSON_Delete(upload_process);
    }

    upload_unlock();

    if(active_upload.timer) {
      reset_upload_timer(5000);  // перезапускаем на 5 секунд
    }
    goto cleanup;
  }

  if(strcmp(argument, "UploadComplete") == 0) {
    // Останавливаем таймер из структуры загрузки
    if(active_upload.timer) {
      delete_upload_timer();  // или esp_timer_stop/delete в зависимости от реализации
    }

    // Получаем блокировку для безопасного доступа
    if(!upload_lock()) {
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadComplete", "System", "Upload busy", NULL);
      goto cleanup;
    }

    // Проверяем, что файл существует и открыт
    if(!active_upload.file) {
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadComplete", "System", "No active upload", NULL);
      upload_unlock();
      goto cleanup;
    }

    // Закрываем файл перед проверкой CRC
    fclose(active_upload.file);
    active_upload.file = NULL;

    // Проверяем CRC32 из JSON
    cJSON* crc_32      = cJSON_GetObjectItem(root, "CRC32");
    if(!(crc_32 && cJSON_IsNumber(crc_32))) {
      WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadComplete", "System", "Invalid CRC in JSON", NULL);
      remove(active_upload.path);  // удаляем файл при ошибке
      memset(active_upload.path, 0, sizeof(active_upload.path));
      upload_unlock();
      goto cleanup;
    }

    uint32_t crc_received = (uint32_t) crc_32->valuedouble;
    DEBUG_PRINT(LOG_DEBUG, "UploadComplete", "Received CRC: 0x%08X", crc_received);

    // Вычисляем CRC сохраненного файла
    uint32_t crc_calculated = get_crc_32(active_upload.path);
    DEBUG_PRINT(LOG_DEBUG, "UploadComplete", "Calculated CRC: 0x%08X", crc_calculated);

    // Проверяем совпадение
    if(crc_calculated != crc_received) {
      DEBUG_PRINT(LOG_ERROR, "UploadComplete", "CRC mismatch! File: 0x%08X, Expected: 0x%08X", crc_calculated, crc_received);

      // Удаляем поврежденный файл
      remove(active_upload.path);
      memset(active_upload.path, 0, sizeof(active_upload.path));

      // Отправляем ошибку
      cJSON* error_response = cJSON_CreateObject();
      if(error_response) {
        cJSON_AddStringToObject(error_response, "Error", "CRC mismatch");
        cJSON_AddNumberToObject(error_response, "Received", crc_received);
        cJSON_AddNumberToObject(error_response, "Calculated", crc_calculated);

        char* error_str = cJSON_PrintUnformatted(error_response);
        if(error_str) {
          WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadComplete", "System", "CRC mismatch", error_response);
          free(error_str);
        }
        cJSON_Delete(error_response);
      } else {
        WEBSOCKET_PRINT(module_id, source_request, "ER!", "UploadComplete", "System", "CRC mismatch", NULL);
      }

      upload_unlock();
      goto cleanup;
    }

    // УСПЕШНОЕ ЗАВЕРШЕНИЕ
    DEBUG_PRINT(LOG_DEBUG, "UploadComplete", "File %s uploaded successfully, size: %d bytes", active_upload.path, active_upload.bytes_received);

    // Отправляем подтверждение
    cJSON* success_response = cJSON_CreateObject();
    if(success_response) {
      cJSON_AddStringToObject(success_response, "FileName", strrchr(active_upload.path, '/') + 1);
      cJSON_AddNumberToObject(success_response, "FileSize", active_upload.bytes_received);
      cJSON_AddNumberToObject(success_response, "CRC32", crc_calculated);

      char* success_str = cJSON_PrintUnformatted(success_response);
      if(success_str) {
        WEBSOCKET_PRINT(module_id, source_request, "OK!", "UploadComplete", "System", "Upload completed", success_response);
        free(success_str);
      }
      cJSON_Delete(success_response);
    } else {
      WEBSOCKET_PRINT(module_id, source_request, "OK!", "UploadComplete", "System", "Upload completed", NULL);
    }

    // Очищаем путь в структуре (файл остается в файловой системе)
    memset(active_upload.path, 0, sizeof(active_upload.path));
    active_upload.bytes_received = 0;
    active_upload.total_size     = 0;

    upload_unlock();

    // Отправляем обновленную информацию о файловой системе
    send_filesystem_info(module_id, source_request);

    goto cleanup;
  }

  /* Сбросить настройки по умолчанию магнитометра */
  if(strcmp(argument, "DefaultConfig_RM3100") == 0) {
#if defined(CONFIG_USE_RM3100)
    flag_magnetometer_task = DEFAULT_CONFIG_TASK;
#endif
    goto cleanup;
  }

/* Запрашиваем метаданные с сервера */
#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_OTA_MANAGER) && defined(CONFIG_USE_HTTP_CLIENT)
  if(strcmp(argument, "UpgradeDevice") == 0) {
    cJSON* dev_id = cJSON_GetObjectItem(root, "NewDevID");
    cJSON* ver_fw = cJSON_GetObjectItem(root, "VerFW");
    if(dev_id && cJSON_IsString(dev_id) && strlen(dev_id->valuestring) > 0) set_value_to_store("NewDevID", dev_id->valuestring, NVS_TYPE_STR);
    if(ver_fw && cJSON_IsNumber(ver_fw)) set_value_to_store("NewDevFW", &(ver_fw->valueint), NVS_TYPE_U32);
    target_upgrade_firmware = UPDATE_MYSELF;
    flag_nvs_task           = NVS_SAVE_CONFIG_TASK;
    flag_http_client_task   = HTTP_CLIENT_GET_META_DATA_TASK;
    goto cleanup;
  }
#endif

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_OTA_MANAGER) && defined(CONFIG_USE_HTTP_CLIENT)
  if(strcmp(argument, "UpgradeModule") == 0) {
    cJSON* module_sn = cJSON_GetObjectItem(root, "ModuleSN");
    cJSON* module_fw = cJSON_GetObjectItem(root, "ModuleFW");
    if(module_sn && cJSON_IsString(module_sn) && strlen(module_sn->valuestring) > 0) set_value_to_store("ModuleSN", module_sn->valuestring, NVS_TYPE_STR);
    if(module_fw && cJSON_IsNumber(module_fw)) set_value_to_store("ModuleFW", &(module_fw->valueint), NVS_TYPE_U32);
    DEBUG_PRINT(LOG_DEBUG, "UpgradeModule", "ModuleSN:%s, ModuleFW:%d", config.ModuleSN, config.ModuleFW);
    target_upgrade_firmware = UPDATE_CAN;
    flag_nvs_task           = NVS_SAVE_CONFIG_TASK;
    flag_http_client_task   = HTTP_CLIENT_GET_META_DATA_MODULE_TASK;
    goto cleanup;
  }
#endif

/* Обновление прошивки файлом Firmware.bin из файловой системы */
#if defined(CONFIG_USE_FILE_SYSTEM) && defined(CONFIG_USE_OTA_MANAGER)
  if(strcmp(argument, "UpgradeByBinFile") == 0) {
    if(module_id == config.ModuleID) {
      flag_ota_task = UPGRADE_YOURSELF_FROM_FILE_SYSTEM_TASK;
      WEBSOCKET_PRINT(module_id, source_request, "OK!", "Data", "System", "UpgradeByBinFile", NULL);
      goto cleanup;
    } else {
#if defined(CONFIG_USE_MCP2518FD)
      FDCAN_SET_UpgradeStart();
#endif
    }
    goto cleanup;
  }
#endif

/* Удалить файл из файловой системы по пути из value */
#if defined(CONFIG_USE_FILE_SYSTEM)
  if(strcmp(argument, "DeleteFile") == 0) {
    cJSON* path_to_file = cJSON_GetObjectItem(root, "Path");
    if(path_to_file && cJSON_IsString(path_to_file)) delete_file(path_to_file->valuestring);
    goto cleanup;
  }
#endif

  /* Обновляем значения переменных в глобальной структуре настроек и возвращаем изменения в виде JSON */
  changed = cJSON_CreateObject();
  if(!changed) {
    DEBUG_PRINT(LOG_ERROR, "ChangesConfig", "Failed Create JSON Object");
    goto cleanup;
  }

  Set_Config(root, changed);

  char* changed_str = cJSON_PrintUnformatted(changed);
  if(!changed_str) {
    DEBUG_PRINT(LOG_ERROR, "ChangesConfig", "Invalid JSON");
    goto cleanup;
  }
  DEBUG_PRINT(LOG_DEBUG, "Changed Config", changed_str);
  free(changed_str);

  WEBSOCKET_PRINT(module_id, source_request, "OK!", "Data", "System", "Changed Config", changed);

/* Применить новые настройки для модуля LoRa */
#if defined(CONFIG_USE_LORA)
  if(strcmp(argument, "LoRaApply") == 0) {
    Restart_LoRa();
    goto cleanup;
  }
#endif

  /* Проверяем, сохранять в NVS или нет */
  if((strcmp(argument, "Save") == 0)) flag_nvs_task = NVS_SAVE_CONFIG_TASK;

cleanup:
  if(changed) cJSON_Delete(changed);
  if(root) cJSON_Delete(root);
  if(binary_data) {
    free(binary_data);
    binary_data = NULL;
  }
}


/* ********************************************************** */
/* Обработчики запросов OK! */
void ParserOK(const char* module_sn, uint8_t source_request, const char* argument, const char* value) {
  uint8_t module_id = get_module_id_by_sn(module_sn);
  DEBUG_PRINT(LOG_DEBUG, "ParserOK", "ModuleSN: %s | Source: %d | Argument: %s | Value: %s", module_sn, source_request, argument, value);

  cJSON*   root        = cJSON_Parse(value);
  uint8_t* binary_data = NULL;
  if(root == NULL) {
    DEBUG_PRINT(LOG_ERROR, "ParserOK!", "JSON Parse");
    return;
  }

  /* Устройство присоединилось к группе на сервере */
  if((strcmp(argument, "JoinDevice") == 0)) {
    char* dev_sn = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "DevSN"));
    if(dev_sn != NULL && strcmp(dev_sn, config.DevSN) == 0) {
      DEBUG_PRINT(LOG_DEBUG, "JoinDevice", "Device Connected to Cloud");
      WEBSOCKET_PRINT(module_id, source_request, "OK!", "JoinDevice", "System", "Device Connected to Cloud", NULL);
    } else {
      DEBUG_PRINT(LOG_WARNING, "JoinGroup", "Not Enough Data");
    }
  }

  /* Группа на сервере удалена */
#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_CLIENT)
  if(strcmp(argument, "DeleteDeviceGroup") == 0) {
    char* dev_sn = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "DevSN"));
    if(dev_sn != NULL && strcmp(dev_sn, config.DevSN) == 0) {
      websocket_disconnect();
      DEBUG_PRINT(LOG_WARNING, "Delete WebSocket Group", "");
    }
  }
#endif

  /* Получили настройки модуля на шине */
  if(strcmp(argument, "ModuleConfig") == 0) {
    /* DevSN, DevName и DevFW обязательные поля */
    /* Обрабатываем, формируем пакет и отправляем */
  }

  cJSON_Delete(root);
  if(binary_data) {
    free(binary_data);
    binary_data = NULL;
  }
}


/* ********************************************************** */
/* Обработчики запросов ER! */
void ParserER(const char* module_sn, uint8_t source_request, const char* argument, const char* value) {
  DEBUG_PRINT(LOG_DEBUG, "ParserER", "ModuleSN: %s | Source: %d | Argument: %s | Value: %s", module_sn, source_request, argument, value);

  cJSON*   root        = cJSON_Parse(value);
  uint8_t* binary_data = NULL;

  if(root == NULL) {
    DEBUG_PRINT(LOG_ERROR, "ParserER!", "JSON Parse");
    return;
  }

  if(true) {
    goto cleanup;
  } else if(true) {
    goto cleanup;
  } else {
    DEBUG_PRINT(LOG_WARNING, "Parser ER!", "Unknown Argument: %s", argument);
  }

cleanup:
  cJSON_Delete(root);
  if(binary_data) {
    free(binary_data);
    binary_data = NULL;
  }
}


/* ********************************************************** */
/* Функция для добавления массива опций в родительский объект */
cJSON* add_options_to_module_config(cJSON* parent, const char* key, Option options[], size_t count) {
  cJSON* options_array = cJSON_CreateArray();
  if(!options_array) {
    DEBUG_PRINT(LOG_ERROR, "ModuleConfig", "Failed to Create Array for %s", key);
    return NULL;
  }
  for(size_t j = 0; j < count; j++) {
    cJSON* option_object = cJSON_CreateObject();
    if(!option_object) {
      DEBUG_PRINT(LOG_ERROR, "ModuleConfig", "Failed to Create Object in %s", key);
      cJSON_Delete(options_array);
      return NULL;
    }
    char id[20];
    snprintf(id, sizeof(id), "%s-%zu", key, j + 1);
    cJSON_AddStringToObject(option_object, "id", id);
    cJSON_AddStringToObject(option_object, "name", options[j].name);
    if(options[j].type == TYPE_STRING) {
      cJSON_AddStringToObject(option_object, "value", options[j].str_value);
    } else if(options[j].type == TYPE_NUMBER) {
      cJSON_AddNumberToObject(option_object, "value", options[j].int_value);
    }
    if(options[j].class) cJSON_AddStringToObject(option_object, "class", options[j].class);
    cJSON_AddItemToArray(options_array, option_object);
  }
  if(!cJSON_AddItemToObject(parent, key, options_array)) {
    DEBUG_PRINT(LOG_ERROR, "ModuleConfig", "Failed Add %s to Root Object", key);
    cJSON_Delete(options_array);
    return NULL;
  }
  return options_array;
}


/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
/* Пример запроса через UART [SOH]GET[US]Config[STX][][ETX]F7[EOT] */
/* Пример запроса через WS {"HEADER":"GET", "ARGUMENT":"Config", "VALUE":[], "CRC":"85"} */
/* WiFi OFF - {"HEADER":"SET", "ARGUMENT":"WiFiMode", "VALUE":["0"], "CRC":"CF"} */
/* WiFi STA - {"HEADER":"SET", "ARGUMENT":"WiFiMode", "VALUE":["1"], "CRC":"64"} */
/* WiFi AP - {"HEADER":"SET", "ARGUMENT":"WiFiMode", "VALUE":["2"], "CRC":"80"} */
/* WiFi APSTA - {"HEADER":"SET", "ARGUMENT":"WiFiMode", "VALUE":["3"], "CRC":"2B"} */

/* Обращение к элементам массива */
/* const char *value - массив */
/* const char *webUser = cJSON_GetArrayItem(valueArray, 0)->valuestring; */

// /* Состояние добавления опций */
// cJSON *result = NULL;
// /* Опции DebLevel-S */
// {
//   Option options[] = {
//       {"Off", TYPE_STRING, "Off", 0, "bg-gray"},
//       {"Error", TYPE_STRING, "Error", 0, "bg-red"},
//       {"Warning", TYPE_STRING, "Warning", 0, "bg-yellow"},
//       {"All", TYPE_STRING, "All", 0, "bg-green"},
//   };
//   result = add_options_to_module_config(basic_config, "DebLevel-S", options, sizeof(options) / sizeof(options[0]));
//   if(!result) {
//     DEBUG_PRINT(LOG_ERROR, "ModuleConfig", "Add DebLevel-S");
//   }
// }
// /* Проверяем результат добавления опций в главный JSON */
// if(!result) {
//   cJSON_Delete(basic_config);
//   return;
// }


/* ********************************************************** */
/* Режимы работы API (обновление прошивки) */
typedef enum {
  API_IDLE_TASK        = 1, /* Пустой цикл */
  UPLOAD_FILE_START    = 2, /*  */
  UPLOAD_FILE_PROCESS  = 3, /*  */
  UPLOAD_FILE_COMPLETE = 4, /*  */
  UPLOAD_FILE_TIMEOUT  = 5
} api_mode_task_t;

/* ********************************************************** */
/*  */
static api_mode_task_t flag_api_task = API_IDLE_TASK;
static void            Task_API_Manager(void* arg) {
  while(1) {
    switch(flag_api_task) {
      case UPLOAD_FILE_START: break;
      case UPLOAD_FILE_PROCESS: break;
      case UPLOAD_FILE_COMPLETE:
      case UPLOAD_FILE_TIMEOUT:
        if(!upload_lock()) {
          flag_api_task = API_IDLE_TASK;  // ← СБРОСИТЬ ФЛАГ!
          delete_upload_timer();
          break;
        }

        DEBUG_PRINT(LOG_WARNING, "Upload", "Timeout - cleaning up");

        if(active_upload.file) {
          fclose(active_upload.file);
          active_upload.file = NULL;
        }


        // ПРОВЕРЯЕМ СОСТОЯНИЕ ФАЙЛОВОЙ СИСТЕМЫ ПЕРЕД УДАЛЕНИЕМ
        if(active_upload.path[0] != '\0') {
          DEBUG_PRINT(LOG_DEBUG, "Upload", "Path: '%s', len: %d", active_upload.path, strlen(active_upload.path));

          // Вариант A: Пробуем прочитать файл перед удалением
          FILE* test_file = fopen(active_upload.path, "rb");
          if(test_file) {
            DEBUG_PRINT(LOG_DEBUG, "Upload", "File can be opened for reading");

            // Пробуем прочитать первые несколько байт
            uint8_t buffer[16];
            size_t  read_bytes = fread(buffer, 1, sizeof(buffer), test_file);
            DEBUG_PRINT(LOG_DEBUG, "Upload", "Read %d bytes from file", read_bytes);

            fclose(test_file);

            // Теперь пробуем удалить
            DEBUG_PRINT(LOG_DEBUG, "Upload", "Attempting remove()...");
            int result = remove(active_upload.path);

            if(result == 0) {
              DEBUG_PRINT(LOG_DEBUG, "Upload", "File successfully removed");
            } else {
              DEBUG_PRINT(LOG_ERROR, "Upload", "remove() failed");
              // Не падаем, просто логируем
            }
          } else {
            DEBUG_PRINT(LOG_WARNING, "Upload", "Cannot open file, may not exist");
            // Файл не существует или ФС повреждена
          }

          // Очищаем путь в любом случае
          active_upload.path[0] = '\0';
        }

        active_upload.bytes_received = 0;
        active_upload.total_size     = 0;

        // Уведомляем клиента о таймауте
        if(active_upload.module_id && active_upload.source_request) {
          WEBSOCKET_PRINT(active_upload.module_id, active_upload.source_request, "ER!", "Upload", "System", "Upload timeout", NULL);
        }

        upload_unlock();

        flag_api_task = API_IDLE_TASK;
        delete_upload_timer();

        break;

      default: flag_api_task = API_IDLE_TASK; break;
    }
    /* Простой задачи */
    vTaskDelay(pdMS_TO_TICKS(250));
  }

  DEBUG_PRINT(LOG_ERROR, "API", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Инициализация api менеджера */
void Init_API_Manager(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) fatal_error("Init API", "Invalid Input Data");

  // Инициализируем структуру upload
  upload_init();

  /* Запускаем задачу менеджера обновлений */
  if(xTaskCreate(Task_API_Manager, "Task API Manager", task_size, NULL, priority, &xHandle_API) != pdPASS) { fatal_error("Init API", "Task Not Started"); }

  DEBUG_PRINT(LOG_INFO, "Init API", "");
}

void IRAM_ATTR upload_timeout_cb(void* arg) {
  (void) arg;
  // Барьер памяти перед записью
  __sync_synchronize();
  flag_api_task = UPLOAD_FILE_TIMEOUT;
  // Барьер памяти после записи
  __sync_synchronize();
}

// Создаем таймер один раз при инициализации
void init_upload_timer(void) {
  if(!active_upload.timer) {
    const esp_timer_create_args_t args = {.callback = &upload_timeout_cb, .name = "upload_timeout"};
    esp_timer_create(&args, &active_upload.timer);
  }
}

void start_upload_timer(uint32_t timeout_ms) {
  if(active_upload.timer) {
    esp_timer_stop(active_upload.timer);
    esp_timer_start_once(active_upload.timer, timeout_ms * 1000ULL);  // мс → мкс
  }
}

void reset_upload_timer(uint32_t timeout_ms) {
  if(active_upload.timer) {
    // esp_timer_stop(upload.timer);
    esp_timer_start_once(active_upload.timer, timeout_ms * 1000);  // мс → мкс
  }
}

void stop_upload_timer(void) {
  if(active_upload.timer) { esp_timer_stop(active_upload.timer); }
}

void delete_upload_timer(void) {
  if(active_upload.timer) {
    esp_timer_stop(active_upload.timer);
    esp_timer_delete(active_upload.timer);
    active_upload.timer = NULL;
  }
}