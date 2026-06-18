/* components/udp_manager/udp_manager.h */
#pragma once

#include "../../main/main.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_UDP_MANAGER)

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/* ********************************************************** */
/* Struct: Структура для найденных устройств в сети */
typedef struct {
  char DevIP[16];
  char DevSN[41];
  char DevName[26];
  char DevTag[2];
} found_device_t;
/* array: Глобальный массив устройств */
#define MAX_DEVICES 100
extern found_device_t devices[];
extern uint8_t        device_count;

/* Дескриптор задачи */
extern TaskHandle_t xHandle_UDP_Manager;

/* ********************************************************** */
/* Инициализация UDP Сервера */
void Init_UDP_Manager(uint8_t priority, size_t task_size);

#endif