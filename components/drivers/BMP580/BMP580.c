/* components/drivers/BMP580/BMP580.c */
#include "BMP580.h"

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <math.h>
#include <string.h>

#include "common.h"
#include "config_service.h"
#include "i2c_service.h"
#include "system_console.h"


/* ********************************************************** */
/* Константы BMP580 */
#define BMP580_I2C_ADDRESS_PRIMARY   0x46
#define BMP580_I2C_ADDRESS_SECONDARY 0x47
#define BMP580_CHIP_ID               0x50

/* Регистры BMP580 */
#define BMP580_REG_CHIP_ID           0x01 /* Chip ID = 0x50 */
#define BMP580_REG_ERR               0x02 /* Error register */
#define BMP580_REG_STATUS            0x03 /* Status register */
#define BMP580_REG_PRESS_DATA_0      0x04 /* Pressure data (LSB) */
#define BMP580_REG_TEMP_DATA_0       0x07 /* Temperature data (LSB) */
#define BMP580_REG_INT_STATUS        0x0A /* Interrupt status */
#define BMP580_REG_FIFO_COUNT        0x0B /* FIFO count */
#define BMP580_REG_FIFO_DATA         0x0C /* FIFO data */
#define BMP580_REG_CMD               0x7E /* Command register */
#define BMP580_REG_CONFIG            0x1F /* Configuration register */
#define BMP580_REG_CALIBRATION       0x10 /* Calibration (21 bytes) */

/* Команды */
#define BMP580_CMD_START_NORMAL      0x03
#define BMP580_CMD_SOFT_RESET        0xB6 /* Команда магкого сброса */
#define BMP580_CMD_SET_CONFIG        0x1F /* Команда записи конфигурации */

/* Статус */
#define BMP580_STATUS_DRDY_PRESS     (1 << 4)
#define BMP580_STATUS_DRDY_TEMP      (1 << 5)

/* Калибровочные коэффициенты */
typedef struct {
  int16_t t1;
  int16_t t2;
  int8_t  t3;
  int16_t p1;
  int16_t p2;
  int8_t  p3;
  int8_t  p4;
  int16_t p5;
  int16_t p6;
  int8_t  p7;
  int8_t  p8;
  int16_t p9;
  int8_t  p10;
  int8_t  p11;
} bmp580_calib_t;

/* ********************************************************** */
/* Глобальные данные */
static i2c_master_dev_handle_t s_bmp580_handle = NULL;
static bmp580_calib_t          s_calib_data    = {0};

bmp580_data_t bmp580_data                      = {
                         .pressure_pa  = 0,
                         .temp_celsius = 0,
                         .altitude_m   = 0,
                         .data_ready   = false,
};

/* Конфигурация по умолчанию */
bmp580_cfg_t bmp580_cfg = {
    .oversampling_pressure    = 0x02, /* 4x oversampling */
    .oversampling_temperature = 0x02, /* 4x oversampling */
    .filter_coefficient       = 0x02, /* IIR filter coefficient 2 */
    .sea_level_pressure       = 1013  /* 1013 гПа */
};

/* ********************************************************** */
/* Чтение регистра */
static esp_err_t bmp580_read_reg(uint8_t reg, uint8_t* data, size_t len) {
  if(!s_bmp580_handle) return ESP_ERR_INVALID_STATE;

  SemaphoreHandle_t semaphore = xSemaphoreCreateBinary();
  if(!semaphore) return ESP_ERR_NO_MEM;

  i2c_packet_t packet = {
      .dev_handle    = s_bmp580_handle,
      .write_buffer  = &reg,
      .write_size    = 1,
      .read_buffer   = data,
      .read_size     = len,
      .timeout_ticks = pdMS_TO_TICKS(250),
      .semaphore     = semaphore,
  };

  esp_err_t ret = I2C_Device_Send(s_bmp580_handle, &packet);
  if((ret == ESP_OK) && (!xSemaphoreTake(semaphore, pdMS_TO_TICKS(500)))) { ret = ESP_ERR_TIMEOUT; }
  vSemaphoreDelete(semaphore);
  return ret;
}

