/* components/wifi_manager/wifi_manager.h */
#pragma once

#include "../../main/main.h"

/* Перечисления режимов IP адреса в режиме STA */
#define WIFI_STA_IP_DYNAMIC 1
#define WIFI_STA_IP_STATIC  2

#if defined(CONFIG_USE_WIFI_MANAGER)

#include "esp_err.h"

/* ********************************************************** */
/* Перечисление поддерживаемых режимов работы WiFi, храняться в NVS */
#define WIFI_OFF   "OFF"
#define WIFI_STA   "STA"
#define WIFI_AP    "AP"
#define WIFI_APSTA "APSTA"


/* Struct: Структура для найденных точек доступа */
typedef struct {
  char    SSID[32];
  int     RSSI;
  uint8_t Channel;
} found_ap_t;
/* aps: Глобальный массив найденных точек доступа */
#define MAX_AP_NUM 20
extern found_ap_t aps[];

/* ********************************************************** */
/* Сканирование точек доступа */
esp_err_t perform_wifi_scan(void);

/* Инициализация менеджера WiFi */
void Init_WiFi_Manager(uint8_t priority, size_t task_size);

#endif