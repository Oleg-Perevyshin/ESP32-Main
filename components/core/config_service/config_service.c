/* components/core/config_service/config_service.c */
#include "config_service.h"

#include <freertos/FreeRTOS.h>
#include <stdint.h>
#include <string.h>

#include "common.h"
#include "system_console.h"

const char* DEV_ID                  = NULL;
uint32_t    DEV_FW                  = 1;
const char* MODEL_DESCRIPTION       = NULL;
const char* SERVER_DOMAIN           = NULL;
const char* MANUFACTURER            = NULL;
const char* MANUFACTURER_URL        = NULL;
const char* DEVICE_URL              = NULL;
const char* SYSTEM_USER             = NULL;
const char* SYSTEM_PASSWORD         = NULL;
const char* SERVER_CERTIFICATE_PATH = NULL;
const char* BACKUP_CONFIG_PATH      = NULL;

/* ********************************************************** */
/* Статический реестр */
#define MAX_GROUPS 32
static nvs_group_t g_registry[MAX_GROUPS];
static int         group_cnt       = 0;
static bool        is_init         = false;
static bool        is_mcfg_correct = false;

/* ********************************************************** */
/* Поиск группы */
static nvs_group_t* find_group(const char* name) {
  for(int i = 0; i < group_cnt; i++) {
    if(strcmp(g_registry[i].name, name) == 0) return &g_registry[i];
  }
  return NULL;
}

/* Поиск записи по ключу во всех группах */
static nvs_entry_t* find_entry(const char* key) {
  for(int g = 0; g < group_cnt; g++) {
    nvs_entry_t* entries = g_registry[g].section_config;
    for(int i = 0; entries[i].key != NULL; i++) {
      if(strcmp(entries[i].key, key) == 0) return &entries[i];
    }
  }
  return NULL;
}

/* ********************************************************** */
/* Инициализация сервиса конфигураций */
void Init_Config_Service(const config_params_t* params) {
  esp_err_t err = nvs_flash_init();
  if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    SC_LOG_E("Init Config Service", "nvs_flash_init");
    if(nvs_flash_erase() != ESP_OK || nvs_flash_init() != ESP_OK) Fatal_Error("Init Config Service", "System NVS Recovery");
  }
  err = nvs_flash_init_partition("config");
  if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    SC_LOG_E("Init Config Service", "nvs_flash_init_partition");
    if(nvs_flash_erase_partition("config") != ESP_OK || nvs_flash_init_partition("config") != ESP_OK)
      Fatal_Error("Init Config Service", "Config NVS Recovery");
  }

  DEV_ID                  = params->cat_dev_id;
  DEV_FW                  = params->dev_fw;
  MODEL_DESCRIPTION       = params->model_description;
  SERVER_DOMAIN           = params->server_domain;
  MANUFACTURER            = params->manufacturer;
  MANUFACTURER_URL        = params->manufacturer_url;
  DEVICE_URL              = params->device_url;
  SYSTEM_USER             = params->system_user;
  SYSTEM_PASSWORD         = params->system_password;
  SERVER_CERTIFICATE_PATH = params->server_certificate_path;
  BACKUP_CONFIG_PATH      = params->backup_config_path;

  group_cnt               = 0;
  is_init                 = true;

  SC_LOG_I("Init Config Service", "");

  Init_Main_Config();
}

/* Полная очистка NVS */
void Config_ClearNVS(const char* partition) {
  esp_err_t err;
  if(partition == NULL) {
    return SC_LOG_W("Config_ClearNVS", "Invalid Partition Name");
  } else {
    err = nvs_flash_erase_partition(partition);
    if(err != ESP_OK) return SC_LOG_E("Config_ClearNVS", "Failed Erase '%s': %s", partition, esp_err_to_name(err));
  }

  SC_LOG_I("Config_ClearNVS", "Partition '%s' Erased | Restarting System...", partition ? partition : "All");
  vTaskDelay(pdMS_TO_TICKS(250));
  esp_restart();
}

/* ********************************************************** */
/* Регистрация группы */
esp_err_t Config_Group_Registrar(const nvs_group_t* group) {
  if(!is_init) return ESP_ERR_INVALID_STATE;
  if(!group || !group->name) return ESP_ERR_INVALID_ARG;
  if(group_cnt >= MAX_GROUPS) return ESP_ERR_NO_MEM;
  if(find_group(group->name) != NULL) return ESP_ERR_INVALID_STATE;
  g_registry[group_cnt++] = *group;
  SC_LOG_I("Config Service", "Registered Group: %s", group->name);
  return ESP_OK;
}

