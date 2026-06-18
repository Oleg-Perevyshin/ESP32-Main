/* components/file_storage/file_storage.h */
#pragma once

#include "../../main/main.h"

#if defined(CONFIG_USE_FILE_SYSTEM)

#include <cJSON.h>
#include <esp_err.h>

/* ********************************************************** */
/* Информация о файловой системе LittleFS и всех файлах в ней */
cJSON* filesystem_info();

/* Прочитать файл по пути path, вернуть содержимое или NULL */
char* read_file(const char* path);

/* Записать в файл по пути path данные data, вернуть результат операции ESP_OK или ESP_FAIL */
esp_err_t write_file(const char* path, const char* data, size_t size);

/* Удалить файл по пути path */
esp_err_t delete_file(const char* path);

/* Переименовать файл name на newName */
esp_err_t rename_file(const char* name, const char* newName);

/* ********************************************************** */
/* Размонтирование файловой системы */
void Unmount_File_System(void);

/* Инициализация файловой системы */
void Init_File_System(void);

/*  */
uint32_t Get_File_Size(const char* path);
#endif