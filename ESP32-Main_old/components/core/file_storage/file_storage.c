// components/file_storage/file_storage.c

#include "file_storage.h"

#if defined(CONFIG_USE_FILE_SYSTEM)

#include <dirent.h>
#include <esp_littlefs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include "../../common/common.h"
#include "../system_console/system_console.h"

/* ********************************************************** */
/* Информация о файловой системе и файлах */
cJSON* filesystem_info(void) {
  /* Обновляем размеры файловой системы */
  size_t total_bytes = 0, used_bytes = 0;
  if(esp_littlefs_info(PARTITION_LABEL, &total_bytes, &used_bytes) != ESP_OK) fatal_error("File System", "Get Sizes Info");
  config.FSTotal = (uint32_t) total_bytes;
  config.FSUsed  = (uint32_t) used_bytes;
  if(config.FSUsed > config.FSTotal) config.FSUsed = config.FSTotal;
  config.FSFree = config.FSTotal - config.FSUsed;

  /* Очищаем списки файлов */
  memset(config.FSList, 0, sizeof(config.FSList));

  /* Создаём JSON массив файлов */
  cJSON* files_array = cJSON_CreateArray();
  if(!files_array) return NULL;

  size_t file_index = 0;

  /* Реализация простого стека для обхода директорий */
  typedef struct {
    char path[MAX_PATH_LENGTH];
  } dir_stack_t;
  dir_stack_t stack[15];
  int         sp = 0;
  snprintf(stack[sp++].path, sizeof(stack[0].path), "%s", BASE_PATH_FLASH);

  while(sp > 0) {
    char dir_path[MAX_PATH_LENGTH];
    snprintf(dir_path, sizeof(dir_path), "%s", stack[--sp].path);

    DIR* dir = opendir(dir_path);
    if(!dir) {
      DEBUG_PRINT(LOG_ERROR, "File System", "Open Dir Failed: %s", dir_path);
      continue;
    }

    struct dirent* entry;
    while((entry = readdir(dir)) != NULL) {
      /* Пропускаем текущую и родительскую директории */
      if(strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

      /* Формируем полный путь */
      char path[MAX_PATH_LENGTH];
      int  written = snprintf(path, sizeof(path), "%s/%s", dir_path, entry->d_name);
      if(written < 0 || written >= (int) sizeof(path)) {
        DEBUG_PRINT(LOG_ERROR, "File System", "Path too Long: %s/%s", dir_path, entry->d_name);
        continue;
      }

      /* Директория — добавляем в стек */
      DIR* maybe_dir = opendir(path);
      if(maybe_dir) {
        closedir(maybe_dir);
        if(sp < (int) (sizeof(stack) / sizeof(stack[0]))) snprintf(stack[sp++].path, sizeof(stack[0].path), "%s", path);
        continue;
      }

      /* Файл — получаем размер */
      FILE* f = fopen(path, "rb");
      if(!f) continue;
      if(fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        continue;
      }
      long size_long = ftell(f);
      fclose(f);
      if(size_long < 0) continue;

      /* Обновляем FSList и добавляем в JSON массив */
      if(file_index < MAX_FILES) {
        snprintf(config.FSList[file_index].path, sizeof(config.FSList[file_index].path), "%s", path);
        config.FSList[file_index].size = (size_t) size_long;
        file_index++;
      }
      cJSON* file_obj = cJSON_CreateObject();
      if(!file_obj) continue;
      cJSON_AddStringToObject(file_obj, "Path", path);
      cJSON_AddNumberToObject(file_obj, "Size", (double) (size_t) size_long);
      cJSON_AddItemToArray(files_array, file_obj);
    }
    closedir(dir);
  }

  /* Обновляем данные в NVS и возвращаем JSON массив с данными о файлах */
  flag_nvs_task = NVS_SAVE_CONFIG_TASK;
  return files_array;
}


/* ********************************************************** */
/* Прочитать файл по пути path, вернуть содержимое или NULL */
char* read_file(const char* path) {
  FILE* file = fopen(path, "r");
  if(file == NULL) {
    DEBUG_PRINT(LOG_WARNING, "File System", "Open File for Read: %s", path);
    return NULL;
  }

  fseek(file, 0, SEEK_END);
  size_t file_size = ftell(file);
  if(file_size >= MAX_FILE_SIZE) {
    DEBUG_PRINT(LOG_ERROR, "File System", "File is Large: %d", file_size);
    fclose(file);
    return NULL;
  }

  fseek(file, 0, SEEK_SET);
  char* buff = (char*) malloc(file_size + 1); /* +1 для нулевого терминатора */
  if(buff == NULL) {
    DEBUG_PRINT(LOG_ERROR, "File System", "Memory allocation failed");
    fclose(file);
    return NULL;
  }

  size_t length = fread(buff, 1, file_size, file);
  buff[length]  = '\0';
  fclose(file);

  return buff;
}


/* ********************************************************** */
/* Записать в файл по пути path данные data, вернуть результат операции ESP_OK или ESP_FAIL */
esp_err_t write_file(const char* path, const char* data, size_t size) {
  FILE* file = fopen(path, "wb");
  if(file == NULL) {
    DEBUG_PRINT(LOG_ERROR, "File System", "Write File: %s", path);
    return ESP_FAIL;
  }

  /* Записываем данные в файл */
  size_t written = fwrite(data, 1, size, file);
  if(written != size) {
    DEBUG_PRINT(LOG_ERROR, "File System", "Write File: %s", path);
    fclose(file);
    return ESP_FAIL;
  }

  fclose(file);
  return ESP_OK;
}


/* ********************************************************** */
/* Удалить файл по пути path */
esp_err_t delete_file(const char* path) {
  remove(path);

  cJSON* fs_info = cJSON_CreateObject();
  if(!fs_info) {
    DEBUG_PRINT(LOG_ERROR, "ParserSET", "DeleteFile", "Create Root for File System Info");
    return ESP_FAIL;
  }
  cJSON* files_array = filesystem_info();
  if(!files_array) {
    cJSON_Delete(fs_info);
    DEBUG_PRINT(LOG_ERROR, "ParserSET", "DeleteFile", "Create Array for File System Info");
    return ESP_FAIL;
  }
  cJSON_AddItemToObject(fs_info, "FSList", files_array);
  cJSON_AddNumberToObject(fs_info, "FSTotal", config.FSTotal);
  cJSON_AddNumberToObject(fs_info, "FSUsed", config.FSUsed);
  cJSON_AddNumberToObject(fs_info, "FSFree", config.FSFree);
  char* fs_info_str = cJSON_PrintUnformatted(fs_info);
  if(!fs_info_str) {
    DEBUG_PRINT(LOG_ERROR, "FSInfo", "Invalid JSON");
    cJSON_Delete(fs_info);
    return ESP_FAIL;
  }
  DEBUG_PRINT(LOG_DEBUG, "File Deleted", fs_info_str);
  WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "System", "File Deleted", fs_info);
  free(fs_info_str);
  cJSON_Delete(fs_info);

  return ESP_OK;
}


