// components/nvs_storage/nvs_storage.c
#include "nvs_storage.h"

#include <cJSON.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include "../../common/common.h"
#include "../../main/main.h"
#include "../../modules/imu.h"
#include "../../modules/magnetometer.h"
#include "../http_server/http_server.h"
#include "../led_status/led_status.h"
#include "../system_console/system_console.h"
#include "../wifi_manager/wifi_manager.h"

/* ********************************************************** */
/* Дескриптор задачи */
TaskHandle_t xHandle_NVS;

/* ********************************************************** */
/* Флаг режима работы NVS */
nvs_task_t flag_nvs_task  = NVS_IDLE_TASK;

/* Порт привязки модуля (привязка к интерфейсу и подобному) */
module_port_t module_port = LOCAL_MODULE;

/* ********************************************************** */
/* Обновление значений структуры базовых настроек из NVS */
static esp_err_t Read_Config(void) {
  esp_err_t    err = ESP_OK;
  nvs_handle_t nvs_handle;
  if(nvs_open_from_partition("config", "config", NVS_READONLY, &nvs_handle) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Read Config", "nvs_open");
    return ESP_FAIL;
  }

  /* Предварительное чтение FileCount */
  uint8_t temp_file_count = 0;
  err                     = nvs_get_u8(nvs_handle, "FileCount", &temp_file_count);
  config.FileCount        = 0;
  if(err == ESP_OK) config.FileCount = (temp_file_count <= MAX_FILES) ? temp_file_count : 0;

  /* Чтение FSList отдельно */
  size_t required_file_size = sizeof(file_info_t) * config.FileCount;
  if(required_file_size > 0) {
    err = nvs_get_blob(nvs_handle, "FSList", config.FSList, &required_file_size);
    if(err != ESP_OK || required_file_size != sizeof(file_info_t) * config.FileCount) {
      DEBUG_PRINT("WR!", "Read Config", "FSList size mismatch or read error");
      memset(config.FSList, 0, sizeof(config.FSList));
      config.FileCount = 0;
      err              = ESP_OK;
    }
  } else {
    memset(config.FSList, 0, sizeof(config.FSList));
    config.FileCount = 0;
  }

  /* Предварительное чтение ModuleCount */
  uint8_t temp_module_count = 0;
  err                       = nvs_get_u8(nvs_handle, "ModuleCount", &temp_module_count);
  config.ModuleCount        = 0;
  if(err == ESP_OK) config.ModuleCount = (temp_module_count <= MAX_MODULES) ? temp_module_count : 0;

  /* Чтение ModuleList отдельно */
  size_t required_module_size = sizeof(module_info_t) * config.ModuleCount;
  if(required_module_size > 0) {
    err = nvs_get_blob(nvs_handle, "ModuleList", config.ModuleList, &required_module_size);
    if(err != ESP_OK || required_module_size != sizeof(module_info_t) * config.ModuleCount) {
      DEBUG_PRINT("WR!", "Read Config", "ModuleList size mismatch or read error");
      memset(config.ModuleList, 0, sizeof(config.ModuleList));
      config.ModuleCount = 0;
      err                = ESP_OK;
    }
  } else {
    memset(config.ModuleList, 0, sizeof(config.ModuleList));
    config.ModuleCount = 0;
  }

  // for(size_t i = 0; nvs_entries[i].key != NULL; i++) {
  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      const char* key      = entries[i].key;
      void*       value    = entries[i].value;
      nvs_type_t  type     = entries[i].type;
      size_t      max_size = entries[i].size;

      if(strcmp(key, "FileCount") == 0 || strcmp(key, "FSList") == 0) continue;
      if(strcmp(key, "ModuleCount") == 0 || strcmp(key, "ModuleList") == 0) continue;

      switch(type) {
        case NVS_TYPE_I8: err = nvs_get_i8(nvs_handle, key, (int8_t*) value); break;

        case NVS_TYPE_U8: err = nvs_get_u8(nvs_handle, key, (uint8_t*) value); break;

        case NVS_TYPE_U16: err = nvs_get_u16(nvs_handle, key, (uint16_t*) value); break;

        case NVS_TYPE_U32: err = nvs_get_u32(nvs_handle, key, (uint32_t*) value); break;

        case NVS_TYPE_STR: {
          size_t required_size;
          err = nvs_get_str(nvs_handle, key, NULL, &required_size);
          if(err != ESP_OK) { break; }
          if(required_size > max_size) {
            DEBUG_PRINT(LOG_ERROR, "Read Config", "Key: %s | Required Size %d > MaxSize %d", key, required_size, max_size);
            err = ESP_ERR_NVS_NOT_FOUND;
          } else {
            err = nvs_get_str(nvs_handle, key, (char*) value, &max_size);
          }
          break;
        }

        case NVS_TYPE_BLOB: {
          size_t required_size = 0;
          err                  = nvs_get_blob(nvs_handle, key, NULL, &required_size);
          if(err == ESP_OK && required_size <= max_size) {
            err = nvs_get_blob(nvs_handle, key, value, &required_size);
          } else {
            memset(value, 0, max_size);
            err = ESP_OK;
          }
          break;
        }

        default:
          DEBUG_PRINT(LOG_ERROR, "Read Config", "Unsupported Type for Key: %s", key);
          err = ESP_FAIL;
          break;
      }

      if(err != ESP_OK) {
        DEBUG_PRINT(LOG_ERROR, "Read Config", "Reading Key: %s", key);
        break;
      }
    }
  }

  nvs_close(nvs_handle);
  return err;
}

