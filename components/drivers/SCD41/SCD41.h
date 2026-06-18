/* components/drivers/SCD41/SCD41.h */
#pragma once

#include <driver/i2c_master.h>
#include <esp_err.h>
#include <stdint.h>


/* ********************************************************** */
/* Результат измерения SCD41 */
typedef struct {
  uint16_t co2_ppm;      /* CO2 концентрация в ppm */
  int16_t  temp_celsius; /* Температура в °C (десятые доли) */
  uint16_t hum_percent;  /* Влажность в % (десятые доли) */
  bool     data_ready;   /* Флаг готовности данных */
} scd41_measurement_t;
extern scd41_measurement_t scd41_data;

/* Конфигурация SCD41 */
typedef struct {
  uint16_t altitude_compensation; /* Компенсация высоты в метрах */
  uint16_t temperature_offset;    /* Смещение температуры (десятые °C) */
  bool     auto_calibration;      /* Автоматическая калибровка */
} scd41_cfg_t;
extern scd41_cfg_t scd41_cfg;

/* ********************************************************** */
/* Основные команды SCD41 */
esp_err_t SCD41_StartPeriodicMeasurement(void);
esp_err_t SCD41_StopPeriodicMeasurement(void);
esp_err_t SCD41_ReadMeasurement(scd41_measurement_t* measurement);
esp_err_t SCD41_GetDataReady(bool* data_ready);

esp_err_t SCD41_SetTemperatureOffset(uint16_t offset);
esp_err_t SCD41_SetAltitudeCompensation(uint16_t altitude);
esp_err_t SCD41_SetAutoCalibration(bool enable);

/* Серийный номер и информация */
esp_err_t SCD41_GetSerialNumber(uint16_t* serial);

/* Режимы низкого энергопотребления */
esp_err_t SCD41_WakeUp(void);
esp_err_t SCD41_PowerDown(void);

/* ********************************************************** */
/* Функция регистрации конфигурации */
void Init_SCD41_Config(const char* group_name);

/* ********************************************************** */
/* Регистрация I2C устройства */
void Register_SCD41(i2c_port_t port, const char* name, uint8_t address, uint32_t speed_hz);

/* Инициализация датчика */
void Init_SCD41(void);