/* Запись регистра */
static esp_err_t bmp580_write_reg(uint8_t reg, uint8_t data) {
  if(!s_bmp580_handle) return ESP_ERR_INVALID_STATE;

  uint8_t           buffer[2] = {reg, data};
  SemaphoreHandle_t semaphore = xSemaphoreCreateBinary();
  if(!semaphore) return ESP_ERR_NO_MEM;

  i2c_packet_t packet = {
      .dev_handle    = s_bmp580_handle,
      .write_buffer  = buffer,
      .write_size    = sizeof(buffer),
      .read_buffer   = NULL,
      .read_size     = 0,
      .timeout_ticks = pdMS_TO_TICKS(250),
      .semaphore     = semaphore,
  };

  esp_err_t ret = I2C_Device_Send(s_bmp580_handle, &packet);
  if((ret == ESP_OK) && (!xSemaphoreTake(semaphore, pdMS_TO_TICKS(500)))) { ret = ESP_ERR_TIMEOUT; }
  vSemaphoreDelete(semaphore);
  return ret;
}

/* Чтение калибровочных коэффициентов */
static esp_err_t bmp580_read_calibration(void) {
  uint8_t   calib_data[21];
  esp_err_t ret = bmp580_read_reg(BMP580_REG_CALIBRATION, calib_data, sizeof(calib_data));
  if(ret != ESP_OK) return ret;

  /* Распаковка коэффициентов */
  s_calib_data.t1  = (calib_data[1] << 8) | calib_data[0];
  s_calib_data.t2  = (calib_data[3] << 8) | calib_data[2];
  s_calib_data.t3  = calib_data[4];
  s_calib_data.p1  = (calib_data[6] << 8) | calib_data[5];
  s_calib_data.p2  = (calib_data[8] << 8) | calib_data[7];
  s_calib_data.p3  = calib_data[9];
  s_calib_data.p4  = calib_data[10];
  s_calib_data.p5  = (calib_data[12] << 8) | calib_data[11];
  s_calib_data.p6  = (calib_data[14] << 8) | calib_data[13];
  s_calib_data.p7  = calib_data[15];
  s_calib_data.p8  = calib_data[16];
  s_calib_data.p9  = (calib_data[18] << 8) | calib_data[17];
  s_calib_data.p10 = calib_data[19];
  s_calib_data.p11 = calib_data[20];

  SC_LOG_D("BMP580 Calibration", "T1: %d, T2: %d, P1: %d", s_calib_data.t1, s_calib_data.t2, s_calib_data.p1);
  return ESP_OK;
}

/* Компенсация температуры */
static int32_t bmp580_compensate_temperature(uint32_t raw_temp) {
  int32_t partial_data1 = raw_temp - (256 * (int32_t) s_calib_data.t1);
  int32_t partial_data2 = s_calib_data.t2 * partial_data1;
  int32_t partial_data3 = (partial_data1 * partial_data1);
  int32_t partial_data4 = partial_data3 * s_calib_data.t3;
  return ((partial_data2 * 262144) + partial_data4) / 4294967296;
}

/* Компенсация давления */
static int32_t bmp580_compensate_pressure(uint32_t raw_press, int32_t t_fine) {
  int32_t partial_data1 = t_fine * t_fine;
  int32_t partial_data2 = partial_data1 / 64;
  int32_t partial_data3 = (partial_data2 * t_fine) / 256;
  int32_t partial_data4 = s_calib_data.p8 * partial_data3 / 32;
  int32_t partial_data5 = s_calib_data.p7 * partial_data1 * 16;
  int32_t partial_data6 = s_calib_data.p6 * t_fine * 4194304;
  int32_t offset        = s_calib_data.p5 * 140737488355328 + partial_data4 + partial_data5 + partial_data6;

  partial_data1         = s_calib_data.p4 * partial_data3 / 32;
  partial_data2         = s_calib_data.p3 * partial_data1 * 4;
  partial_data3         = s_calib_data.p2 - 16384;
  partial_data4         = partial_data3 * t_fine * 2097152;
  int32_t sensitivity   = (s_calib_data.p1 - 16384) * 70368744177664 + partial_data1 + partial_data2 + partial_data4;

  partial_data1         = sensitivity / 16777216 * raw_press;
  partial_data2         = s_calib_data.p10 * t_fine;
  partial_data3         = partial_data2 + 65536 * s_calib_data.p9;
  partial_data4         = partial_data3 * raw_press / 8192;
  partial_data5         = partial_data4 * raw_press / 512;
  partial_data6         = (int64_t) raw_press * raw_press / 65536;
  partial_data2         = s_calib_data.p11 * partial_data6 / 128;
  partial_data3         = partial_data2 * raw_press / 512;
  partial_data4         = offset / 4 + partial_data1 + partial_data5 + partial_data3;

  return partial_data4 / 256;
}