/* Сброс конфигурации группы к значениям по умолчанию */
esp_err_t Config_Reset_Default(const char* group_name) {
  nvs_group_t* group = find_group(group_name);
  if(!group) {
    SC_LOG_W("Config Service Reset Default", "Group '%s' Not Found", group_name);
    return ESP_ERR_NOT_FOUND;
  }

  /* Удаляем все ключи этой группы */
  nvs_handle_t handle;
  esp_err_t    err = nvs_open_from_partition("config", "config", NVS_READWRITE, &handle);
  if(err != ESP_OK) {
    SC_LOG_E("Config Service Reset", "NVS Open Error: %s", esp_err_to_name(err));
    return err;
  }

  size_t         prefix_len = strlen(group_name);
  nvs_iterator_t it         = NULL;
  esp_err_t      find_res   = nvs_entry_find("config", NULL, NVS_TYPE_ANY, &it);
  while(find_res == ESP_OK) {
    nvs_entry_info_t info;
    nvs_entry_info(it, &info);
    if(strncmp(info.key, group_name, prefix_len) == 0 && info.key[prefix_len] == '.') {
      SC_LOG_D("Config Service Reset", "Found key to delete: %s", info.key);
      esp_err_t erase_err = nvs_erase_key(handle, info.key);
      if(erase_err != ESP_OK) { SC_LOG_E("Config Service Reset", "Failed to erase key %s: %s", info.key, esp_err_to_name(erase_err)); }
    }
    find_res = nvs_entry_next(&it);
  }
  nvs_release_iterator(it);

  nvs_commit(handle);
  nvs_close(handle);
  SC_LOG_W("Config Service Reset", "Erased Keys for Group: %s", group_name);

  /* Если is_mcfg_correct=false — полное стирание раздела */
  if(!is_mcfg_correct) {
    SC_LOG_W("Config Service Reset", "Erasing NVS Partition");
    nvs_flash_erase_partition("config");
    nvs_flash_init_partition("config");
    is_mcfg_correct = true;
  }

  /* Вызываем колбэк для сброса структуры к значениям по умолчанию */
  if(group->on_missing) {
    SC_LOG_D("Config Service Reset", "Calling 'on_missing' for Group: %s", group_name);
    group->on_missing();
  }

  SC_LOG_I("Config Service Reset", "'%s' Group Settings Reset", group_name);

  /* Сохраняем сброшенные значения в NVS */
  return Config_Save_NVS(group_name);
}

