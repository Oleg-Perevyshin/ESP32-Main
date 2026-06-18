/* components/driver/E32-433T33D/driver.h */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_E32_433T33D)

#include <driver/gpio.h>
#include <driver/uart.h>
#include <stdbool.h>
#include <stdint.h>

/* Режимы работы */
typedef enum {
  MODE_NORMAL    = 0, /* Может отправлять и получать */
  MODE_WAKEUP    = 1, /* Отправляет преамбулу для пробуждения приемника */
  MODE_POWERDOWN = 2, /* Не может передавать, прием работает только в режиме пробуждения */
  MODE_PROGRAM   = 3, /* Для программирования */
} e32_mode_t;

/* Варианты сохранения */
typedef enum {
  PERMANENT = 0xC0, /* В память */
  TEMPORARY = 0xC2, /* До выключения питания */
} e32_save_t;

/* Параметры порта (паритет) */
typedef enum {
  PB_8N1 = 0b00, /* 8 бит | без контроля | 1 стоп бит */
  PB_8O1 = 0b01, /* 8 бит | с контролем нечетности | 1 стоп бит */
  PB_8E1 = 0b11, /* 8 бит | с контролем четности | 1 стоп бит */
} e32_parity_t;

/* Скорость обмена по UART */
typedef enum {
  UDR_1200   = 0b000, /* 1.2 kb/s */
  UDR_2400   = 0b001, /* 2.4 kb/s */
  UDR_4800   = 0b010, /* 4.8 kb/s */
  UDR_9600   = 0b011, /* 9.6 kb/s (по умолчанию) */
  UDR_19200  = 0b100, /* 19.2 kb/s */
  UDR_38400  = 0b101, /* 38.4 kb/s */
  UDR_57600  = 0b110, /* 57.6 kb/s */
  UDR_115200 = 0b111, /* 115.2 kb/s */
} e32_uart_rate_t;

/* Скорость обмена по радиоканала */
typedef enum {
  ADR_300   = 0b000, /* 0.3 kb/s */
  ADR_1200  = 0b001, /* 1.2 kb/s */
  ADR_2400  = 0b010, /* 2.4 kb/s (по умолчанию) */
  ADR_4800  = 0b011, /* 4.8 kb/s */
  ADR_9600  = 0b100, /* 9.6 kb/s */
  ADR_19200 = 0b101, /* 19.2 kb/s */
} e32_air_rate_t;

/* Опциональные биты модуля */
typedef enum {
  OPT_FMDISABLE   = 0b0,   /* Режим передачи Fix Mode - выключен (по умолчанию) */
  OPT_FMENABLE    = 0b1,   /* Режим передачи Fix Mode - включен */
  OPT_IOOPENDRAIN = 0b0,   /* Режим работы IO пинов - открытый сток */
  OPT_IOPUSHPULL  = 0b1,   /* Режим работы IO пинов - подтяжка (по умолчанию) */
  OPT_WAKEUP250   = 0b000, /* Время пробуждения 250 ms (по умолчанию) */
  OPT_WAKEUP500   = 0b001, /* Время пробуждения 500 ms */
  OPT_WAKEUP750   = 0b010, /* Время пробуждения 750 ms */
  OPT_WAKEUP1000  = 0b011, /* Время пробуждения 1 s */
  OPT_WAKEUP1250  = 0b100, /* Время пробуждения 1.25 s */
  OPT_WAKEUP1500  = 0b101, /* Время пробуждения 1.5 s */
  OPT_WAKEUP1750  = 0b110, /* Время пробуждения 1.75 s */
  OPT_WAKEUP2000  = 0b111, /* Время пробуждения 2 s */
  OPT_FECDISABLE  = 0b0,   /* Контроль ошибок FEC выключен */
  OPT_FECENABLE   = 0b1,   /* Контроль ошибок FEC включен */
  OPT_TP33        = 0b00,  /* Мощность передатчика 33 dBm */
  OPT_TP30        = 0b01,  /* Мощность передатчика 30 dBm */
  OPT_TP27        = 0b10,  /* Мощность передатчика 27 dBm */
  OPT_TP24        = 0b11   /* Мощность передатчика 24 dBm */
} e32_option_t;

/* Результат операции */
typedef enum {
  E32_433T33D_OK       = 0,  /* Успешно */
  E32_433T33D_ERROR    = -1, /* Общая ошибка initialized */
  E32_433T33D_NOT_INIT = -2, /* Модуль не инициализирован */
} e32_433t33d_error_t;

/* Структура конфигурации модуля */
typedef struct {
  uart_port_t uart_port;
  gpio_num_t  pin_m0;
  gpio_num_t  pin_m1;
  gpio_num_t  pin_aux;
  uint8_t     attempts;

  /* Параметры модуля */
  uint8_t address_high;
  uint8_t address_low;
  uint8_t channel;
  uint8_t parity_bit;
  uint8_t uart_data_rate;
  uint8_t air_data_rate;
  uint8_t option_trans;
  uint8_t option_pullup;
  uint8_t option_wakeup;
  uint8_t option_fec;
  uint8_t option_power;

  /* Рассчитанные байты */
  uint8_t sped_byte;
  uint8_t options_byte;

  /* Информация о модуле */
  uint8_t model;
  uint8_t version;
  uint8_t features;
} e32_config_t;

/* Основная структура модуля */
typedef struct {
  e32_config_t config;
  bool         initialized;
} e32_dev_t;

/* Прототипы функций */
e32_433t33d_error_t e32_433t33d_init(e32_dev_t* dev, uart_port_t uart_port, gpio_num_t pin_m0, gpio_num_t pin_m1, gpio_num_t pin_aux);
void                e32_433t33d_set_mode(e32_dev_t* dev, e32_mode_t mode);
e32_433t33d_error_t e32_433t33d_save_parameters(e32_dev_t* dev, e32_save_t save_type);
e32_433t33d_error_t e32_433t33d_send_data(e32_dev_t* dev, const uint8_t* data, uint16_t length);
int                 e32_433t33d_receive_data(e32_dev_t* dev, uint8_t* buffer, uint16_t max_length);
bool                e32_433t33d_available(e32_dev_t* dev);
void                e32_433t33d_flush(e32_dev_t* dev);

/* Функции конфигурации */
void e32_433t33d_set_address(e32_dev_t* dev, uint8_t high, uint8_t low);
void e32_433t33d_set_channel(e32_dev_t* dev, uint8_t channel);
void e32_433t33d_set_parity(e32_dev_t* dev, e32_parity_t parity);
void e32_433t33d_set_uart_rate(e32_dev_t* dev, e32_uart_rate_t rate);
void e32_433t33d_set_air_rate(e32_dev_t* dev, e32_air_rate_t rate);
void e32_433t33d_set_tx_mode(e32_dev_t* dev, bool fixed_mode);
void e32_433t33d_set_pullup_mode(e32_dev_t* dev, bool push_pull);
void e32_433t33d_set_wakeup_time(e32_dev_t* dev, uint8_t wakeup_time);
void e32_433t33d_set_fec_mode(e32_dev_t* dev, bool fec_enabled);
void e32_433t33d_set_transmit_power(e32_dev_t* dev, uint8_t power);

/* Утилиты */
bool e32_433t33d_get_aux_state(e32_dev_t* dev);
void e32_433t33d_reset(e32_dev_t* dev);
void e32_433t33d_print_parameters(e32_dev_t* dev);

#endif
