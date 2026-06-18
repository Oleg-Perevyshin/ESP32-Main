// components/nvs_storage/nvs_storage.h
#pragma once

#include <cJSON.h>
#include <esp_err.h>
#include <nvs_flash.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../main/main.h"

/* ********************************************************** */
extern module_port_t module_port;

// extern nvs_entry_t nvs_entries[];

/* Инициализация хранилища NVS */
void Init_NVS(uint8_t priority, size_t task_size);

/* Обновляем значения переменных из ParsetSET и изменения устанавливаем в объект changes */
void Set_Config(cJSON* root, cJSON* changes);

/* Функция для обновления значений в структуре */
esp_err_t set_value_to_store(const char* key, const void* value, nvs_type_t type);