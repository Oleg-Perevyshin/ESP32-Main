/* components/drivers/SCD41/SCD41.h */
#include "SCD41.h"

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <string.h>

#include "common.h"
#include "config_service.h"
#include "i2c_service.h"
#include "system_console.h"


/* ********************************************************** */
/* Константы SCD41 */
#define SCD41_I2C_ADDRESS                    0x62

/* Основные команды SCD41 */
#define SCD41_CMD_START_PERIODIC_MEASUREMENT 0x21B1
#define SCD41_CMD_STOP_PERIODIC_MEASUREMENT  0x3F86
#define SCD41_CMD_READ_MEASUREMENT           0xEC05
#define SCD41_CMD_GET_DATA_READY             0xE4B8

#define SCD41_CMD_SET_TEMPERATURE_OFFSET     0x241D
#define SCD41_CMD_SET_ALTITUDE_COMPENSATION  0x2427
#define SCD41_CMD_SET_AUTO_CALIBRATION       0x2416
#define SCD41_CMD_PERFORM_FORCED_CALIBRATION 0x362F
#define SCD41_CMD_PERFORM_FACTORY_RESET      0x3632

#define SCD41_CMD_GET_SERIAL_NUMBER          0x3682
#define SCD41_CMD_PERSIST_SETTINGS           0x3615
#define SCD41_CMD_GET_FEATURES               0x202F

#define SCD41_CMD_WAKE_UP                    0x36F6
#define SCD41_CMD_POWER_DOWN                 0x36E0

/* Тайминги (мс) */
#define SCD41_POWERUP_DELAY_MS               1000
#define SCD41_MEASUREMENT_DELAY_MS           5000
#define SCD41_FACTORY_RESET_DELAY_MS         1200

/* ********************************************************** */
/* Глобальный хендл устройства */
static i2c_master_dev_handle_t s_scd41_handle = NULL;

/* Обект с результатами измерений */
scd41_measurement_t scd41_data                = {0};

/* Конфигурация по умолчанию */
scd41_cfg_t scd41_cfg                         = {
                            .altitude_compensation = 0,
                            .temperature_offset    = 0,
                            .auto_calibration      = true,
};

/* ********************************************************** */
/* Расчет CRC8 */
static uint8_t scd41_crc8(const uint8_t* data, size_t count) {
  uint8_t crc = 0xFF;
  for(size_t i = 0; i < count; i++) {
    crc ^= data[i];
    for(uint8_t bit = 8; bit > 0; --bit) {
      if(crc & 0x80) crc = (crc << 1) ^ 0x31;
      else crc = (crc << 1);
    }
  }
  return crc;
}

/* Отправка команды без параметров */
static esp_err_t scd41_send_command(uint16_t command) {
  if(!s_scd41_handle) return ESP_ERR_INVALID_STATE;
  uint8_t           cmd_buffer[2] = {(uint8_t) (command >> 8), (uint8_t) (command & 0xFF)};
  SemaphoreHandle_t semaphore     = xSemaphoreCreateBinary();
  if(!semaphore) return ESP_ERR_NO_MEM;
  i2c_packet_t packet = {
      .dev_handle    = s_scd41_handle,
      .write_buffer  = cmd_buffer,
      .write_size    = sizeof(cmd_buffer),
      .read_buffer   = NULL,
      .read_size     = 0,
      .timeout_ticks = pdMS_TO_TICKS(250),
      .semaphore     = semaphore,
  };
  esp_err_t ret = I2C_Device_Send(s_scd41_handle, &packet);
  if((ret == ESP_OK) && (!xSemaphoreTake(semaphore, pdMS_TO_TICKS(1000)))) { ret = ESP_ERR_TIMEOUT; }
  vSemaphoreDelete(semaphore);
  return ret;
}

