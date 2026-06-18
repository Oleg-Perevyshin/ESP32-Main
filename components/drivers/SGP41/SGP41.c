/* components/drivers/SGP41/SGP41.h */
#include "SGP41.h"

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <string.h>

#include "SCD41.h"
#include "common.h"
#include "config_service.h"
#include "i2c_service.h"
#include "system_console.h"


/* ********************************************************** */
/* Константы SGP41 */
#define SGP41_I2C_ADDRESS             0x59
#define SGP41_CMD_MEASURE_RAW_SIGNALS 0x2612 /* Команда для измерений */
#define SGP41_CMD_GET_SERIAL          0x3682
#define SGP41_CMD_TURN_HEATER_OFF     0x3615

sgp41_data_t sgp41_data = {0};

/* Внутренняя структура для baseline (требуется по алгоритму Sensirion) */
typedef struct {
  int32_t  voc_baseline;
  int32_t  nox_baseline;
  uint32_t last_update_ms;
  bool     initialized;
} sgp41_algorithm_state_t;
static sgp41_algorithm_state_t s_algorithm_state = {0};

/* ********************************************************** */
/* Глобальный хендл устройства */
static i2c_master_dev_handle_t s_sgp41_handle    = NULL;

/* Статические буфера для команд и ответов */
static uint8_t s_command_buffer[8];  /* 2 байта команды + 2 параметра * 3 = 8 */
static uint8_t s_response_buffer[9]; /* 3 слова * 3 = 9 */