/* Сброс датчика */
static esp_err_t bmp580_reset(void) { return bmp580_write_reg(BMP580_REG_CMD, BMP580_CMD_SOFT_RESET); }

/* ********************************************************** */
/* Проверка готовности данных */
esp_err_t BMP580_GetDataReady(bool* data_ready) {
  if(!data_ready) return ESP_ERR_INVALID_ARG;
  uint8_t   status;
  esp_err_t ret = bmp580_read_reg(BMP580_REG_STATUS, &status, 1);
  if(ret != ESP_OK) return ret;
  *data_ready = (status & (BMP580_STATUS_DRDY_PRESS | BMP580_STATUS_DRDY_TEMP)) != 0;
  return ESP_OK;
}

/* Чтение измерений */
esp_err_t BMP580_ReadMeasurement(bmp580_data_t* data) {
  if(!data) return ESP_ERR_INVALID_ARG;

  /* Чтение сырых данных */
  uint8_t   raw_data[6];
  esp_err_t ret = bmp580_read_reg(BMP580_REG_PRESS_DATA_0, raw_data, sizeof(raw_data));
  if(ret != ESP_OK) return ret;

  /* Преобразование сырых значений */
  uint32_t raw_pressure = (raw_data[2] << 16) | (raw_data[1] << 8) | raw_data[0];
  uint32_t raw_temp     = (raw_data[5] << 16) | (raw_data[4] << 8) | raw_data[3];

  /* Компенсация температуры */
  int32_t t_fine        = bmp580_compensate_temperature(raw_temp);
  data->temp_celsius    = (t_fine * 10) / 256; /* В десятые доли градуса */

  /* Компенсация давления */
  int32_t pressure_pa   = bmp580_compensate_pressure(raw_pressure, t_fine);
  data->pressure_pa     = pressure_pa;

  /* Расчет высоты */
  data->altitude_m      = BMP580_CalculateAltitude(pressure_pa, bmp580_cfg.sea_level_pressure * 100);
  data->data_ready      = true;
  return ESP_OK;
}

/* Расчет высоты */
uint16_t BMP580_CalculateAltitude(int32_t pressure_pa, int32_t sea_level_pressure_pa) {
  if(sea_level_pressure_pa == 0) return 0;
  float altitude = 44330.0 * (1.0 - pow((float) pressure_pa / sea_level_pressure_pa, 0.1903));
  return (uint16_t) altitude;
}

/* ********************************************************** */
/* Callback после чтения из NVS */
static void on_load(void) { SC_LOG_D("BMP580", "Callback on_load"); }

/* Callback после сохрания в NVS */
static void on_save(void) { SC_LOG_D("BMP580", "Callback on_save"); }

/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) { SC_LOG_D("Reset Config", "Group BMP580"); }

/* Записи NVS */
static nvs_entry_t bmp580_entries[] = {
    {NULL, NULL, 0, 0, false, NULL},
};

/* Функция регистрации конфигурации */
void Init_BMP580_Config(const char* group_name) {
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = bmp580_entries,
      .on_load        = on_load,
      .on_save        = on_save,
      .on_missing     = Reset_Config,
      .config_getter  = NULL,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err == ESP_OK) {
    err = Config_Load_NVS(group_name);
    if(err != ESP_OK) SC_LOG_E("%s Config", "Load Failed, Code: %s", group_name, esp_err_to_name(err));
  }
}

/* ********************************************************** */
/* Регистрация устройства */
void Register_BMP580(i2c_port_t port, const char* name, uint8_t address, uint32_t speed_hz) {
  s_bmp580_handle = I2C_Register_Device(port, name, address, speed_hz);
  if(!s_bmp580_handle) Fatal_Error("BMP580 Register", "Failed I2C Registration");
  vTaskDelay(pdMS_TO_TICKS(10));
}