/* Отправка команды с 16-битным параметром */
static esp_err_t scd41_send_command_with_param(uint16_t command, uint16_t parameter) {
  if(!s_scd41_handle) return ESP_ERR_INVALID_STATE;
  uint8_t cmd_buffer[5]       = {(uint8_t) (command >> 8), (uint8_t) (command & 0xFF), (uint8_t) (parameter >> 8), (uint8_t) (parameter & 0xFF), 0};
  cmd_buffer[4]               = scd41_crc8(cmd_buffer + 2, 2);
  SemaphoreHandle_t semaphore = xSemaphoreCreateBinary();
  if(!semaphore) return ESP_ERR_NO_MEM;
  i2c_packet_t packet = {
      .dev_handle    = s_scd41_handle,
      .write_buffer  = cmd_buffer,
      .write_size    = sizeof(cmd_buffer),
      .read_buffer   = NULL,
      .read_size     = 0,
      .timeout_ticks = pdMS_TO_TICKS(250),
      .semaphore     = semaphore,
  };
  esp_err_t ret = I2C_Device_Send(s_scd41_handle, &packet);
  if((ret == ESP_OK) && (!xSemaphoreTake(semaphore, pdMS_TO_TICKS(1000)))) { ret = ESP_ERR_TIMEOUT; }
  vSemaphoreDelete(semaphore);
  return ret;
}

/* Чтение данных с проверкой CRC */
static esp_err_t scd41_read_data(uint16_t* data, size_t words) {
  if(!s_scd41_handle || !data) return ESP_ERR_INVALID_ARG;
  size_t   response_bytes  = words * 3;
  uint8_t* response_buffer = malloc(response_bytes);
  if(!response_buffer) return ESP_ERR_NO_MEM;
  SemaphoreHandle_t semaphore = xSemaphoreCreateBinary();
  if(!semaphore) {
    free(response_buffer);
    return ESP_ERR_NO_MEM;
  }
  i2c_packet_t packet = {
      .dev_handle    = s_scd41_handle,
      .write_buffer  = NULL,
      .write_size    = 0,
      .read_buffer   = response_buffer,
      .read_size     = response_bytes,
      .timeout_ticks = pdMS_TO_TICKS(1000),
      .semaphore     = semaphore,
  };
  esp_err_t ret = I2C_Device_Send(s_scd41_handle, &packet);
  if(ret == ESP_OK) {
    if(!xSemaphoreTake(semaphore, pdMS_TO_TICKS(1500))) {
      ret = ESP_ERR_TIMEOUT;
    } else {
      /* Проверка CRC и распаковка данных */
      for(size_t i = 0; i < words; i++) {
        size_t  offset        = i * 3;
        uint8_t msb           = response_buffer[offset];
        uint8_t lsb           = response_buffer[offset + 1];
        uint8_t crc           = response_buffer[offset + 2];
        uint8_t check_data[2] = {msb, lsb};
        if(scd41_crc8(check_data, 2) != crc) {
          SC_LOG_E("SCD41 Read", "CRC Error at word %d: %02X%02X|%02X", i, msb, lsb, crc);
          ret = ESP_ERR_INVALID_CRC;
          break;
        }
        data[i] = (msb << 8) | lsb;
      }
    }
  }
  vSemaphoreDelete(semaphore);
  free(response_buffer);
  return ret;
}


/* ********************************************************** */
/* Начать периодические измерения */
esp_err_t SCD41_StartPeriodicMeasurement(void) {
  esp_err_t ret = scd41_send_command(SCD41_CMD_START_PERIODIC_MEASUREMENT);
  if(ret == ESP_OK) vTaskDelay(pdMS_TO_TICKS(100));
  return ret;
}

/* Остановить периодические измерения */
esp_err_t SCD41_StopPeriodicMeasurement(void) { return scd41_send_command(SCD41_CMD_STOP_PERIODIC_MEASUREMENT); }

/* Проверить готовность данных */
esp_err_t SCD41_GetDataReady(bool* data_ready) {
  if(!data_ready) return ESP_ERR_INVALID_ARG;
  esp_err_t ret = scd41_send_command(SCD41_CMD_GET_DATA_READY);
  if(ret != ESP_OK) return ret;
  vTaskDelay(pdMS_TO_TICKS(10));
  uint16_t response;
  ret = scd41_read_data(&response, 1);
  if(ret == ESP_OK) *data_ready = (response & 0x7FF) != 0;
  return ret;
}