/* ********************************************************** */
/* Функция для обновления данных в NVS */
static esp_err_t update_nvs_item(nvs_handle_t handle, const char* key, void* value, nvs_type_t type, size_t max_size) {
  /* Создаем переменную для ошибок */
  esp_err_t err;
  switch(type) {
    case NVS_TYPE_I8: {
      int8_t current_value;
      err = nvs_get_i8(handle, key, &current_value);
      if(err == ESP_OK && current_value == *(int8_t*) value) { return ESP_OK; }
      err = nvs_set_i8(handle, key, *(int8_t*) value);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS U8", "%s: %d", key, *(int8_t*) value);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS U8", "%s: %d", key, *(int8_t*) value);
      break;
    }
    case NVS_TYPE_U8: {
      uint8_t current_value;
      err = nvs_get_u8(handle, key, &current_value);
      if(err == ESP_OK && current_value == *(uint8_t*) value) { return ESP_OK; }
      err = nvs_set_u8(handle, key, *(uint8_t*) value);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS U8", "%s: %d", key, *(uint8_t*) value);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS U8", "%s: %d", key, *(uint8_t*) value);
      break;
    }
    case NVS_TYPE_I16: {
      int16_t current_value;
      err = nvs_get_i16(handle, key, &current_value);
      if(err == ESP_OK && current_value == *(int16_t*) value) { return ESP_OK; }
      err = nvs_set_i16(handle, key, *(int16_t*) value);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS I16", "%s: %d", key, *(int16_t*) value);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS I16", "%s: %d", key, *(int16_t*) value);
      break;
    }
    case NVS_TYPE_U16: {
      uint16_t current_value;
      err = nvs_get_u16(handle, key, &current_value);
      if(err == ESP_OK && current_value == *(uint16_t*) value) { return ESP_OK; }
      err = nvs_set_u16(handle, key, *(uint16_t*) value);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS U16", "%s: %d", key, *(uint16_t*) value);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS U16", "%s: %d", key, *(uint16_t*) value);
      break;
    }
    case NVS_TYPE_I32: {
      int32_t current_value;
      err = nvs_get_i32(handle, key, &current_value);
      if(err == ESP_OK && current_value == *(int32_t*) value) { return ESP_OK; }
      err = nvs_set_i32(handle, key, *(int32_t*) value);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS I32", "%s: %d", key, *(int32_t*) value);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS I32", "%s: %d", key, *(int32_t*) value);
      break;
    }
    case NVS_TYPE_U32: {
      uint32_t current_value;
      err = nvs_get_u32(handle, key, &current_value);
      if(err == ESP_OK && current_value == *(uint32_t*) value) { return ESP_OK; }
      err = nvs_set_u32(handle, key, *(uint32_t*) value);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS U32", "%s: %d", key, *(uint32_t*) value);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS U32", "%s: %d", key, *(uint32_t*) value);
      break;
    }
    case NVS_TYPE_STR: {
      char   current_value[65];
      size_t current_size = sizeof(current_value);
      err                 = nvs_get_str(handle, key, current_value, &current_size);
      if(err == ESP_OK && strcmp(current_value, (char*) value) == 0) { return ESP_OK; }
      err = nvs_set_str(handle, key, (char*) value);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS STR", "%s: %s", key, (char*) value);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS STR", "%s: %s", key, (char*) value);
      break;
    }
    case NVS_TYPE_BLOB: {
      /* Указатель на данные блоба */
      void* blob_data = value;

      /* Пропускаем пустые массивы */
      if(max_size == 0) {
        DEBUG_PRINT(LOG_WARNING, "Updated NVS BLOB", "Skip Empty BLOB: %s", key);
        return ESP_OK;
      }

      /* Индивидуальные лимиты */
      if(strcmp(key, "FSList") == 0 && max_size > sizeof(file_info_t) * MAX_FILES) return ESP_ERR_NVS_VALUE_TOO_LONG;
      if(strcmp(key, "ModuleList") == 0 && max_size > sizeof(module_info_t) * MAX_MODULES) return ESP_ERR_NVS_VALUE_TOO_LONG;

      size_t current_size = 0;
      err                 = nvs_get_blob(handle, key, NULL, &current_size);
      if(err == ESP_OK && current_size == max_size) {
        void* current_blob = malloc(current_size);
        if(!current_blob) return ESP_ERR_NO_MEM;
        if(nvs_get_blob(handle, key, current_blob, &current_size) == ESP_OK) {
          if(memcmp(current_blob, blob_data, current_size) == 0) {
            free(current_blob);
            return ESP_OK;
          }
        }
        free(current_blob);
      }

      err = nvs_set_blob(handle, key, blob_data, max_size);
      if(err == ESP_OK) DEBUG_PRINT(LOG_DEBUG, "Updated NVS BLOB", "%s", key);
      else DEBUG_PRINT(LOG_ERROR, "Updated NVS BLOB", "%s", key);
      break;
    }
    default: DEBUG_PRINT(LOG_ERROR, "Updated NVS", "Unknown Type"); return ESP_ERR_INVALID_ARG;
  }

  if(err != ESP_OK) { DEBUG_PRINT(LOG_ERROR, "Updated NVS", "Error Writing New Value to NVS | %s", esp_err_to_name(err)); }
  return err;
}

