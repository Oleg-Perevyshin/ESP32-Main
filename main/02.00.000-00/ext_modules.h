/* main/02.00.000-00/ext_modules.h */
#pragma once
#include <stdint.h>


/* ********************************************************** */
/* Информация о модуле LoRa */
typedef struct {
  char     ModuleSN[33];   /* Серийный номер */
  char     ModuleName[17]; /* Имя устройства */
  uint32_t ModuleFW;       /* Версия прошивки */
} lora_module_info_t;

typedef struct {
  uint8_t ModuleBusID;        /* ID удаленного модуля (CRC8 от серийного модуля) */

  uint8_t  ModuleMode;        /* Режим работы модуля */
  uint8_t  SingleInterval;    /* Время сна между итерациями измерения */
  uint8_t  TelemetryInterval; /* Интервал передачи телеметрии */
  uint16_t MagneticThreshold; /* Порог индукции магнитного поля (0...800) */
  uint16_t Frequency;         /* Частота (470..520 MHz) */
  uint8_t  TxPower;           /* Мощность передатчика (0..22dBm) */
  uint8_t  Bandwidth;         /* Ширина канала (0..6) */
  uint8_t  SpreadingFactor;   /* Спред фактор (5..12) */
} lora_module_config_t;

/* Структура данных привода */
typedef struct __attribute__((packed)) {
  lora_module_info_t   module_info;
  uint8_t              mode;     /* Режим работы */
  lora_module_config_t lora_cfg; /* Настройки удаленного модуля LoRa */

  char     DevSN[41];            /* Серийный номер датчика */
  uint8_t  DevBusID;             /* ID модуля на шинах (CAN, LoRa...) */
  char     DevName[16];          /* Имя устройства */
  uint32_t DevFW;                /* Версия прошивки */

  uint16_t FRQ;                  /* Частота */
  uint8_t  TxP;                  /* Мощность */
  uint8_t  BW;                   /* Ширина кагала */
  uint8_t  SF;                   /* Спред фактор */

  uint16_t SI;                   /* Квант времени */
  uint8_t  TI;                   /* Время между данными передачи телеметрии */
  uint16_t MT;                   /* Порог магнитного поля для срабатывания */
} lora_sensor_t;



/* Структура данных IMU */
typedef struct __attribute__((packed)) {
  int16_t rssi; /* Уровень сигнала */
  uint8_t bv;   /* Напряжение батареи */
  float   mf;   /* Уровень магнитного поля */
  int8_t  temp; /* Температура */
} lora_telemetry_t;

/* ********************************************************** */
/* Структура переменных для внешних модулей */
typedef struct {
  lora_sensor_t s1;
  lora_sensor_t s2;
} ext_mod_cfg_t;
extern ext_mod_cfg_t ext_mod_cfg;

/* ********************************************************** */
/* Инициализация внешних модулей */
void Init_Ext_Modules(const char* group_name);
