/* components/drivers/SGP41/SGP41.h */
#pragma once

#include <driver/i2c_master.h>
#include <esp_err.h>
#include <stdint.h>


/* ********************************************************** */
/* Структура данных датчика */
typedef struct {
  uint16_t voc_index;       /* 0-500 */
  uint16_t nox_index;       /* 0-500 */
  uint16_t voc_raw;         /* 0x0000-0x7FFF */
  uint16_t nox_raw;         /* 0x0000-0x7FFF */
  char     voc_quality[12]; /* "Excellent".."Very Poor" */
  char     nox_quality[12];
} sgp41_data_t;
extern sgp41_data_t sgp41_data;

/* Функция регистрации конфигурации */
void Init_SGP41_Config(const char* group_name);

/* ********************************************************** */
/**
 * @brief Измерение сырых значений VOC и NOx с опциональной компенсацией влажности и температуры
 *
 * @param relative_hum_percent Указатель на относительную влажность в процентах (0-100), если NULL — используется значение по умолчанию 50%
 * @param temp_celsius       Указатель на температуру в градусах Цельсия (-45...130), если NULL — используется значение по умолчанию 25°C
 * @param voc_raw                   Указатель для записи сырого значения VOC
 * @param nox_raw                   Указатель для записи сырого значения NOx
 *
 * @return esp_err_t ESP_OK при успехе, код ошибки ESP-IDF при неудаче.
 */
esp_err_t SGP41_MeasureRaw(uint16_t* relative_hum_percent, int16_t* temp_celsius, uint16_t* voc_raw, uint16_t* nox_raw);

/*
 * Выполнение кондиционирования датчика (50% RH, 25°C)
 *
 * Включает нагрев на 10 секунд для активации датчика
 * После завершения датчик переходит в рабочий режим с пониженным нагревом
 * Для полного выключения использовать отдельную команду TURN_HEATER_OFF
 */
esp_err_t SGP41_ExecuteConditioning(uint16_t* sraw_voc);

/* Полное выключение нагревателя */
esp_err_t SGP41_TurnHeaterOff(void);

/* ********************************************************** */
/* Регистрация I2C устройства */
void Register_SGP41(i2c_port_t port, const char* name, uint8_t address, uint32_t speed_hz);

/* Инициализация датчика */
void Init_SGP41(void);