/* ********************************************************** */
/* Переименовать файл name на newName */
esp_err_t rename_file(const char* name, const char* newName) {
  if(rename(name, newName) == 0) return ESP_OK;
  DEBUG_PRINT(LOG_ERROR, "rename_file()", name);
  return ESP_FAIL;
}


/* ********************************************************** */
/* Размонтирование файловой системы */
void Unmount_File_System(void) {
  esp_vfs_littlefs_unregister(PARTITION_LABEL);
  DEBUG_PRINT(LOG_INFO, "File System Unmounted", "");
}

/* ********************************************************** */
/* Инициализация файловой системы */
void Init_File_System(void) {
  /* Настройки LittleFS */
  esp_vfs_littlefs_conf_t fs_config = {
      .base_path              = BASE_PATH_FLASH,
      .partition_label        = PARTITION_LABEL,
      .format_if_mount_failed = true,
      .dont_mount             = false,
  };

  /* Регистрация файловой системы */
  if(esp_vfs_littlefs_register(&fs_config) != ESP_OK) fatal_error("Init File System", "Registration");

  /* Получение информации о файловой системе */
  filesystem_info();

  flag_nvs_task = NVS_SAVE_CONFIG_TASK;
  DEBUG_PRINT(LOG_INFO, "Init File System", "");
}

uint32_t Get_File_Size(const char* path) {
  /* Файл — получаем размер */
  FILE* f = fopen(path, "rb");
  if(!f) return 0;
  if(fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    return 0;
  }
  long size_long = ftell(f);
  fclose(f);
  if(size_long < 0) return 0;
  return (uint32_t) size_long;
}

#endif