/* Сохранение настроек из глобальной структуры переменных в NVS */
static esp_err_t Save_Config(void) {
  nvs_handle_t nvs_handle;
  if(nvs_open_from_partition("config", "config", NVS_READWRITE, &nvs_handle) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Update Data to NVS", "nvs_open");
    return ESP_FAIL;
  }

  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      if(strcmp(entries[i].key, "FSList") == 0) {
        entries[i].size = config.FileCount * sizeof(file_info_t);
        break;
      }
    }
  }

  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      if(strcmp(entries[i].key, "ModuleList") == 0) {
        entries[i].size = config.ModuleCount * sizeof(module_info_t);
        break;
      }
    }
  }

  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      if(entries[i].type == NVS_TYPE_BLOB && entries[i].size == 0) continue;
      if(update_nvs_item(nvs_handle, entries[i].key, entries[i].value, entries[i].type, entries[i].size) != ESP_OK) {
        nvs_close(nvs_handle);
        DEBUG_PRINT(LOG_ERROR, "SET", "Failed updating data to NVS");
        return ESP_FAIL;
      }
    }
  }

  if(nvs_commit(nvs_handle) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Update Data to NVS", "nvs_commit");
    nvs_close(nvs_handle);
    return ESP_FAIL;
  }

  nvs_close(nvs_handle);
  return ESP_OK;
}

