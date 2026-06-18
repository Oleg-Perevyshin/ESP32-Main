/* components/core/wifi_service/wifi_service.h */

#pragma once

#include <esp_err.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <time.h>

#include "common.h"



/* Структура для найденных точек доступа */
typedef struct {
  char    SSID[32];
  int     RSSI;
  uint8_t Channel;
} found_ap_t;
extern found_ap_t ap_list[];

typedef enum {
  WIFI_STA_IP_DYNAMIC = 0,
  WIFI_STA_IP_STATIC,
} wifi_ipmode_t;

/* ********************************************************** */
/* Проверка сетевого подключения (WiFi + IP) */
bool Check_Network_Connection(void);

/* ********************************************************** */
/* Инициализация WiFi сервиса */
void Init_WiFi_Service(uint8_t task_priority, size_t task_stack_size);

/* ********************************************************** */
/* Инициализация SNTP с автосинхронизацией */
void WiFi_Init_SNTP(void);

/* Деинициализация SNTP */
void WiFi_Deinit_SNTP(void);

/* Получить текущее время в структуре tm */
esp_err_t WiFi_Get_Local_Time(struct tm* time_info);

/* ********************************************************** */
/* Колбэки для config_service */
void WiFi_Callback_Mode_Changed(void);
void WiFi_Callback_STA_Changed(void);
void WiFi_Callback_AP_Changed(void);

/* ********************************************************** */
/* Запустить сканирование сетей */
esp_err_t GetAPsList_Async(iface_t interface);