/* Расчет CRC8 */
static uint8_t sgp41_crc8(const uint8_t* data, size_t count) {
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

/* Отправка команды */
static esp_err_t sgp41_send_command(uint16_t command, const uint16_t* params, size_t param_cnt) {
  if(!s_sgp41_handle) return ESP_ERR_INVALID_STATE;
  size_t buffer_size = 2 + (param_cnt * 3);
  if(buffer_size > sizeof(s_command_buffer)) return ESP_ERR_INVALID_SIZE;
  s_command_buffer[0] = (command >> 8) & 0xFF;
  s_command_buffer[1] = command & 0xFF;
  for(size_t i = 0; i < param_cnt; i++) {
    size_t offset                = 2 + (i * 3);
    s_command_buffer[offset]     = (params[i] >> 8) & 0xFF;
    s_command_buffer[offset + 1] = params[i] & 0xFF;
    s_command_buffer[offset + 2] = sgp41_crc8(s_command_buffer + offset, 2);
  }
  SemaphoreHandle_t semaphore = xSemaphoreCreateBinary();
  if(!semaphore) return ESP_ERR_NO_MEM;
  i2c_packet_t packet = {
      .dev_handle    = s_sgp41_handle,
      .write_buffer  = s_command_buffer,
      .write_size    = buffer_size,
      .read_buffer   = NULL,
      .read_size     = 0,
      .timeout_ticks = pdMS_TO_TICKS(250),
      .semaphore     = semaphore,
  };
  esp_err_t ret = I2C_Device_Send(s_sgp41_handle, &packet);
  if((ret == ESP_OK) && (!xSemaphoreTake(semaphore, pdMS_TO_TICKS(1500)))) { ret = ESP_ERR_TIMEOUT; }
  vSemaphoreDelete(semaphore);
  return ret;
}

/* Чтение ответа */
static esp_err_t sgp41_read_response(uint16_t* data, size_t words, TickType_t timeout_ms) {
  if(!s_sgp41_handle || !data) return ESP_ERR_INVALID_ARG;
  size_t response_bytes = words * 3;
  if(response_bytes > sizeof(s_response_buffer)) return ESP_ERR_INVALID_SIZE;
  SemaphoreHandle_t semaphore = xSemaphoreCreateBinary();
  if(!semaphore) return ESP_ERR_NO_MEM;
  i2c_packet_t packet = {
      .dev_handle    = s_sgp41_handle,
      .write_buffer  = NULL,
      .write_size    = 0,
      .read_buffer   = s_response_buffer,
      .read_size     = response_bytes,
      .timeout_ticks = pdMS_TO_TICKS(timeout_ms),
      .semaphore     = semaphore,
  };
  esp_err_t ret = I2C_Device_Send(s_sgp41_handle, &packet);
  if(ret == ESP_OK) {
    if(!xSemaphoreTake(semaphore, pdMS_TO_TICKS(timeout_ms + 500))) {
      ret = ESP_ERR_TIMEOUT;
    } else {
      /* Проверка CRC и распаковка */
      for(size_t i = 0; i < words; i++) {
        size_t  offset        = i * 3;
        uint8_t msb           = s_response_buffer[offset];
        uint8_t lsb           = s_response_buffer[offset + 1];
        uint8_t crc           = s_response_buffer[offset + 2];
        uint8_t check_data[2] = {msb, lsb};
        if(sgp41_crc8(check_data, 2) != crc) {
          SC_LOG_E("SGP41 Read", "CRC Error: %02X%02X|%02X", msb, lsb, crc);
          ret = ESP_ERR_INVALID_CRC;
          break;
        }
        data[i] = (msb << 8) | lsb;
      }
    }
  }
  vSemaphoreDelete(semaphore);
  return ret;
}

/* Конверсия (RH [ticks] = (RH [%] × 65535) / 100) */
static uint16_t sgp41_convert_rh(uint16_t rh_percent) {
  if(rh_percent > 100) rh_percent = 100;
  return (rh_percent * 65535U) / 100U;
}

/* Конверсия (T [ticks] = ((T [°C] + 45) × 65535) / 175) */
static uint16_t sgp41_convert_t(int16_t temp_celsius) {
  if(temp_celsius < -45) temp_celsius = -45;
  if(temp_celsius > 130) temp_celsius = 130;
  uint32_t temp_shifted = (uint32_t) (temp_celsius + 45);
  return (uint16_t) ((temp_shifted * 65535UL) / 175UL);
}


/* ********************************************************** */
/* Измерение значений с учетом влажности и температуры  */
esp_err_t SGP41_MeasureRaw(uint16_t* relative_hum_percent, int16_t* temp_celsius, uint16_t* voc_raw, uint16_t* nox_raw) {
  /* Проверка обязательных параметров */
  if(!s_sgp41_handle || !voc_raw || !nox_raw) { return ESP_ERR_INVALID_ARG; }

  /* Обработка влажности и температуры: если указатель NULL — используем 50% и 25°C */
  uint16_t rh_value;
  int16_t  temp_value;
  if(relative_hum_percent != NULL) rh_value = *relative_hum_percent;
  else rh_value = 50;
  if(temp_celsius != NULL) temp_value = *temp_celsius;
  else temp_value = 25;

  /* Конвертация параметров в формат, ожидаемый сенсором */
  uint16_t params[2] = {
      sgp41_convert_rh(rh_value),
      sgp41_convert_t(temp_value),
  };
  SC_LOG_D("SGP41 Measure", "Params: RH=0x%04X, T=0x%04X", params[0], params[1]);


  /* Отправка команды измерения */
  esp_err_t ret = sgp41_send_command(SGP41_CMD_MEASURE_RAW_SIGNALS, params, 2);
  if(ret != ESP_OK) {
    SC_LOG_E("SGP41 Measure", "Send Failed: 0x%X", ret);
    return ESP_FAIL;
  }
  vTaskDelay(pdMS_TO_TICKS(300));

  /* Чтение результатов */
  uint16_t data[2];
  ret = sgp41_read_response(data, 2, 350);
  if(ret != ESP_OK) {
    SC_LOG_E("SGP41 Measure", "Read Failed: 0x%X", ret);
    return ESP_FAIL;
  }

  /* Интерпретация специальных кодов состояния */
  if(data[0] == 0x8000) SC_LOG_W("SGP41 Measure", "VOC Sensor Not Ready");
  if(data[1] == 0x8000) SC_LOG_W("SGP41 Measure", "NOx Sensor Not Ready");
  else if(data[1] == 0x0000) SC_LOG_W("SGP41 Measure", "NOx Sensor Inactive - Needs Conditioning");

  /* Запись результатов */
  *voc_raw = data[0];
  *nox_raw = data[1];
  return ESP_OK;
}

/* Выполнение кондиционирования датчика (50% RH, 25°C) */
esp_err_t SGP41_ExecuteConditioning(uint16_t* sraw_voc) {
  if(!s_sgp41_handle) return ESP_ERR_INVALID_STATE;
  uint16_t params[2] = {
      sgp41_convert_rh(50), /* 0x7FFF */
      sgp41_convert_t(25)   /* 0x6666 */
  };
  esp_err_t ret = sgp41_send_command(SGP41_CMD_MEASURE_RAW_SIGNALS, params, 2);
  if(ret != ESP_OK) return ret;
  vTaskDelay(pdMS_TO_TICKS(10000));
  if(sraw_voc) {
    uint16_t data[1];
    ret = sgp41_read_response(data, 1, 350);
    if(ret == ESP_OK) *sraw_voc = data[0];
  }
  return ret;
}

/* Полное выключение нагревателя */
esp_err_t SGP41_TurnHeaterOff(void) {
  if(!s_sgp41_handle) return ESP_ERR_INVALID_STATE;
  return sgp41_send_command(SGP41_CMD_TURN_HEATER_OFF, NULL, 0);
}

/* ********************************************************** */
/* Алгоритм расчета качества воздуха */
static void sgp41_simple_algorithm(uint16_t raw_signal, bool is_nox, uint16_t* index, char* quality_str) {
  /* Масштабирование 0-500 */
  *index = (raw_signal * 500U) / 65535U;
  if(*index > 500) *index = 500;

  /* Коррекция baseline */
  if(!s_algorithm_state.initialized) {
    s_algorithm_state.voc_baseline   = (int32_t) raw_signal;
    s_algorithm_state.nox_baseline   = (int32_t) raw_signal;
    s_algorithm_state.initialized    = true;
    s_algorithm_state.last_update_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
  }

  /* Учет тренда */
  int32_t baseline = is_nox ? s_algorithm_state.nox_baseline : s_algorithm_state.voc_baseline;
  int32_t delta    = (int32_t) raw_signal - baseline;

  /* Адаптивный baseline */
  if(abs(delta) < 1000) {
    baseline += delta / 100;
    if(is_nox) s_algorithm_state.nox_baseline = baseline;
    else s_algorithm_state.voc_baseline = baseline;
  }

  /* Интерпретация качества */
  const char* quality;
  if(*index <= 100) quality = "Excellent";
  else if(*index <= 200) quality = "Good";
  else if(*index <= 300) quality = "Moderate";
  else if(*index <= 400) quality = "Poor";
  else quality = "Very Poor";

  /* Копирование строки */
  size_t len = strlen(quality);
  if(len < 12) {
    strncpy(quality_str, quality, 11);
    quality_str[11] = '\0';
  }
}


/* ********************************************************** */
/* ********************************************************** */
/* Callback после чтения из NVS */
static void on_load(void) { SC_LOG_D("mcp2518fd", "Callback on_load"); }

/* Callback после сохрания в NVS */
static void on_save(void) { SC_LOG_D("mcp2518fd", "Callback on_save"); }

/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) { SC_LOG_D("Reset Config", "Group mcp2518fd"); }