/* Обновление значения в структуре (далее можно вызвать сохранение всех обновлений например) */
esp_err_t set_value_to_store(const char* key, const void* value, nvs_type_t type) {
  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      if(strcmp(entries[i].key, key) == 0 && entries[i].type == type) {
        switch(type) {
          case NVS_TYPE_I8: *(int8_t*) entries[i].value = *(int8_t*) value; break;
          case NVS_TYPE_U8: *(uint8_t*) entries[i].value = *(uint8_t*) value; break;
          case NVS_TYPE_U16: *(uint16_t*) entries[i].value = *(uint16_t*) value; break;
          case NVS_TYPE_U32: *(uint32_t*) entries[i].value = *(uint32_t*) value; break;
          case NVS_TYPE_STR: snprintf((char*) entries[i].value, entries[i].size, "%s", (const char*) value); break;
          case NVS_TYPE_BLOB:
            if(value != NULL) {
              size_t blob_size = entries[i].size;
              if(blob_size > 0) {
                memcpy(entries[i].value, value, blob_size);
              } else {
                DEBUG_PRINT(LOG_ERROR, "set_value_to_store", "Blob Size is 0 (Key: %s)", key);
                return ESP_ERR_INVALID_ARG;
              }
            } else {
              DEBUG_PRINT(LOG_ERROR, "set_value_to_store", "Blob Value is NULL (Key: %s)", key);
              return ESP_ERR_INVALID_ARG;
            }
            break;
          default: DEBUG_PRINT(LOG_ERROR, "set_value_to_store", "Unknown Value Type (Key: %s)", key); return ESP_ERR_INVALID_ARG;
        }
        return ESP_OK;
      }
    }
  }
  DEBUG_PRINT(LOG_ERROR, "set_value_to_store", "Key %s Not Found", key);
  return ESP_ERR_NOT_FOUND;
}

