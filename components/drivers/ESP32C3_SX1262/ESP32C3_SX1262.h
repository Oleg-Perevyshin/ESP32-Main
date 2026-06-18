/* components/drivers/ESP32C3_SX1262/ESP32C3_SX1262.h */
#pragma once
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <stdbool.h>
#include <stdint.h>

#include "ESP32C3_SX1262_Regs.h"


/* ********************************************************** */
/* Режимы работы LoRa */
typedef enum {
  LORA_DISABLED_MODE_TASK = 0, /* Модуль выключен */
  LORA_NORMAL_MODE_TASK   = 1, /* Стандартный режим работы */
  LORA_SERVICE_MODE_TASK  = 2, /* Режим для настройки и сервиса */
  LORA_UPDATE_MODE_TASK   = 3, /* Режим обновления прошивки */
  LORA_CAPTURE_MODE_TASK  = 4, /* Режим захвата */
} lora_task_t;

/* ********************************************************** */
/* Системная структура настроек модуля */
typedef struct {
  uint8_t  Mode; /* Режим работы модуля LoRa */
  uint16_t FRQ;  /* LoRa частота (470..520) */
  uint8_t  TxP;  /* LoRa мощность передатчика (0..22dBm) */
  uint8_t  BW;   /* LoRa Ширина канала (0..6) */
  uint8_t  SF;   /* LoRa фактор распространения (5..12) */

  /* Буферы сообщений */
  uint8_t RxBuffer[255]; /* Буфер для принятых данных */
  uint8_t RxLength;      /* Длина принятых данных */
  uint8_t TxBuffer[255]; /* Буфер для отправки (из бизнес логики) */
  uint8_t TxLength;      /* Длина данных для отправки */
  bool    TxPending;     /* true - есть данные для отправки */
  bool    txActive;      /* true - передатчик занят */
} lora_cfg_t;
extern lora_cfg_t lora_cfg;

/* ********************************************************** */
/* Регистрация драйвера на шине SPI */
void Register_ESP32C3_SX1262_SPI(spi_host_device_t host_id, gpio_num_t cs_pin, gpio_num_t rst_pin, gpio_num_t busy_pin);

/* Функция регистрации конфигурации */
void Init_ESP32C3_SX1262_Config(const char* group_name);

/* API для бизнес логики */
uint8_t LoRa_Rx_Data(uint8_t* buffer, uint8_t max_len);

/* Асинхронная отправка через очередь */
esp_err_t LoRa_Tx_Data(uint8_t* data, uint8_t len);

/* Статус пакета */
void GetPacketStatus(int8_t* rssiPacket, int8_t* snrPacket);