/* Прочитать результаты измерения */
esp_err_t SCD41_ReadMeasurement(scd41_measurement_t* measurement) {
  if(!measurement) return ESP_ERR_INVALID_ARG;
  esp_err_t ret = scd41_send_command(SCD41_CMD_READ_MEASUREMENT);
  if(ret != ESP_OK) return ret;
  vTaskDelay(pdMS_TO_TICKS(10));

  uint16_t raw_data[3];
  ret = scd41_read_data(raw_data, 3);
  if(ret == ESP_OK) {
    /* CO2 (прямое значение) */
    measurement->co2_ppm      = raw_data[0];

    /* Температура: T = -45 + 175 * raw / 65535 (конвертируем в десятые доли градуса) */
    int32_t temp_calc         = -450 + ((int32_t) raw_data[1] * 1750L) / 65535;
    measurement->temp_celsius = (int16_t) temp_calc;


    /* Влажность: RH = 100 * raw / 65535 (конвертируем в десятые доли процента) */
    uint32_t rh_calc          = ((uint32_t) raw_data[2] * 1000UL) / 65535UL;
    if(rh_calc > 1000) rh_calc = 1000;
    measurement->hum_percent = (uint16_t) rh_calc;
  }
  return ret;
}

/* Установить смещение температуры (в сотых °C) */
esp_err_t SCD41_SetTemperatureOffset(uint16_t offset) {
  scd41_cfg.temperature_offset = offset;
  return scd41_send_command_with_param(SCD41_CMD_SET_TEMPERATURE_OFFSET, offset);
}

/* Установить компенсацию высоты (в метрах) */
esp_err_t SCD41_SetAltitudeCompensation(uint16_t altitude) {
  scd41_cfg.altitude_compensation = altitude;
  return scd41_send_command_with_param(SCD41_CMD_SET_ALTITUDE_COMPENSATION, altitude);
}

/* Включить/выключить авто-калибровку */
esp_err_t SCD41_SetAutoCalibration(bool enable) {
  scd41_cfg.auto_calibration = enable;
  uint16_t param             = enable ? 1 : 0;
  return scd41_send_command_with_param(SCD41_CMD_SET_AUTO_CALIBRATION, param);
}

/* Получить серийный номер */
esp_err_t SCD41_GetSerialNumber(uint16_t* serial) {
  if(!serial) return ESP_ERR_INVALID_ARG;
  esp_err_t ret = scd41_send_command(SCD41_CMD_GET_SERIAL_NUMBER);
  if(ret != ESP_OK) return ret;
  vTaskDelay(pdMS_TO_TICKS(10));
  uint16_t serial_data[3];
  ret = scd41_read_data(serial_data, 3);
  if(ret == ESP_OK) {
    serial[0] = serial_data[0];
    serial[1] = serial_data[1];
    serial[2] = serial_data[2];
  }
  return ret;
}

/* Разбудить датчик из sleep mode */
esp_err_t SCD41_WakeUp(void) {
  esp_err_t ret = scd41_send_command(SCD41_CMD_WAKE_UP);
  if(ret == ESP_OK) vTaskDelay(pdMS_TO_TICKS(20));
  return ret;
}

/* Перевести в режим пониженного энергопотребления */
esp_err_t SCD41_PowerDown(void) { return scd41_send_command(SCD41_CMD_POWER_DOWN); }

/* ********************************************************** */
/* Callback после чтения из NVS */
static void on_load(void) { SC_LOG_D("mcp2518fd", "Callback on_load"); }

/* Callback после сохрания в NVS */
static void on_save(void) { SC_LOG_D("mcp2518fd", "Callback on_save"); }

/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) { SC_LOG_D("Reset Config", "Group mcp2518fd"); }

/* Записи NVS */
static nvs_entry_t scd41_entries[] = {
    {NULL, NULL, 0, 0, true, NULL},
};

/* Функция регистрации конфигурации */
void Init_SCD41_Config(const char* group_name) {
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = scd41_entries,
      .on_load        = on_load,
      .on_save        = on_save,
      .on_missing     = Reset_Config,
      .config_getter  = NULL,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err == ESP_OK) {
    err = Config_Load_NVS(group_name); /* Загружаем конфигурации SCD41 из NVS */
    if(err != ESP_OK) SC_LOG_E("%s Config", "Load Failed, Code: %s", group_name, esp_err_to_name(err));
  }
}