/* Обновляем значения переменных в глобальной структуре настроек, сохраняем в NVS и возвращаем изменения в виде JSON */
void Set_Config(cJSON* root, cJSON* changes) {
  /* Перебор всех элементов в объекте root */
  cJSON* current_item;
  cJSON_ArrayForEach(current_item, root) {
    const char* key = current_item->string;
    /* Исключение неизменяемых ключей */
    if(strcmp(key, "DevRun") == 0 || strcmp(key, "DevID") == 0 || strcmp(key, "DevSN") == 0 || strcmp(key, "DevFW") == 0 || strcmp(key, "VerFW") == 0 ||
       strcmp(key, "CrcFW") == 0) {
      continue;
    }

    /* Сравнение ключа с nvs_entries */
    for(size_t g = 0; config_group[g].name != NULL; g++) {
      nvs_entry_t* entries = config_group[g].section_config;
      for(size_t i = 0; entries[i].key != NULL; i++) {
        if(strcmp(key, entries[i].key) == 0) {
          switch(entries[i].type) {
            case NVS_TYPE_I8:
              if(cJSON_IsNumber(current_item)) {
                int8_t new_value = (int8_t) current_item->valueint;
                set_value_to_store(entries[i].key, &new_value, NVS_TYPE_I8);
                cJSON_AddNumberToObject(changes, entries[i].key, *(int8_t*) entries[i].value);
              }
              break;
            case NVS_TYPE_U8:
              if(cJSON_IsNumber(current_item)) {
                uint8_t new_value = (uint8_t) current_item->valueint;
                set_value_to_store(entries[i].key, &new_value, NVS_TYPE_U8);
                cJSON_AddNumberToObject(changes, entries[i].key, *(uint8_t*) entries[i].value);

                /* Если сменился порт отладки - инициализируем */
                if(strcmp(key, "DebPort") == 0) Init_Debug_Port(5, 6 * 1024, new_value);
              }
              break;
            case NVS_TYPE_U16:
              if(cJSON_IsNumber(current_item)) {
                uint16_t new_value = (uint16_t) current_item->valueint;
                set_value_to_store(entries[i].key, &new_value, NVS_TYPE_U16);
                cJSON_AddNumberToObject(changes, entries[i].key, *(uint16_t*) entries[i].value);
              }
              break;
            case NVS_TYPE_U32:
              if(cJSON_IsNumber(current_item)) {
                uint32_t new_value = (uint32_t) current_item->valueint;
                set_value_to_store(entries[i].key, &new_value, NVS_TYPE_U32);
                cJSON_AddNumberToObject(changes, entries[i].key, *(uint32_t*) entries[i].value);
              }
              break;
            case NVS_TYPE_STR:
              if(cJSON_IsString(current_item)) {
                const char* new_value = current_item->valuestring;
                set_value_to_store(entries[i].key, new_value, NVS_TYPE_STR);
                cJSON_AddStringToObject(changes, entries[i].key, entries[i].value);

                /* Если сменилось имя устройства - обновляем массив модулей */
                if(strcmp(key, "DevName") == 0) add_module_to_list(LOCAL_MODULE, config.ModuleID, config.DevSN, new_value, CONFIG_USE_DEV_FW);
              }
              break;
            case NVS_TYPE_BLOB:
              if(cJSON_IsArray(current_item)) {
                size_t   blob_size = cJSON_GetArraySize(current_item);
                uint8_t* blob_data = malloc(blob_size);
                if(blob_data) {
                  for(size_t j = 0; j < blob_size; j++) { ((uint8_t*) blob_data)[j] = (uint8_t) cJSON_GetArrayItem(current_item, j)->valueint; }
                  set_value_to_store(entries[i].key, blob_data, NVS_TYPE_BLOB);
                  cJSON* blob_json_array = cJSON_CreateArray();
                  for(size_t j = 0; j < blob_size; j++) { cJSON_AddItemToArray(blob_json_array, cJSON_CreateNumber(blob_data[j])); }
                  cJSON_AddItemToObject(changes, entries[i].key, blob_json_array);
                  free(blob_data);
                } else {
                  DEBUG_PRINT(LOG_ERROR, "Error ParserSET", "Memory Allocation for Blob Failed");
                }
              }
              break;
            default: DEBUG_PRINT(LOG_ERROR, "Error ParserSET", "Unsupported Type"); break;
          }

          if(entries[i].on_update) { entries[i].on_update(); }
        }
      }
    }
  }
}