/* ********************************************************** */
/* Запись значений в NVS в указанную группу с проверкой */
esp_err_t Config_Save_NVS(const char* group_name) {
  nvs_group_t* group = find_group(group_name);
  if(!group) {
    SC_LOG_W("Config Service Save", "Group '%s' Not Found", group_name);
    return ESP_ERR_NOT_FOUND;
  }

  nvs_handle_t handle;
  esp_err_t    err = nvs_open_from_partition("config", "config", NVS_READWRITE, &handle);
  if(err != ESP_OK) {
    SC_LOG_E("Config Service Save", "nvs_open");
    return err;
  }

  for(int i = 0; group->section_config[i].key != NULL; i++) {
    nvs_entry_t* entry = &group->section_config[i];
    if(!entry->in_nvs) continue;
    void*     ptr        = entry->value;
    size_t    entry_size = entry->size;
    esp_err_t err        = ESP_OK;
    if(entry->type == NVS_TYPE_BLOB && entry_size == 0) continue;
    switch(entry->type) {
      case NVS_TYPE_I8: {
        int8_t current;
        if(nvs_get_i8(handle, entry->key, &current) == ESP_OK && current == *(int8_t*) ptr) continue;
        err = nvs_set_i8(handle, entry->key, *(int8_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS I8 | %s: %d (failed)", entry->key, *(int8_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS I8 | %s: %d", entry->key, *(int8_t*) ptr);
        break;
      }
      case NVS_TYPE_U8: {
        uint8_t current;
        if(nvs_get_u8(handle, entry->key, &current) == ESP_OK && current == *(uint8_t*) ptr) continue;
        err = nvs_set_u8(handle, entry->key, *(uint8_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS U8 | %s: %u (failed)", entry->key, *(uint8_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS U8 | %s: %u", entry->key, *(uint8_t*) ptr);
        break;
      }
      case NVS_TYPE_I16: {
        int16_t current;
        if(nvs_get_i16(handle, entry->key, &current) == ESP_OK && current == *(int16_t*) ptr) continue;
        err = nvs_set_i16(handle, entry->key, *(int16_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS I16 | %s: %d (failed)", entry->key, *(int16_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS I16 | %s: %d", entry->key, *(int16_t*) ptr);
        break;
      }
      case NVS_TYPE_U16: {
        uint16_t current;
        if(nvs_get_u16(handle, entry->key, &current) == ESP_OK && current == *(uint16_t*) ptr) continue;
        err = nvs_set_u16(handle, entry->key, *(uint16_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS U16 | %s: %u (failed)", entry->key, *(uint16_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS U16 | %s: %u", entry->key, *(uint16_t*) ptr);
        break;
      }
      case NVS_TYPE_I32: {
        int32_t current;
        if(nvs_get_i32(handle, entry->key, &current) == ESP_OK && current == *(int32_t*) ptr) continue;
        err = nvs_set_i32(handle, entry->key, *(int32_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS I32 | %s: %d (failed)", entry->key, *(int32_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS I32 | %s: %d", entry->key, *(int32_t*) ptr);
        break;
      }
      case NVS_TYPE_U32: {
        uint32_t current;
        if(nvs_get_u32(handle, entry->key, &current) == ESP_OK && current == *(uint32_t*) ptr) continue;
        err = nvs_set_u32(handle, entry->key, *(uint32_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS U32 | %s: %u (failed)", entry->key, *(uint32_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS U32 | %s: %u", entry->key, *(uint32_t*) ptr);
        break;
      }
      case NVS_TYPE_I64: {
        int64_t current;
        if(nvs_get_i64(handle, entry->key, &current) == ESP_OK && current == *(int64_t*) ptr) continue;
        err = nvs_set_i64(handle, entry->key, *(int64_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS I64 | %s: %lld (failed)", entry->key, (long long) *(int64_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS I64 | %s: %lld", entry->key, (long long) *(int64_t*) ptr);
        break;
      }
      case NVS_TYPE_U64: {
        uint64_t current;
        if(nvs_get_u64(handle, entry->key, &current) == ESP_OK && current == *(uint64_t*) ptr) continue;
        err = nvs_set_u64(handle, entry->key, *(uint64_t*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS U64 | %s: %llu (failed)", entry->key, (unsigned long long) *(uint64_t*) ptr);
        else SC_LOG_D("Config Service Save", "NVS U64 | %s: %llu", entry->key, (unsigned long long) *(uint64_t*) ptr);
        break;
      }
      case NVS_TYPE_STR: {
        char   current[256];
        size_t current_size = sizeof(current);
        if(nvs_get_str(handle, entry->key, current, &current_size) == ESP_OK && strcmp(current, (char*) ptr) == 0) continue;
        err = nvs_set_str(handle, entry->key, (char*) ptr);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS STR | %s: %s (failed)", entry->key, (char*) ptr);
        else SC_LOG_D("Config Service Save", "NVS STR | %s: %s", entry->key, (char*) ptr);
        break;
      }
      case NVS_TYPE_BLOB: {
        void* blob_data = ptr;
        if(entry->size == 0) {
          SC_LOG_W("Config Service Save", "NVS BLOB | Skip Empty BLOB: %s", entry->key);
          continue;
        }
        size_t current_size = 0;
        bool   skip         = false;
        if(nvs_get_blob(handle, entry->key, NULL, &current_size) == ESP_OK && current_size == entry->size) {
          void* current_blob = malloc(current_size);
          if(current_blob && nvs_get_blob(handle, entry->key, current_blob, &current_size) == ESP_OK &&
             memcmp(current_blob, blob_data, current_size) == 0) {
            skip = true;
          }
          free(current_blob);
        }
        if(skip) continue;
        err = nvs_set_blob(handle, entry->key, blob_data, entry_size);
        if(err != ESP_OK) SC_LOG_W("Config Service Save", "NVS BLOB | %s (failed)", entry->key);
        else SC_LOG_D("Config Service Save", "NVS BLOB | %s", entry->key);
        break;
      }
      default: {
        SC_LOG_W("Config Service Save", "NVS | Unknown Type");
        err = ESP_ERR_INVALID_ARG;
      }
    }

    if(err != ESP_OK) {
      nvs_close(handle);
      return err;
    }
  }

  err = nvs_commit(handle);
  nvs_close(handle);
  if(group->on_save) group->on_save();
  SC_LOG_I("Config Service Save", "NVS Group '%s' Saved", group_name);
  return err;
}

/* Чтение значения из NVS по имени группы */
esp_err_t Config_Load_NVS(const char* group_name) {
  nvs_group_t* group = find_group(group_name);
  if(!group) {
    SC_LOG_W("Config Service Load", "Group '%s' Not Found", group_name);
    return ESP_ERR_NOT_FOUND;
  }
  bool         has_missing = false;
  nvs_handle_t handle;
  esp_err_t    err = nvs_open_from_partition("config", "config", NVS_READONLY, &handle);
  if(err != ESP_OK && strcmp(group_name, "CFG") == 0) {
    SC_LOG_W("Config Service Load", "NVS Not Exists | Reset CFG");
    Config_Reset_Default("CFG");
    err = nvs_open_from_partition("config", "config", NVS_READONLY, &handle);
    if(err != ESP_OK) Fatal_Error("Config Service Load", "Failed Open NVS");
  } else if(err != ESP_OK) {
    SC_LOG_E("Config Service Load", "First Opening Partition | GroupName: %s", group_name);
    return err;
  }

  for(int i = 0; group->section_config[i].key != NULL; i++) {
    nvs_entry_t* entry = &group->section_config[i];
    if(!entry->in_nvs) continue;
    void*     ptr      = entry->value;
    esp_err_t read_err = ESP_OK;
    switch(entry->type) {
      case NVS_TYPE_U8: read_err = nvs_get_u8(handle, entry->key, (uint8_t*) ptr); break;
      case NVS_TYPE_I8: read_err = nvs_get_i8(handle, entry->key, (int8_t*) ptr); break;
      case NVS_TYPE_U16: read_err = nvs_get_u16(handle, entry->key, (uint16_t*) ptr); break;
      case NVS_TYPE_I16: read_err = nvs_get_i16(handle, entry->key, (int16_t*) ptr); break;
      case NVS_TYPE_U32: read_err = nvs_get_u32(handle, entry->key, (uint32_t*) ptr); break;
      case NVS_TYPE_I32: read_err = nvs_get_i32(handle, entry->key, (int32_t*) ptr); break;
      case NVS_TYPE_U64: read_err = nvs_get_u64(handle, entry->key, (uint64_t*) ptr); break;
      case NVS_TYPE_I64: read_err = nvs_get_i64(handle, entry->key, (int64_t*) ptr); break;
      case NVS_TYPE_STR: {
        size_t required = 0;
        read_err        = nvs_get_str(handle, entry->key, NULL, &required);
        if(read_err == ESP_OK && required > entry->size) {
          SC_LOG_W("Config Service Load", "Str too Long: %s", entry->key);
          read_err = ESP_ERR_NVS_INVALID_LENGTH;
        } else if(read_err == ESP_OK) read_err = nvs_get_str(handle, entry->key, (char*) ptr, &(size_t) {entry->size});
        break;
      }
      case NVS_TYPE_BLOB: {
        if(entry->size == 0) break;
        size_t required = 0;
        read_err        = nvs_get_blob(handle, entry->key, NULL, &required);
        if(read_err == ESP_OK && required > entry->size) {
          SC_LOG_W("Config Service Load", "Blob too Large: %s", entry->key);
          read_err = ESP_ERR_NVS_INVALID_LENGTH;
        } else if(read_err == ESP_OK) read_err = nvs_get_blob(handle, entry->key, ptr, &required);
        break;
      }
      default: SC_LOG_E("Config Service Load", "Unsupported Type %d For Key: %s", entry->type, entry->key); read_err = ESP_ERR_INVALID_ARG;
    }
    if(read_err == ESP_ERR_NVS_NOT_FOUND) {
      has_missing = true;
      SC_LOG_W("Config Service Load", "Key Not Found: %s", entry->key);
    }
    if(read_err != ESP_ERR_NVS_NOT_FOUND && read_err != ESP_OK) SC_LOG_W("Config Service Load", "Read Failed: %s", entry->key);
  }
  nvs_close(handle);

  /* Если есть хотя бы один отсутствующий ключ — вызываем сброс настроек по умолчанию */
  if(has_missing) return Config_Reset_Default(group_name);

  /* Все ключи найдены — помечаем NVS как валидное */
  is_mcfg_correct = true;

  /* Вызываем колбэк после чтения из NVS */
  if(group->on_load) group->on_load();
  SC_LOG_I("Config Service Load", "NVS Group '%s' Loaded", group_name);
  return ESP_OK;
}

/* ********************************************************** */
/* Обновление конфигурации из JSON с опциональным сохранением в NVS */
void Config_Set(JSON* root, JSON* changes, bool is_save_nvs) {
  if(!root || !changes) return;

  /* Массив для хранения уникальных имен групп */
  char* group_names[MAX_GROUPS] = {0};
  int   group_count             = 0;

  JSON_SortObject(root);

  /* Парсим JSON и обновляем значения в памяти */
  JSON* item;
  JSON_ArrayForEach(item, root) {
    const char* full_key = item->key_name;
    if(!full_key) continue;

    /* Парсим формат "Group.key" */
    const char* dot = strchr(full_key, '.');
    if(!dot) continue;

    char   gname[16] = {0};
    size_t g_len     = dot - full_key;
    if(g_len >= sizeof(gname)) continue;
    strlcpy(gname, full_key, g_len + 1);

    /* Проверяем, существует ли группа в массиве */
    bool group_exists = false;
    for(int i = 0; i < group_count; i++) {
      if(strcmp(group_names[i], gname) == 0) {
        group_exists = true;
        break;
      }
    }

    /* Если группы нет в массиве, добавляем её */
    if(!group_exists && group_count < MAX_GROUPS) {
      group_names[group_count] = strdup(gname);
      group_count++;
    }

    nvs_group_t* group = NULL;
    group              = find_group(gname);
    if(!group) continue;
    nvs_entry_t* entries = group->section_config;
    if(!entries) continue;

    nvs_entry_t* entry = NULL;
    for(int i = 0; entries[i].key != NULL; i++) {
      if(strcmp(entries[i].key, full_key) == 0) {
        entry = &entries[i];
        break;
      }
    }
    if(!entry) continue;

    /* Обновляем значение в памяти и добавляем изменения в JSON */
    switch(entry->type) {
      case NVS_TYPE_I8:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(int8_t*) entry->value = (int8_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %d", full_key, *(int8_t*) entry->value);
        }
        break;
      case NVS_TYPE_U8:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(uint8_t*) entry->value = (uint8_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %u", full_key, *(uint8_t*) entry->value);
        }
        break;
      case NVS_TYPE_I16:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(int16_t*) entry->value = (int16_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %d", full_key, *(int16_t*) entry->value);
        }
        break;
      case NVS_TYPE_U16:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(uint16_t*) entry->value = (uint16_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %u", full_key, *(uint16_t*) entry->value);
        }
        break;
      case NVS_TYPE_I32:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(int32_t*) entry->value = (int32_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %d", full_key, *(int32_t*) entry->value);
        }
        break;
      case NVS_TYPE_U32:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(uint32_t*) entry->value = (uint32_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %u", full_key, *(uint32_t*) entry->value);
        }
        break;
      case NVS_TYPE_I64:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(int64_t*) entry->value = (int64_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %lld", full_key, *(int64_t*) entry->value);
        }
        break;
      case NVS_TYPE_U64:
        if(JSON_IsType(item, JSON_CHECK_NUMBER)) {
          JSON_AddNumberToObject(changes, full_key, *(uint64_t*) entry->value = (uint64_t) item->value_num);
          SC_LOG_D("Config Set", "Changes %s: %llu", full_key, *(uint64_t*) entry->value);
        }
        break;
      case NVS_TYPE_STR:
        if(JSON_IsType(item, JSON_CHECK_STRING)) {
          strlcpy((char*) entry->value, item->value_str, entry->size);
          JSON_AddStringToObject(changes, full_key, (const char*) entry->value);
          SC_LOG_D("Config Set", "Changes %s: %s", full_key, (const char*) entry->value);
        }
        break;
      case NVS_TYPE_BLOB:
        if(JSON_IsType(item, JSON_CHECK_ARRAY)) {
          size_t blob_size = JSON_GetArraySize(item);
          if(blob_size > 0 && blob_size <= entry->size) {
            uint8_t* blob_data = (uint8_t*) entry->value;
            for(size_t j = 0; j < blob_size; j++) {
              JSON* arr_item = JSON_GetArrayItem(item, j);
              if(JSON_IsType(arr_item, JSON_CHECK_NUMBER)) blob_data[j] = (uint8_t) arr_item->value_num;
            }
            JSON* blob_json = JSON_CreateArray();
            for(size_t j = 0; j < blob_size; j++) JSON_AddItemToArray(blob_json, JSON_CreateNumber(blob_data[j]));
            JSON_AddItemToObject(changes, full_key, blob_json);
            SC_LOG_D("Config Set", "Changes Key '%s'", full_key);
            Print_HEX("Config Set", blob_data, blob_size);
          }
        }
        break;
      case NVS_TYPE_ANY:
        SC_LOG_D("Config Set", "NVS_TYPE_ANY: checking value for key '%s'", full_key);
        if(JSON_IsType(item, JSON_CHECK_ARRAY)) {
          SC_LOG_D("Config Set", "It IS an array!");
          size_t array_size = JSON_GetArraySize(item);
          SC_LOG_D("Config Set", "Array size: %zu", array_size);
          if(array_size > 0 && array_size * sizeof(float) <= entry->size) {
            float* float_data = (float*) entry->value;
            for(size_t j = 0; j < array_size; j++) {
              JSON* arr_item = JSON_GetArrayItem(item, j);
              if(JSON_IsType(arr_item, JSON_CHECK_NUMBER)) { float_data[j] = (float) arr_item->value_num; }
            }
            /* Формируем JSON ответа */
            JSON* result_array = JSON_CreateArray();
            for(size_t j = 0; j < array_size; j++) { JSON_AddItemToArray(result_array, JSON_CreateNumber(float_data[j])); }
            JSON_AddItemToObject(changes, full_key, result_array);
            SC_LOG_D("Config Set", "Changes %s: [%.2f, %.2f, %.2f]", full_key, float_data[0], float_data[1], float_data[2]);
          }
        } else {
          SC_LOG_D("Config Set", "It is NOT an array");
        }
        break;
      default: SC_LOG_W("Config Set", "Unknown Type"); break;
    }
    if(entry->on_update) entry->on_update();
  }

  /* Сохраняем в NVS если требуется */
  for(int i = 0; i < group_count; i++) {
    if(is_save_nvs && group_names[i]) Config_Save_NVS(group_names[i]);
    free(group_names[i]);
  }
}

/* ********************************************************** */
/* Получение указателя на значение по ключу */
void* GetConfigParam(const char* key) {
  if(!key || !is_init) return NULL;
  nvs_entry_t* entry = find_entry(key);
  if(!entry) {
    SC_LOG_W("GetConfigParam", "Key Not Found: %s", key);
    return NULL;
  }
  return entry->value;
}

/* ********************************************************** */
/* Собрать и вернуть полную конфигурацию всех зарегистрированных групп */
JSON* Get_Dev_Config(const char* group_name) {
  if(!is_init) return NULL;
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;

  /* Если запрошен конкретный компонент */
  if(group_name) {
    for(int i = 0; i < group_cnt; i++) {
      if(strcmp(g_registry[i].name, group_name) == 0) {
        JSON* component_config = g_registry[i].config_getter();
        if(!component_config) {
          JSON_Delete(root);
          return NULL;
        }
        JSON* item = NULL;
        JSON_ArrayForEach(item, component_config) JSON_AddItemToObject(root, item->key_name, JSON_Duplicate(item));
        JSON_Delete(component_config);
        SC_LOG_D("Config Service", "Got Config: %s", group_name);
        return root;
      }
    }
    JSON_Delete(root);
    SC_LOG_W("Config Service", "Component Not Found: %s", group_name);
    return NULL;
  }

  /* Если запрошены все конфиги */
  for(int i = 0; i < group_cnt; i++) {
    JSON* component_config = g_registry[i].config_getter();
    if(!component_config) continue;
    JSON* item = NULL;
    JSON_ArrayForEach(item, component_config) JSON_AddItemToObject(root, item->key_name, JSON_Duplicate(item));
    JSON_Delete(component_config);
    SC_LOG_D("Config Service", "Added Config: %s", g_registry[i].name);
  }
  return root;
}