/* Записи NVS */
static nvs_entry_t sgp41_entries[] = {
    {NULL, NULL, 0, 0, true, NULL},
};

/* Функция регистрации конфигурации */
void Init_SGP41_Config(const char* group_name) {
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = sgp41_entries,
      .on_load        = on_load,
      .on_save        = on_save,
      .on_missing     = Reset_Config,
      .config_getter  = NULL,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err == ESP_OK) {
    err = Config_Load_NVS(group_name); /* Загружаем конфигурации SGP41 из NVS */
    if(err != ESP_OK) SC_LOG_E("%s Config", "Load Failed, Code: %s", group_name, esp_err_to_name(err));
  }
}

/* Регистрация устройства */
void Register_SGP41(i2c_port_t port, const char* name, uint8_t address, uint32_t speed_hz) {
  s_sgp41_handle = I2C_Register_Device(port, name, address, speed_hz);
  if(!s_sgp41_handle) Fatal_Error("SGP41 Register", "Failed I2C Registration");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* Проверка подключения через чтение серийника */
  esp_err_t ret = sgp41_send_command(SGP41_CMD_GET_SERIAL, NULL, 0);
  if(ret != ESP_OK) {
    s_sgp41_handle = NULL;
    Fatal_Error("SGP41 Register", "No Response GET_SERIAL");
  }
  vTaskDelay(pdMS_TO_TICKS(10));
  uint16_t serial[3];
  ret = sgp41_read_response(serial, 3, 100);
  if(ret != ESP_OK) {
    s_sgp41_handle = NULL;
    Fatal_Error("SGP41 Register", "Read Failed");
  }
  if(serial[0] == 0 && serial[1] == 0 && serial[2] == 0) {
    s_sgp41_handle = NULL;
    Fatal_Error("SGP41 Register", "Invalid Serial Number");
  }

  SC_LOG_I("SGP41 Register", "Serial Number: %04X-%04X-%04X", serial[0], serial[1], serial[2]);
}

