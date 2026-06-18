/* components/core/system_console/system_console.h */
#pragma once

#include <esp_crc.h>
#include <stdint.h>

#include "common.h"

/* ********************************************************** */
/* Номер порта, если используется интерфейс UART */
#define SC_UART_NUM 0

/* ********************************************************** */
/* Интерфейсы системной консоли */
typedef enum {
  SC_IFACE_NONE = 0, /* Консоль отключена (не рекомендуется) */
  SC_IFACE_UART = 1, /* UART порт */
  SC_IFACE_USB  = 2, /* USB порт */
} sc_interface_t;

/* ********************************************************** */
/* Спец символы протокола */
#define SC_SOH   0x01 /* Начало пакета */
#define SC_US    0x1F /* Разделитель заголовка и аргумента */
#define SC_STX   0x02 /* Начало данных */
#define SC_ETX   0x03 /* Конец данных */
#define SC_EOT   0x04 /* Конец пакета */

/* Заголовки приемника и их коды для хранения в очереди */
#define SC_H_GET "GET"
#define SC_H_SET "SET"
#define SC_H_OK  "OK!"
#define SC_H_ER  "ER!"

/* ********************************************************** */
/* Установка уровня логирования */
void SC_Set_Level(log_level_t level);

/* Инициализация System Console TX */
void Init_SC_Tx(sc_interface_t iface);

/* Инициализация System Console RX */
void Init_SC_Rx(sc_interface_t iface, uint8_t task_priority, size_t task_stack_size);

/* ********************************************************** */
/* Колбэки */
void SC_Callback_LogLevel_Changed(void);

/* ********************************************************** */
/* Макросы для отправки логов */
/* Неблокирующая операция, сообщение ставится в очередь */
/* Формат: [SOH] HEADER [US] ARGUMENT [STX] VALUE [ETX] CRC8 [US] FHS [EOT] */
void SC_Log(const char* header, const char* arg, const char* format, ...);
#define SC_LOG_E(arg, format, ...) SC_Log(LOG_ERROR, arg, format, ##__VA_ARGS__)
#define SC_LOG_W(arg, format, ...) SC_Log(LOG_WARNING, arg, format, ##__VA_ARGS__)
#define SC_LOG_I(arg, format, ...) SC_Log(LOG_INFO, arg, format, ##__VA_ARGS__)
#define SC_LOG_D(arg, format, ...) SC_Log(LOG_DEBUG, arg, format, ##__VA_ARGS__)
#define SC_SEND(meta_data, value)                                          \
  do {                                                                     \
    meta_data_t* metadata = (meta_data_t*) meta_data;                      \
    const char*  header   = dict_find_str(metadata->h_code, header_map);   \
    const char*  arg      = dict_find_str(metadata->a_code, argument_map); \
    char*        _json    = JSON_Print(value);                             \
    if(_json) {                                                            \
      SC_Log(header, arg, "%s", _json);                                    \
      free(_json);                                                         \
    }                                                                      \
  } while(0)
