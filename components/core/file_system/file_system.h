/* components/core/file_system/file_system.h */
#pragma once

#include <esp_err.h>

#include "common.h"


typedef struct {
  size_t total_bytes;
  size_t used_bytes;
  size_t free_bytes;
} fs_size_info_t;

/* ********************************************************** */
/* Информация о размерах в файловой системе и файлах */
void FS_Size_Info(fs_size_info_t* fs_size_info);

/* ********************************************************** */
/* Информация о файловой системе LittleFS и всех файлах в ней */
JSON* File_System_Info();

/* Прочитать файл по пути path, вернуть содержимое или NULL */
char* Read_File(const char* path);

/* Записать в файл по пути path данные data, вернуть результат операции ESP_OK или ESP_FAIL */
JSON* Write_File(const char* path, const char* data, size_t size);

/* Удалить файл по пути path */
JSON* Delete_File(const char* path, bool with_response);

/* Переименовать файл name на newName */
JSON* Rename_File(const char* name, const char* newName);

/* ********************************************************** */
/* Размонтирование файловой системы */
void Unmount_File_System(void);

/* Инициализация файловой системы */
void Init_File_System(void);