/* Задача измерения */
static void bmp580_task(void* pvParameters) {
  uint8_t  buffer[6];
  int8_t   ret;
  int32_t  raw_temp;
  uint32_t raw_press;

  while(1) {
    ret = bmp580_read_reg(0x1D, buffer, sizeof(buffer));
    if(ret != 0) {
      SC_LOG_E("BMP580 Task", "Read Failed: %s", esp_err_to_name(ret));
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }

    /* Температура: 24 бита, знаковое, LSB = 1/65536 °C */
    raw_temp                 = ((int32_t) buffer[2] << 16) | ((int32_t) buffer[1] << 8) | buffer[0];
    /* Давление: 24 бита беззнаковое, LSB ≈ 1/6400 Па */
    raw_press                = ((uint32_t) buffer[5] << 16) | ((uint32_t) buffer[4] << 8) | buffer[3];

    /* Температура: raw / 65536.0 °C */
    float temperature_c      = (float) raw_temp / 65536.0f;
    bmp580_data.temp_celsius = (int16_t) (temperature_c * 10.0f);

    /* Давление: raw / 6400.0 Па, затем в гПа (гектопаскали) */
    float pressure_pa        = (float) raw_press / 6400.0f;
    bmp580_data.pressure_pa  = (int32_t) pressure_pa;

    bmp580_data.altitude_m   = BMP580_CalculateAltitude(bmp580_data.pressure_pa, bmp580_cfg.sea_level_pressure);
    bmp580_data.data_ready   = true;

    SC_LOG_I("BMP580 Measurement", "T: %.2f°C, P: %d Pa, Altitude: %d m", temperature_c, bmp580_data.pressure_pa, bmp580_data.altitude_m);

    vTaskDelay(pdMS_TO_TICKS(10000));
  }

  SC_LOG_E("BMP580 Task", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация датчика */
void Init_BMP580(void) {
  if(!s_bmp580_handle) Fatal_Error("Init BMP580", "Device Not Registered");

  /* Мягкий сброс */
  esp_err_t ret = bmp580_reset();
  if(ret != ESP_OK) Fatal_Error("Init BMP580", "Invalid Soft Reset");
  // vTaskDelay(pdMS_TO_TICKS(10));

  /* Проверка ID чипа */
  uint8_t chip_id;
  ret = bmp580_read_reg(BMP580_REG_CHIP_ID, &chip_id, 1);
  if(ret != ESP_OK) Fatal_Error("Init BMP580", "Invalid Read Chip ID");
  if(chip_id != BMP580_CHIP_ID) Fatal_Error("Init BMP580", "Invalid Chip ID");

  /* OSR: давление 16×, температура 2×, press_en = 1 */
  uint8_t osr = (1 << 6) | (4 << 3) | 1;  // 4 = 16x oversampling, 1 = 2x
  ret         = bmp580_write_reg(0x36, osr);
  if(ret != ESP_OK) Fatal_Error("Init BMP580", "OSR Failed");

  /* ODR 50 Гц + нормальный режим + deep standby disable */
  uint8_t odr = (1 << 7) | (0x0F << 2) | 0x01;  // 0x0F = 50Hz
  ret         = bmp580_write_reg(0x37, odr);
  if(ret != ESP_OK) Fatal_Error("Init BMP580", "ODR Failed");

  /* IIR фильтр = 1 для обоих каналов */
  uint8_t iir = (1 << 3) | 1;
  ret         = bmp580_write_reg(0x31, iir);
  if(ret != ESP_OK) Fatal_Error("Init BMP580", "IIR Failed");

  /* После IIR-фильтра + принудительный сброс IIR при форсированном режиме */
  uint8_t dsp = (1 << 6) | (1 << 4) | (1 << 5) | (1 << 3) | (1 << 2);
  ret         = bmp580_write_reg(0x30, dsp);
  if(ret != ESP_OK) Fatal_Error("Init BMP580", "DSP Failed");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* Создаем задачу опроса датчика */
  if(xTaskCreate(bmp580_task, "bmp580_task", 2048, NULL, 10, NULL) != pdPASS) Fatal_Error("Init BMP580", "Failed Creation Task");
  SC_LOG_D("Init BMP580", "");
}