/* ********************************************************** */
/* Сброс настроек */
static void Reset_Config(void) {
  /* Стираем только Config раздел */
  if(nvs_flash_erase_partition("config") != ESP_OK) fatal_error("Reset Config NVS", "nvs_flash_erase_partition(\"config\")");
  if(nvs_flash_init_partition("config") != ESP_OK) fatal_error("Reset Config NVS", "nvs_flash_init_partition(\"config\")");

  nvs_handle_t nvs_handle;
  esp_err_t    err = nvs_open_from_partition("config", "config", NVS_READWRITE, &nvs_handle);
  if(err != ESP_OK) fatal_error("Reset Config", "nvs_open nvs_open_from_partition");

  char serial_number[41];
  get_serial_number(serial_number, sizeof(serial_number), CONFIG_USE_DEVICE_ID);
  char device_name[27];
  get_device_name(device_name, sizeof(device_name));

  config.DevRun = 1;
  snprintf(config.DevID, sizeof(config.DevID), "%s", CONFIG_USE_DEVICE_ID);
  snprintf(config.DevSN, sizeof(config.DevSN), "%s", serial_number);
  snprintf(config.DevName, sizeof(config.DevName), "%s", device_name);
  snprintf(config.NewDevID, sizeof(config.NewDevID), "%s", CONFIG_USE_DEVICE_ID);
  config.NewDevFW = CONFIG_USE_DEV_FW;
  snprintf(config.ModuleSN, sizeof(config.ModuleSN), "%s", "00.00.000-00");
  config.ModuleFW = 1;
  config.CrcFW    = 0;

  snprintf(config.WebUser, sizeof(config.WebUser), "admin");
  snprintf(config.WebPsw, sizeof(config.WebPsw), "%s", "");
  snprintf(config.HostName, sizeof(config.HostName), "%s.local", device_name);
  snprintf(config.DevTag, sizeof(config.DevTag), "1");
  // config.WiFiMode  = WIFI_MODE_AP;
  config.WiFiMode  = WIFI_MODE_STA;
  // config.CapPortal = 2;
  config.CapPortal = 1;
  config.DebPort   = DEBUG_UART;
  config.DebLevel  = LEVEL_LOG_INFO;
  memset(config.DebColor, 5, sizeof(config.DebColor));

  snprintf(config.StaSSID, sizeof(config.StaSSID), "PAS-Net");
  snprintf(config.StaPSK, sizeof(config.StaPSK), "MCMega2005!");

  config.IPMode = WIFI_STA_IP_DYNAMIC;

  snprintf(config.StaIP, sizeof(config.StaIP), "%s", "");
  snprintf(config.StaMS, sizeof(config.StaMS), "%s", "");
  snprintf(config.StaGW, sizeof(config.StaGW), "%s", "");
  snprintf(config.ApSSID, sizeof(config.ApSSID), "%s", device_name);
  snprintf(config.ApPSK, sizeof(config.ApPSK), "%s", "");
  snprintf(config.ApIP, sizeof(config.ApIP), "192.168.108.1");
  snprintf(config.ApMS, sizeof(config.ApMS), "255.255.255.0");
  snprintf(config.ApGW, sizeof(config.ApGW), "192.168.108.1");

  /* Сбрасываем информацию о файловой системе */
  config.FSTotal   = 0;
  config.FSUsed    = 0;
  config.FSFree    = 0;
  config.FileCount = 0;
  memset(config.FSList, 0, sizeof(config.FSList));

  /* Сбрасываем список модулей изделия */
  config.ModuleCount = 0;
  memset(config.ModuleList, 0, sizeof(config.ModuleList));

  /* Установка значений по умолчанию для ID */
  config.ModuleID    = get_module_id(serial_number, strlen(serial_number)); /* ID текущего модуля */
  config.TargetID    = 0xFF;                                                /* Целевой модуль при запросе, по умолчанию - все (0xFF) */
  config.DevModuleID = config.ModuleID;                                     /* Переменная для ID модуля */

  /* Добавляем текущий модуль в массив модулей */
  add_module_to_list(LOCAL_MODULE, config.ModuleID, serial_number, device_name, CONFIG_USE_DEV_FW);

  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      if(strcmp(entries[i].key, "FSList") == 0) {
        entries[i].size = config.FileCount * sizeof(file_info_t);
        break;
      }
    }
  }

  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      if(strcmp(entries[i].key, "ModuleList") == 0) {
        entries[i].size = config.ModuleCount * sizeof(module_info_t);
        break;
      }
    }
  }

#if defined(LORA_INTERFACE)
  config.LoRaR1    = 1;
  config.LoRaR1Del = 1;
  config.LoRaR2    = 1;
  config.LoRaR2Del = 1;

  config.LoRaMode  = LORA_NORMAL_MODE_TASK;
  config.LoRaFRQ   = 520;
  config.LoRaTxP   = 22;
  config.LoRaBW    = 5;
  config.LoRaSF    = 7;
#endif


#if defined(DEV_00_00_000_00)
  Device_InitDefaults(&config.Device_00_00_000_00);
#endif


#if defined(CONFIG_USE_TAU951M_P2)
  // config.gnss_data = default;
#endif

  /* Запись значений в NVS */
  for(size_t g = 0; config_group[g].name != NULL; g++) {
    nvs_entry_t* entries = config_group[g].section_config;
    for(size_t i = 0; entries[i].key != NULL; i++) {
      if(update_nvs_item(nvs_handle, entries[i].key, entries[i].value, entries[i].type, entries[i].size) != ESP_OK) {
        nvs_close(nvs_handle);
        fatal_error("Reset Config", "Failed updating data to NVS");
      }
    }
  }

  if(nvs_commit(nvs_handle) != ESP_OK) fatal_error("Reset Config", "nvs_commit");
  nvs_close(nvs_handle);
}

