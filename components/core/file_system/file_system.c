/* components/core/file_system/file_system.c */

#include "file_system.h"

#include <dirent.h>
#include <esp_littlefs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include "system_console.h"


/* ********************************************************** */
/* Название раздела и путь монтирования, должно соответствовать названию в файле разметки *.csv */
/* Максимальная полня длина пути должна быть не более 64 символов включая \0 */
#define BASE_PATH_FLASH "/storage"
#define PARTITION_LABEL "storage"

#define MAX_FILE_SIZE   4096
#define MAX_FILES       50
#define MAX_PATH_LENGTH 32
/* Информация о файлах в файловой системе */
typedef struct {
  char   path[MAX_PATH_LENGTH];
  size_t size;
} file_info_t;

static size_t      fs_total_size = 0;
static size_t      fs_used_size  = 0;
static size_t      fs_free_size  = 0;
static file_info_t fs_list[MAX_FILES];

/* ********************************************************** */
/* Информация о размерах в файловой системе и файлах */
void FS_Size_Info(fs_size_info_t* fs_size_info) {
  if(esp_littlefs_info(PARTITION_LABEL, &fs_size_info->total_bytes, &fs_size_info->used_bytes) != ESP_OK) {
    SC_LOG_E("FS Info", "Get Sizes Info Failed");
    fs_size_info->free_bytes = fs_size_info->total_bytes = fs_size_info->used_bytes = 0;
    return;
  }
  if(fs_size_info->used_bytes > fs_size_info->total_bytes) fs_size_info->used_bytes = fs_size_info->total_bytes;
  fs_size_info->free_bytes = fs_size_info->total_bytes - fs_size_info->used_bytes;
}

/* ********************************************************** */
/* Информация о файловой системе и файлах */
JSON* File_System_Info(void) {
  /* Обновляем размеры файловой системы */
  size_t total_bytes = 0, used_bytes = 0;
  if(esp_littlefs_info(PARTITION_LABEL, &total_bytes, &used_bytes) != ESP_OK) {
    SC_LOG_E("FS Info", "Get Sizes Info Failed");
    return NULL;
  }
  fs_total_size = (uint32_t) total_bytes;
  fs_used_size  = (uint32_t) used_bytes;
  if(fs_used_size > fs_total_size) fs_used_size = fs_total_size;
  fs_free_size = fs_total_size - fs_used_size;

  /* Очищаем списки файлов */
  memset(fs_list, 0, sizeof(fs_list));

  /* Создаём JSON объект */
  JSON* fs_info = JSON_CreateObject();
  if(!fs_info) return NULL;

  /* Создаём JSON массив файлов */
  JSON* files_array = JSON_CreateArray();
  if(!files_array) {
    JSON_Delete(fs_info);
    return NULL;
  }

  size_t file_index = 0;

  /* Реализация простого стека для обхода директорий */
  typedef struct {
    char path[MAX_PATH_LENGTH];
  } dir_stack_t;
  dir_stack_t stack[15];
  int         sp = 0;
  strlcpy(stack[sp++].path, BASE_PATH_FLASH, sizeof(stack[0].path));

  while(sp > 0) {
    char dir_path[MAX_PATH_LENGTH];
    strlcpy(dir_path, stack[--sp].path, sizeof(dir_path));

    DIR* dir = opendir(dir_path);
    if(!dir) {
      SC_LOG_W("FS Info", "Open Dir Failed: %s", dir_path);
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
        SC_LOG_W("FS Info", "Path Too Long: %s/%s", dir_path, entry->d_name);
        continue;
      }

      /* Директория — добавляем в стек */
      DIR* maybe_dir = opendir(path);
      if(maybe_dir) {
        closedir(maybe_dir);
        if(sp < (int) (sizeof(stack) / sizeof(stack[0]))) strlcpy(stack[sp++].path, path, sizeof(stack[0].path));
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
        strlcpy(fs_list[file_index].path, path, sizeof(fs_list[file_index].path));
        fs_list[file_index].size = (size_t) size_long;
        file_index++;
      }

      JSON* file_obj = JSON_CreateObject();
      if(!file_obj) continue;
      JSON_AddStringToObject(file_obj, "Path", path);
      JSON_AddNumberToObject(file_obj, "Size", (double) (size_t) size_long);
      JSON_AddItemToArray(files_array, file_obj);
    }
    closedir(dir);
  }

  /* Добавляем информацию в корневой объект и возвращаем полный JSON объект */
  JSON_AddItemToObject(fs_info, "FSList", files_array);
  JSON_AddNumberToObject(fs_info, "FSTotal", fs_total_size);
  JSON_AddNumberToObject(fs_info, "FSUsed", fs_used_size);
  JSON_AddNumberToObject(fs_info, "FSFree", fs_free_size);
  return fs_info;
}

/* Прочитать файл по пути path, вернуть содержимое или NULL */
char* Read_File(const char* path) {
  FILE* file = fopen(path, "r");
  if(file == NULL) {
    SC_LOG_W("FS Read File", "Open File: %s", path);
    return NULL;
  }
  fseek(file, 0, SEEK_END);
  size_t file_size = ftell(file);
  if(file_size >= MAX_FILE_SIZE) {
    SC_LOG_E("FS Read File", "File is Large: %d", file_size);
    fclose(file);
    return NULL;
  }
  fseek(file, 0, SEEK_SET);
  char* buff = (char*) malloc(file_size + 1);
  if(buff == NULL) {
    SC_LOG_E("FS Read File", "Memory Allocation Failed");
    fclose(file);
    return NULL;
  }
  size_t length = fread(buff, 1, file_size, file);
  buff[length]  = '\0';
  fclose(file);
  return buff;
}

/* Записать в файл по пути path данные data, вернуть результат операции ESP_OK или ESP_FAIL */
JSON* Write_File(const char* path, const char* data, size_t size) {
  FILE* file = fopen(path, "wb");
  if(file == NULL) {
    SC_LOG_E("FS Write File", "Open File: %s", path);
    return File_System_Info();
  }
  size_t written = fwrite(data, 1, size, file);
  if(written != size) {
    SC_LOG_E("FS Write File", "Write File: %s", path);
    fclose(file);
    return File_System_Info();
  }
  fclose(file);
  return File_System_Info();
}

/* Удалить файл по пути path */
JSON* Delete_File(const char* path, bool with_response) {
  if(remove(path) != 0) SC_LOG_W("FS Delete File", "Remove Failed: %s", path);
  if(with_response) return File_System_Info();
  else return NULL;
}

/* Переименовать файл name на newName */
JSON* Rename_File(const char* name, const char* newName) {
  if(rename(name, newName) != 0) { SC_LOG_E("FS Rename File", "File: %s to %s", name, newName); }
  return File_System_Info();
}

/* Размонтирование файловой системы */
void Unmount_File_System(void) {
  esp_vfs_littlefs_unregister(PARTITION_LABEL);
  SC_LOG_I("FS Unmounted", "");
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
  if(esp_vfs_littlefs_register(&fs_config) != ESP_OK) Fatal_Error("Init FS", "Registration");
  SC_LOG_I("Init FS", "");
}
