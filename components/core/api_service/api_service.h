/* components/core/api_service/api_service.h */
/* Только транспорт и базовая маршрутизация */
#pragma once

#include <freertos/FreeRTOS.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "config_service.h"
#include "dictionary.h"
#include "file_system.h"
#include "http_service.h"
#include "system_console.h"
#include "wifi_service.h"

void Parser_GET(iface_t source_request, meta_data_t* meta_data, void* data);
void Parser_SET(iface_t source_request, meta_data_t* meta_data, void* data);
void Parser_OK(iface_t source_request, meta_data_t* meta_data, void* data);
void Parser_ER(iface_t source_request, meta_data_t* meta_data, void* data);

/* Обработчик получения модуль конфига */
void OnModuleConfigReceived(iface_t source_request, meta_data_t* meta_data, void* data);

void time_waiting_async(iface_t source_request, meta_data_t* meta_data, TickType_t timeout, EventGroupHandle_t group, EventBits_t bits,
                        TaskHandle_t* task_handle, const char* task_name,
                        void (*callback)(iface_t source_request, meta_data_t* meta_data, void* data));
void bit_set(EventGroupHandle_t group, EventBits_t bits);
void cancel_wait_task(TaskHandle_t* task_handle);

/* Инициализация группы событий API */
void Init_API_EventGroup();