/* ********************************************************** */
/* Задача менеджера NVS */
static void Task_NVS_Manager(void* pvParameters) {
  while(1) {
    switch(flag_nvs_task) {
      case NVS_SAVE_CONFIG_TASK:
        flag_nvs_task = NVS_IDLE_TASK;
        if(Save_Config() != ESP_OK) {
          DEBUG_PRINT(LOG_ERROR, "Task NVS Manager", "Save Data to NVS");
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "System", "Failed Save Data to NVS", NULL);
        }
        break;

      case NVS_READ_CONFIG_TASK:
        flag_nvs_task = NVS_IDLE_TASK;
        if(Read_Config() != ESP_OK) {
          DEBUG_PRINT(LOG_ERROR, "Task NVS Manager", "Read Data from NVS");
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "System", "Failed Read Data from NVS", NULL);
        }
        break;

      case NVS_RESET_CONFIG_TASK:
        flag_nvs_task = NVS_IDLE_TASK;
        Reset_Config();
        DEBUG_PRINT(LOG_INFO, "Task NVS Manager", "Factory Reset");
        WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "System", "Failed Factory Reset", NULL);
        restart();
        break;

      default: flag_nvs_task = NVS_IDLE_TASK; break;
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }

  DEBUG_PRINT(LOG_ERROR, "NVS", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Инициализация хранилища NVS */
void Init_NVS(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) fatal_error("Init NVS", "Invalid Input Data");

  /* Инициализация системного раздела */
  esp_err_t err = nvs_flash_init();
  if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    DEBUG_PRINT(LOG_ERROR, "Init System NVS", "nvs_flash_init");
    if(nvs_flash_erase() != ESP_OK || nvs_flash_init() != ESP_OK) fatal_error("Init System NVS", "Recovery");
  }

  /* Инициализация пользовательского раздела "config" */
  err = nvs_flash_init_partition("config");
  if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    DEBUG_PRINT(LOG_ERROR, "Init Config NVS", "nvs_flash_init_partition");
    if(nvs_flash_erase_partition("config") != ESP_OK || nvs_flash_init_partition("config") != ESP_OK) fatal_error("Init Config NVS", "Recovery");
  }

  /* Попытка чтения конфигурации */
  err               = Read_Config();
  bool config_valid = (err == ESP_OK && config.DevRun > 0 && config.FileCount <= MAX_FILES && config.ModuleCount <= MAX_MODULES);
  if(!config_valid) {
    DEBUG_PRINT("WR!", "Init NVS", "Resetting Config");
    Reset_Config();
    for(size_t g = 0; config_group[g].name != NULL; g++) {
      nvs_entry_t* entries = config_group[g].section_config;
      for(size_t i = 0; entries[i].key != NULL; i++) {
        if(strcmp(entries[i].key, "FSList") == 0) entries[i].size = config.FileCount * sizeof(module_info_t);
        if(strcmp(entries[i].key, "ModuleList") == 0) entries[i].size = config.ModuleCount * sizeof(module_info_t);
      }
    }
    Save_Config();
  }

  /* Обновление счётчика запусков и ID */
  nvs_handle_t nvs_handle;
  if(nvs_open_from_partition("config", "config", NVS_READWRITE, &nvs_handle) != ESP_OK) fatal_error("Init NVS", "nvs_open");
  config.DevRun++;
  config.DevModuleID = get_module_id(config.DevSN, strlen(config.DevSN));
  if(nvs_set_u32(nvs_handle, "DevRun", config.DevRun) != ESP_OK || nvs_commit(nvs_handle) != ESP_OK) {
    nvs_close(nvs_handle);
    fatal_error("Init NVS", "Set DevRun");
  }
  nvs_close(nvs_handle);

  /* Запуск задачи менеджера */
  flag_nvs_task = NVS_SAVE_CONFIG_TASK;
  if(xTaskCreate(Task_NVS_Manager, "Task NVS Manager", task_size, NULL, priority, &xHandle_NVS) != pdPASS) { fatal_error("Init NVS", "Task Not Started"); }

  DEBUG_PRINT(LOG_INFO, "Init NVS", "");
}