/* ********************************************************** */
/* Регистрация устройства */
void Register_SCD41(i2c_port_t port, const char* name, uint8_t address, uint32_t speed_hz) {
  s_scd41_handle = I2C_Register_Device(port, name, address, speed_hz);
  if(!s_scd41_handle) Fatal_Error("SCD41 Register", "Failed I2C Registration");
  vTaskDelay(pdMS_TO_TICKS(SCD41_POWERUP_DELAY_MS));

  /* Проверка подключения через чтение серийного номера */
  uint16_t  serial[3];
  esp_err_t ret = SCD41_GetSerialNumber(serial);
  if(ret != ESP_OK) {
    s_scd41_handle = NULL;
    Fatal_Error("SCD41 Register", "No response from sensor");
  }
  if(serial[0] == 0 && serial[1] == 0 && serial[2] == 0) {
    s_scd41_handle = NULL;
    Fatal_Error("SCD41 Register", "Invalid Serial Number");
  }
  SC_LOG_I("SCD41 Register", "Serial Number: %04X-%04X-%04X", serial[0], serial[1], serial[2]);
}

/* ********************************************************** */
/* Задача измерения качества воздуха */
static void scd41_task(void* pvParameters) {
  while(1) {
    bool      data_ready = false;
    esp_err_t ret        = SCD41_GetDataReady(&data_ready);
    if(ret == ESP_OK && data_ready) {
      ret = SCD41_ReadMeasurement(&scd41_data);
      if(ret == ESP_OK) {
        if(scd41_data.co2_ppm > 10000) SC_LOG_W("SCD41 Task", "Suspicious CO2: %u ppm", scd41_data.co2_ppm);
        if(scd41_data.temp_celsius < -4500 || scd41_data.temp_celsius > 13000) SC_LOG_W("SCD41 Task", "Invalid Temperature");
        if(scd41_data.hum_percent > 10000) SC_LOG_W("SCD41 Task", "Invalid Humidity");

        SC_LOG_D("SCD41 Data", "CO2: %u ppm, T: %d.%01d°C, RH: %u.%01u%%", scd41_data.co2_ppm, scd41_data.temp_celsius / 10, /* целая часть */
                 abs(scd41_data.temp_celsius % 10),                                                                          /* десятая часть */
                 scd41_data.hum_percent / 10,                                                                                /* целая часть */
                 scd41_data.hum_percent % 10);                                                                               /* десятая часть */

      } else SC_LOG_E("SCD41 Task", "Read Failed: %s", esp_err_to_name(ret));
    } else if(ret != ESP_OK) SC_LOG_E("SCD41 Task", "DataReady Check Failed: %s", esp_err_to_name(ret));
    vTaskDelay(pdMS_TO_TICKS(10000));
  }

  SC_LOG_E("SCD41 Task", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация датчика */
void Init_SCD41(void) {
  if(!s_scd41_handle) Fatal_Error("Init SCD41", "Device Not Registered");

  esp_err_t ret;
  // ret = SCD41_SetTemperatureOffset(scd41_cfg.temperature_offset);
  // if(ret != ESP_OK) SC_LOG_W("Init SCD41", "Failed Set Temperature Offset");
  // vTaskDelay(pdMS_TO_TICKS(100));
  // ret = SCD41_SetAltitudeCompensation(scd41_cfg.altitude_compensation);
  // if(ret != ESP_OK) SC_LOG_W("Init SCD41", "Failed Set Altitude Compensation");
  vTaskDelay(pdMS_TO_TICKS(100));
  ret = SCD41_SetAutoCalibration(scd41_cfg.auto_calibration);
  if(ret != ESP_OK) SC_LOG_W("Init SCD41", "Failed Set Auto-Calibration");


  /* Начать измерения */
  vTaskDelay(pdMS_TO_TICKS(5000));
  ret = SCD41_StartPeriodicMeasurement();
  if(ret != ESP_OK) Fatal_Error("Init SCD41", "Failed to start measurements");

  /* Создаем задачу опроса датчика */
  if(xTaskCreate(scd41_task, "SCD41 Task", 2048, NULL, 10, NULL) != pdPASS) Fatal_Error("Init SCD41", "Failed Creation Task");
  SC_LOG_D("Init SCD41", "");
}