/* ********************************************************** */
/* Задача измерения качества воздуха */
static void sgp41_task(void* pvParameters) {
  bool     data_ready;
  uint16_t hum_percent;
  int16_t  temp_celsius;
  uint16_t voc_raw, nox_raw;

  while(1) {
    /* Измерение */
    // data_ready = scd41_data.data_ready;
    // if(data_ready) {
    //   hum_percent  = scd41_data.hum_percent / 10;
    //   temp_celsius = scd41_data.temp_celsius / 10;
    //   SGP41_MeasureRaw(&hum_percent, &temp_celsius, &voc_raw, &nox_raw);
    // } else SGP41_MeasureRaw(NULL, NULL, &voc_raw, &nox_raw);

    SGP41_MeasureRaw(NULL, NULL, &voc_raw, &nox_raw);

    /* Если измерения успешны, обрабатываем качество */
    if(voc_raw != 0x8000 && voc_raw != 0x0000 && nox_raw != 0x8000 && nox_raw != 0x0000) {
      sgp41_simple_algorithm(voc_raw, false, &sgp41_data.voc_index, sgp41_data.voc_quality);
      sgp41_data.voc_raw = voc_raw;
      sgp41_simple_algorithm(nox_raw, true, &sgp41_data.nox_index, sgp41_data.nox_quality);
      sgp41_data.nox_raw = nox_raw;
      SC_LOG_D("SGP41 Air Quality", "VOC: %u (%s), NOx: %u (%s)", sgp41_data.voc_index, sgp41_data.voc_quality, sgp41_data.nox_index,
               sgp41_data.nox_quality);
    } else SC_LOG_W("SGP41 Air Quality", "Invalid Readings: VOC=0x%04X, NOx=0x%04X", voc_raw, nox_raw);
    vTaskDelay(pdMS_TO_TICKS(10000));
  }

  SC_LOG_E("SGP41 Task", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация датчика */
void Init_SGP41(void) {
  if(!s_sgp41_handle) Fatal_Error("Init SGP41", "Device Not Registered");

  uint16_t  conditioning_result;
  esp_err_t ret = SGP41_ExecuteConditioning(&conditioning_result);
  if(ret != ESP_OK) SC_LOG_E("Init SGP41", "Execute Conditioning Failed: %s", esp_err_to_name(ret));

  uint16_t voc_raw, nox_raw;
  SGP41_MeasureRaw(NULL, NULL, &voc_raw, &nox_raw);

  /* Создаем задачу опроса датчика */
  if(xTaskCreate(sgp41_task, "sc_rx_task", 2048, NULL, 10, NULL) != pdPASS) Fatal_Error("Init SGP41", "Failed Creation Task");
  SC_LOG_D("Init SGP41", "VOC: %d, NOx: %d", voc_raw, nox_raw);
}
