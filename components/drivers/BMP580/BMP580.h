/* components/drivers/BMP580/BMP580.h */
#pragma once

#include <driver/i2c_master.h>
#include <esp_err.h>
#include <stdbool.h>
#include <stdint.h>

/* ********************************************************** */
/* Структура данных датчика */
typedef struct {
  int32_t  pressure_pa;  /* Давление в Паскалях */
  int16_t  temp_celsius; /* Температура в °C (десятые доли) */
  uint16_t altitude_m;   /* Высота в метрах */
  bool     data_ready;   /* Флаг готовности данных */
} bmp580_data_t;
extern bmp580_data_t bmp580_data;

/* Конфигурация датчика */
typedef struct {
  uint8_t  oversampling_pressure;    /* Передискретизация давления */
  uint8_t  oversampling_temperature; /* Передискретизация температуры */
  uint8_t  filter_coefficient;       /* Коэффициент фильтрации */
  uint16_t sea_level_pressure;       /* Давление на уровне моря (гПа) */
} bmp580_cfg_t;
extern bmp580_cfg_t bmp580_cfg;

/* Функция регистрации конфигурации */
void Init_BMP580_Config(const char* group_name);

/* ********************************************************** */
/* Чтение измерений с датчика */
esp_err_t BMP580_ReadMeasurement(bmp580_data_t* data);

/* Получение высоты над уровнем моря */
uint16_t BMP580_CalculateAltitude(int32_t pressure_pa, int32_t sea_level_pressure_pa);

/* Проверка готовности данных */
esp_err_t BMP580_GetDataReady(bool* data_ready);

/* ********************************************************** */
/* Регистрация I2C устройства */
void Register_BMP580(i2c_port_t port, const char* name, uint8_t address, uint32_t speed_hz);

/* Инициализация датчика */
void Init_BMP580(void);
