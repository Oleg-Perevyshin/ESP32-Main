/* components/drivers/ESP32C3_SX1262/ESP32C3_SX1262.c */
#include "ESP32C3_SX1262.h"

#include <esp_log.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api_service.h"
#include "common.h"
#include "config_service.h"
#include "http_service.h"
#include "spi_service.h"
#include "system_console.h"


/* ********************************************************** */
/* Локальные константы */
#define SPI_BUF_SIZE 255

/* ********************************************************** */
/* Настройки компонента */
lora_cfg_t lora_cfg                        = {0};

static spi_device_handle_t LORA_SPI_Handle = {0};
static uint8_t             packetParams[6];
static int                 SX126x_RESET;
static int                 SX126x_BUSY;

/* ********************************************************** */
/* Простое ожидание с таймаутом */
static bool wait_for_idle(uint32_t timeout_ms, const char* text) {
  TickType_t start = xTaskGetTickCount();
  vTaskDelay(pdMS_TO_TICKS(1));
  while((xTaskGetTickCount() - start) < pdMS_TO_TICKS(timeout_ms)) {
    if(gpio_get_level(SX126x_BUSY) == 0) return true;
    else vTaskDelay(pdMS_TO_TICKS(1));
  }
  SC_LOG_E("SX1262 Wait Idle", "Timeout=%lu %s, BUSY=%d", timeout_ms, text, gpio_get_level(SX126x_BUSY));
  return false;
}

/* Передача пакета в очередь SPI на отправку */
static void spi_transfer(uint8_t* tx_buf, uint8_t* rx_buf, size_t len) {
  if(!LORA_SPI_Handle) return;
  spi_packet_t packet = {.transaction = {.base = {.length = len * 8, .tx_buffer = tx_buf, .rx_buffer = rx_buf, .flags = 0}}};
  SPI_Device_Send(LORA_SPI_Handle, &packet);
}

/* Работа с регистрами */
static void register_write(uint16_t reg, uint8_t* data, uint8_t num_bytes) {
  if(!wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "Start WriteRegister")) return;
  uint8_t buf[SPI_BUF_SIZE];
  buf[0] = SX126X_CMD_WRITE_REGISTER;
  buf[1] = (reg >> 8) & 0xFF;
  buf[2] = reg & 0xFF;
  memcpy(&buf[3], data, num_bytes);
  spi_transfer(buf, NULL, num_bytes + 3);
  wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "End WriteRegister");
}

static void register_read(uint16_t reg, uint8_t* data, uint8_t num_bytes) {
  if(!wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "Start ReadRegister")) return;
  uint8_t buf[SPI_BUF_SIZE];
  memset(buf, SX126X_CMD_NOP, sizeof(buf));
  buf[0] = SX126X_CMD_READ_REGISTER;
  buf[1] = (reg >> 8) & 0xFF;
  buf[2] = reg & 0xFF;
  spi_transfer(buf, buf, num_bytes + 4);
  memcpy(data, &buf[4], num_bytes);
  wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "End ReadRegister");
}

/* Работа с командами */
static void command_read(uint8_t cmd, uint8_t* data, uint8_t num_bytes) {
  for(int retry = 0; retry < 10; retry++) {
    if(wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "Start ReadCommand")) break;
    vTaskDelay(pdMS_TO_TICKS(1));
  }
  uint8_t buf[16];
  memset(buf, SX126X_CMD_NOP, sizeof(buf));
  buf[0] = cmd;
  spi_transfer(buf, buf, num_bytes + 1);
  vTaskDelay(pdMS_TO_TICKS(1));
  if(data && num_bytes) memcpy(data, &buf[1], num_bytes);
  wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "End ReadCommand");
}

static esp_err_t command_write(uint8_t cmd, uint8_t* data, uint8_t num_bytes) {
  if(num_bytes > 15) {
    SC_LOG_W("WriteCommand", "Data Size Exceeds Buffer Limit");
    return ESP_ERR_INVALID_SIZE;
  }

  uint8_t status = SX126X_STATUS_SPI_FAILED;
  for(int retry = 1; retry < 5; retry++) {
    if(!wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "Start WriteCommand")) return ESP_FAIL;
    uint8_t buf[SPI_BUF_SIZE];
    buf[0] = cmd;
    if(data && num_bytes) memcpy(&buf[1], data, num_bytes);
    spi_transfer(buf, buf, num_bytes + 1);

    /* Обработка статусов */
    uint8_t cmd_status = buf[1] & 0x0E;
    if(cmd_status == SX126X_STATUS_CMD_TIMEOUT || cmd_status == SX126X_STATUS_CMD_INVALID || cmd_status == SX126X_STATUS_CMD_FAILED) {
      status = cmd_status;
    } else if(cmd_status == 0 || cmd_status == 7) status = SX126X_STATUS_SPI_FAILED;
    else status = 0;

    if(!wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "End WriteCommand")) return ESP_FAIL;
    if(status == 0) return ESP_OK;
    SC_LOG_W("WriteCommand", "CMD=0x%02X, Status=0x%02X, Retry=%d", cmd, cmd_status, retry);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  SC_LOG_E("WriteCommand", "Failed After 5 Retries, Last Status: 0x%02X", status);
  return ESP_FAIL;
}

/* Получение статуса */
static uint8_t GetStatus(void) {
  uint8_t status;
  command_read(SX126X_CMD_GET_STATUS, &status, 1);
  return status;
}

/* Ожидание режима */
static bool wait_for_mode(uint8_t expected_mode, uint8_t retries, uint8_t delay_ms) {
  uint8_t status;
  for(uint8_t i = 0; i < retries; i++) {
    status = GetStatus() & SX126X_STATUS_MODE_MASK;
    if(status == expected_mode) return true;
    vTaskDelay(pdMS_TO_TICKS(delay_ms));
  }
  SC_LOG_E("Wait Mode", "Timeout: Expected 0x%02X, Got 0x%02X", expected_mode, GetStatus() & SX126X_STATUS_MODE_MASK);
  return false;
}

/* ********************************************************** */
/* Передача данных */
static bool lora_send(uint8_t* data, uint16_t len, uint8_t mode) {
  if(lora_cfg.txActive) return false;
  lora_cfg.txActive = true;

  /* Настройка пакета */
  if(packetParams[2] == 0x00) packetParams[3] = len;
  if(command_write(SX126X_CMD_SET_PACKET_PARAMS, packetParams, 6) != ESP_OK) {
    lora_cfg.txActive = false;
    return false;
  }
  if(command_write(SX126X_CMD_CLEAR_IRQ_STATUS, (uint8_t[]) {SX126X_IRQ_ALL >> 8, SX126X_IRQ_ALL & 0xFF}, 2) != ESP_OK) {
    lora_cfg.txActive = false;
    return false;
  }

  /* Запись в буфер */
  if(!wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "WriteBuffer start")) {
    lora_cfg.txActive = false;
    return false;
  }
  uint8_t* wrt_buf = malloc(len + 2);
  if(!wrt_buf) {
    SC_LOG_E("LoRaSend", "Allocation failed");
    lora_cfg.txActive = false;
    return false;
  }
  wrt_buf[0] = SX126X_CMD_WRITE_BUFFER;
  wrt_buf[1] = 0;
  memcpy(&wrt_buf[2], data, len);
  spi_transfer(wrt_buf, NULL, len + 2);
  free(wrt_buf);
  wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "WriteBuffer end");

  /* Переход в TX */
  if(command_write(SX126X_CMD_SET_STANDBY, (uint8_t[]) {SX126X_STANDBY_RC}, 1) != ESP_OK) {
    lora_cfg.txActive = false;
    return false;
  }
  uint32_t timeout_us = 1000 * 1000;
  uint32_t tout       = timeout_us * 64;
  uint8_t  tx_buf[3]  = {(uint8_t) ((tout >> 16) & 0xFF), (uint8_t) ((tout >> 8) & 0xFF), (uint8_t) (tout & 0xFF)};
  if(command_write(SX126X_CMD_SET_TX, tx_buf, 3) != ESP_OK) {
    lora_cfg.txActive = false;
    return false;
  }
  if(!wait_for_mode(SX126X_STATUS_MODE_TX, SX126X_MODE_WAIT_RETRIES, SX126X_MODE_WAIT_DELAY_MS)) {
    lora_cfg.txActive = false;
    return false;
  }

  /* Ожидание завершения */
  bool result = false;
  if(mode & SX126x_TXMODE_SYNC) {
    uint8_t irq_data[3];
    command_read(SX126X_CMD_GET_IRQ_STATUS, irq_data, 3);
    uint16_t   irq_status = (irq_data[1] << 8) | irq_data[2];
    TickType_t start      = xTaskGetTickCount();
    while(!(irq_status & SX126X_IRQ_TX_DONE) && !(irq_status & SX126X_IRQ_TIMEOUT)) {
      if((xTaskGetTickCount() - start) > pdMS_TO_TICKS(1000)) {
        SC_LOG_W("LoRaSend", "TX timeout");
        lora_cfg.txActive = false;
        return false;
      }
      vTaskDelay(pdMS_TO_TICKS(5));
      command_read(SX126X_CMD_GET_IRQ_STATUS, irq_data, 3);
      irq_status = (irq_data[1] << 8) | irq_data[2];
    }

    /* Возврат в RX */
    if(command_write(SX126X_CMD_SET_STANDBY, (uint8_t[]) {SX126X_STANDBY_RC}, 1) != ESP_OK) {
      lora_cfg.txActive = false;
      return false;
    }
    if(command_write(SX126X_CMD_SET_RX, (uint8_t[]) {0xFF, 0xFF, 0xFF}, 3) != ESP_OK) {
      lora_cfg.txActive = false;
      return false;
    }

    if(!wait_for_mode(SX126X_STATUS_MODE_RX, SX126X_MODE_WAIT_RETRIES, SX126X_MODE_WAIT_DELAY_MS)) {
      lora_cfg.txActive = false;
      return false;
    }

    result = (irq_status & SX126X_IRQ_TX_DONE) != 0;
  } else result = true;

  lora_cfg.txActive = false;
  return result;
}

/* Прием данных */
static uint16_t lora_receive(uint8_t* data, uint16_t max_len) {
  uint8_t irq_data[3];
  command_read(SX126X_CMD_GET_IRQ_STATUS, irq_data, 3);
  uint16_t irq_regs = (irq_data[1] << 8) | irq_data[2];
  if(irq_regs & SX126X_IRQ_CRC_ERR) {
    SC_LOG_W("LoRa Receive", "CRC Error");
    if(command_write(SX126X_CMD_CLEAR_IRQ_STATUS, (uint8_t[]) {SX126X_IRQ_CRC_ERR >> 8, SX126X_IRQ_CRC_ERR & 0xFF}, 2) != ESP_OK) return 0;
  }

  if(irq_regs & SX126X_IRQ_TIMEOUT) {
    SC_LOG_W("LoRa Receive", "Timeout");
    if(command_write(SX126X_CMD_CLEAR_IRQ_STATUS, (uint8_t[]) {SX126X_IRQ_TIMEOUT >> 8, SX126X_IRQ_TIMEOUT & 0xFF}, 2) != ESP_OK) return 0;
  }
  if(!(irq_regs & SX126X_IRQ_RX_DONE)) return 0;

  /* Успешный прием */
  if(command_write(SX126X_CMD_CLEAR_IRQ_STATUS, (uint8_t[]) {SX126X_IRQ_ALL >> 8, SX126X_IRQ_ALL & 0xFF}, 2) != ESP_OK) return 0;
  uint8_t status[3];
  command_read(SX126X_CMD_GET_RX_BUFFER_STATUS, status, 3);
  uint8_t payload_len = status[1];
  uint8_t offset      = status[2];
  if(payload_len == 0 || payload_len > max_len) {
    SC_LOG_D("LoRa Receive", "Incorrect Payload Length");
    return 0;
  }

  /* Формируем команду чтения: CMD(1) + OFFSET(1) + NOP(payloadLength) */
  wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "Start Receive");
  uint8_t tx_buf[SPI_BUF_SIZE] = {0};
  uint8_t rx_buf[SPI_BUF_SIZE] = {0};
  tx_buf[0]                    = SX126X_CMD_READ_BUFFER;
  tx_buf[1]                    = offset;
  memset(&tx_buf[2], SX126X_CMD_NOP, payload_len);
  spi_transfer(tx_buf, rx_buf, payload_len + 2);
  memcpy(data, &rx_buf[2], payload_len);
  wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "End Receive");
  return payload_len;
}


/* ********************************************************** */
/* Инициализация модуля */
static esp_err_t Init_ESP32C3_SX1262(uint32_t freq_hz, int8_t tx_power, float tcxo_voltage, bool use_ldo, uint8_t sf, uint8_t bw, uint8_t cr,
                                     uint16_t preamble, uint8_t payload_len, bool crc_on, bool invert_iq) {
  /* Аппаратный сброс */
  SC_LOG_D("Init_ESP32C3_SX1262", "Hard Reset Device");
  gpio_set_level(SX126x_RESET, 0);
  vTaskDelay(pdMS_TO_TICKS(20));
  gpio_set_level(SX126x_RESET, 1);
  vTaskDelay(pdMS_TO_TICKS(50));
  if(!wait_for_idle(SX126X_WAIT_IDLE_TIMEOUT_MS, "After Reset")) return ESP_FAIL;

  /* Проверка SPI */
  SC_LOG_D("Init_ESP32C3_SX1262", "Check SPI");
  uint8_t sync[2];
  register_read(SX126X_REG_LORA_SYNC_WORD_MSB, sync, 2);
  uint16_t sync_word = (sync[0] << 8) | sync[1];
  if(sync_word != SX126X_SYNC_WORD_PUBLIC && sync_word != SX126X_SYNC_WORD_PRIVATE) {
    SC_LOG_E("Init_ESP32C3_SX1262", "SPI Communication Failed, sync=0x%04X", sync_word);
    return ESP_FAIL;
  }

  /* Очистка ошибок устройства */
  uint16_t errors;
  command_read(SX126X_CMD_GET_DEVICE_ERRORS, (uint8_t*) &errors, 2);
  if(errors) {
    SC_LOG_D("Init_ESP32C3_SX1262", "Device Errors: 0x%04X, Clearing", errors);
    // if(command_write(SX126X_CMD_CLEAR_DEVICE_ERRORS, NULL, 0) != ESP_OK) return ESP_FAIL;
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  /* Переходим в STANDBY только если не в нем */
  uint8_t status = GetStatus();
  uint8_t mode   = status & SX126X_STATUS_MODE_MASK;
  SC_LOG_D("Init_ESP32C3_SX1262", "Set Standby | Current Status: 0x%02X, Current Mode: 0x%02X", status, mode);
  if(mode != SX126X_STATUS_MODE_STDBY_RC && mode != SX126X_STATUS_MODE_STDBY_XOSC &&
     command_write(SX126X_CMD_SET_STANDBY, (uint8_t[]) {SX126X_STANDBY_RC}, 1) != ESP_OK) {
    return ESP_FAIL;
  }

  /* Устанавливаем DIO2 как RfSwitchCtrl */
  SC_LOG_D("Init_ESP32C3_SX1262", "Set DIO2 As Switch Control");
  if(command_write(SX126X_CMD_SET_DIO2_AS_RF_SWITCH_CTRL, (uint8_t[]) {1}, 1) != ESP_OK) return ESP_FAIL;

  /* TCXO настройка */
  SC_LOG_D("Init_ESP32C3_SX1262", "Set DIO3 As TCX0 Control");
  if(tcxo_voltage > 0.0) {
    uint8_t tcxo_cfg;
    if(fabs(tcxo_voltage - 1.6) <= 0.001) tcxo_cfg = SX126X_DIO3_OUTPUT_1_6;
    else if(fabs(tcxo_voltage - 1.7) <= 0.001) tcxo_cfg = SX126X_DIO3_OUTPUT_1_7;
    else if(fabs(tcxo_voltage - 1.8) <= 0.001) tcxo_cfg = SX126X_DIO3_OUTPUT_1_8;
    else if(fabs(tcxo_voltage - 2.2) <= 0.001) tcxo_cfg = SX126X_DIO3_OUTPUT_2_2;
    else if(fabs(tcxo_voltage - 2.4) <= 0.001) tcxo_cfg = SX126X_DIO3_OUTPUT_2_4;
    else if(fabs(tcxo_voltage - 2.7) <= 0.001) tcxo_cfg = SX126X_DIO3_OUTPUT_2_7;
    else if(fabs(tcxo_voltage - 3.0) <= 0.001) tcxo_cfg = SX126X_DIO3_OUTPUT_3_0;
    else tcxo_cfg = SX126X_DIO3_OUTPUT_3_3;
    uint32_t delay = RADIO_TCXO_SETUP_TIME / 15.625;
    if(command_write(SX126X_CMD_SET_DIO3_AS_TCXO_CTRL, (uint8_t[]) {tcxo_cfg, (delay >> 16) & 0xFF, (delay >> 8) & 0xFF, delay & 0xFF}, 4) !=
       ESP_OK) {
      return ESP_FAIL;
    }
  }

  /* Калибровка */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Calibrate");
  if(command_write(SX126X_CMD_CALIBRATE,
                   (uint8_t[]) {SX126X_CALIBRATE_IMAGE_ON | SX126X_CALIBRATE_ADC_BULK_P_ON | SX126X_CALIBRATE_ADC_BULK_N_ON |
                                SX126X_CALIBRATE_ADC_PULSE_ON | SX126X_CALIBRATE_PLL_ON | SX126X_CALIBRATE_RC13M_ON | SX126X_CALIBRATE_RC64K_ON},
                   1) != ESP_OK) {
    return ESP_FAIL;
  }

  /* Регулятор */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set Regulator Mode");
  if(command_write(SX126X_CMD_SET_REGULATOR_MODE, (uint8_t[]) {use_ldo ? SX126X_REGULATOR_LDO : SX126X_REGULATOR_DC_DC}, 1) != ESP_OK) {
    return ESP_FAIL;
  }

  /* Буфер */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set Buffer Base Address");
  if(command_write(SX126X_CMD_SET_BUFFER_BASE_ADDRESS, (uint8_t[]) {0, 0}, 2) != ESP_OK) return ESP_FAIL;

  /* Калибровка PA */
  if(command_write(SX126X_CMD_CALIBRATE, (uint8_t[]) {0x7F}, 1) != ESP_OK) return ESP_FAIL;
  vTaskDelay(pdMS_TO_TICKS(5));

  /* PA конфигурация (+22dBm) */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set PA Config");
  if(command_write(SX126X_CMD_SET_PA_CONFIG, (uint8_t[]) {0x04, 0x07, 0x00, 0x01}, 4) != ESP_OK) return ESP_FAIL;

  /* Ограничение тока (ток 60 мА для всего устройства, максимальный 140 мА) */
  SC_LOG_D("Init_ESP32C3_SX1262", "Set OCP Config");
  register_write(SX126X_REG_OCP_CONFIGURATION, (uint8_t[]) {(uint8_t) (60.0 / 2.5)}, 1);

  /* Мощность */
  if(tx_power > 22) tx_power = 22;
  if(tx_power < -3) tx_power = -3;
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set TX Power");
  if(command_write(SX126X_CMD_SET_TX_PARAMS, (uint8_t[]) {(uint8_t) tx_power, SX126X_PA_RAMP_200U}, 2) != ESP_OK) return ESP_FAIL;

  /* Частота и калибровка */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set Calibrate And Frequency");
  uint8_t cal_freq[2];
  if(freq_hz > 900000000) {
    cal_freq[0] = 0xE1;
    cal_freq[1] = 0xE9;
  } else if(freq_hz > 850000000) {
    cal_freq[0] = 0xD7;
    cal_freq[1] = 0xDB;
  } else if(freq_hz > 770000000) {
    cal_freq[0] = 0xC1;
    cal_freq[1] = 0xC5;
  } else if(freq_hz > 460000000) {
    cal_freq[0] = 0x75;
    cal_freq[1] = 0x81;
  } else {
    cal_freq[0] = 0x6B;
    cal_freq[1] = 0x6F;
  }
  if(command_write(SX126X_CMD_CALIBRATE_IMAGE, cal_freq, 2) != ESP_OK) return ESP_FAIL;
  uint32_t freq = (uint32_t) ((double) freq_hz / FREQ_STEP);
  if(command_write(SX126X_CMD_SET_RF_FREQUENCY, (uint8_t[]) {(freq >> 24) & 0xFF, (freq >> 16) & 0xFF, (freq >> 8) & 0xFF, freq & 0xFF}, 4) !=
     ESP_OK) {
    return ESP_FAIL;
  }

  /* Настройка пакета */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set Pack Params");
  if(command_write(SX126X_CMD_STOP_TIMER_ON_PREAMBLE, (uint8_t[]) {0}, 1) != ESP_OK) return ESP_FAIL;
  if(command_write(SX126X_CMD_SET_LORA_SYMB_NUM_TIMEOUT, (uint8_t[]) {0}, 1) != ESP_OK) return ESP_FAIL;
  if(command_write(SX126X_CMD_SET_PACKET_TYPE, (uint8_t[]) {SX126X_PACKET_TYPE_LORA}, 1) != ESP_OK) return ESP_FAIL;

  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set Modulation");
  if(command_write(SX126X_CMD_SET_MODULATION_PARAMS, (uint8_t[]) {sf, bw, cr, SX126X_LORA_LOW_DATA_RATE_OPTIMIZE_OFF}, 4) != ESP_OK) return ESP_FAIL;

  /* Параметры пакета и IQ полярность */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set IQ");
  packetParams[0] = (preamble >> 8) & 0xFF;
  packetParams[1] = preamble & 0xFF;
  packetParams[2] = payload_len ? SX126X_LORA_HEADER_IMPLICIT : SX126X_LORA_HEADER_EXPLICIT;
  packetParams[3] = payload_len ? payload_len : 0xFF;
  packetParams[4] = crc_on ? SX126X_LORA_CRC_ON : SX126X_LORA_CRC_OFF;
  packetParams[5] = invert_iq ? SX126X_LORA_IQ_INVERTED : SX126X_LORA_IQ_STANDARD;
  uint8_t iq_config;
  register_read(SX126X_REG_IQ_POLARITY_SETUP, &iq_config, 1);
  iq_config |= 0x04;
  if(packetParams[5] == SX126X_LORA_IQ_INVERTED) iq_config &= 0xFB;
  register_write(SX126X_REG_IQ_POLARITY_SETUP, &iq_config, 1);
  if(command_write(SX126X_CMD_SET_PACKET_PARAMS, packetParams, 6) != ESP_OK) return ESP_FAIL;

  /* Настраиваем прерывания IRQ */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set IRQ");
  uint8_t buf[8];
  buf[0] = (uint8_t) ((SX126X_IRQ_ALL >> 8) & 0x00FF);  /* Все прерывания включены */
  buf[1] = (uint8_t) (SX126X_IRQ_ALL & 0x00FF);
  buf[2] = (uint8_t) ((SX126X_IRQ_NONE >> 8) & 0x00FF); /* Прерывания на DIO1 */
  buf[3] = (uint8_t) (SX126X_IRQ_NONE & 0x00FF);
  buf[4] = (uint8_t) ((SX126X_IRQ_NONE >> 8) & 0x00FF); /* Прерывания на DIO2 */
  buf[5] = (uint8_t) (SX126X_IRQ_NONE & 0x00FF);
  buf[6] = (uint8_t) ((SX126X_IRQ_NONE >> 8) & 0x00FF); /* Прерывания на DIO3 */
  buf[7] = (uint8_t) (SX126X_IRQ_NONE & 0x00FF);
  if(command_write(SX126X_CMD_SET_DIO_IRQ_PARAMS, buf, 8) != ESP_OK) return ESP_FAIL;

  /* Переход в RX */
  SC_LOG_D("Init_ESP32C3_SX1262", "CMD Set RX Mode");
  if(command_write(SX126X_CMD_SET_STANDBY, (uint8_t[]) {SX126X_STANDBY_RC}, 1) != ESP_OK) return ESP_FAIL;
  if(command_write(SX126X_CMD_SET_RX, (uint8_t[]) {0xFF, 0xFF, 0xFF}, 3) != ESP_OK) return ESP_FAIL;
  if(!wait_for_mode(SX126X_STATUS_MODE_RX, SX126X_MODE_WAIT_RETRIES, SX126X_MODE_WAIT_DELAY_MS)) return ESP_FAIL;
  return ESP_OK;
}

/* Перезапуск модуля с новыми параметрами */
static void Apply_Config(void) {
  const uint8_t old_mode = lora_cfg.Mode;
  lora_cfg.Mode          = LORA_DISABLED_MODE_TASK;
  vTaskDelay(pdMS_TO_TICKS(250));
  esp_err_t err =
      Init_ESP32C3_SX1262(lora_cfg.FRQ * 1000000, lora_cfg.TxP, 3.0, false, lora_cfg.SF, lora_cfg.BW, SX126X_LORA_CR_4_5, 8, 0, true, false);
  if(err != ESP_OK) SC_LOG_E("Apply LoRa Config", "Failed | Code: %d", err);
  else {
    lora_cfg.Mode = old_mode;
    vTaskDelay(pdMS_TO_TICKS(250));
    SC_LOG_I("Restart LoRa", "Module Reconfigured");
  }
}


/* ********************************************************** */
/* Менеджер задач LoRa */
static void lora_manager_task(void* pvParameters) {
  static uint8_t retry_tx_count = 0;
  static uint8_t last_mode      = 0;
  uint8_t        param_buffer[255];
  while(1) {
    if(last_mode != lora_cfg.Mode) {
      retry_tx_count = 0;
      last_mode      = lora_cfg.Mode;
    }

    if(lora_cfg.Mode == LORA_DISABLED_MODE_TASK) {
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    /* Прием данных и парсинг CBOR */
    uint16_t rx_len = lora_receive(lora_cfg.RxBuffer, sizeof(lora_cfg.RxBuffer));
    if(rx_len < 8) goto skip_rx;
    else lora_cfg.RxLength = rx_len;
    cbor_t parser;
    cbor_decoder_poe_init(&parser, lora_cfg.RxBuffer, rx_len);
    size_t map_count;
    if(!cbor_decode_map_start(&parser, &map_count) || map_count == 0) goto skip_rx;
    for(size_t i = 0; i < map_count; i++) {
      uint32_t target_bus_id;
      if(!cbor_decode_uint(&parser, &target_bus_id)) break;
      if(target_bus_id != 0xFF && target_bus_id != mcfg.DevBusID) {
        cbor_skip_value(&parser);
        continue;
      }
      size_t array_count;
      if(!cbor_decode_array_start(&parser, &array_count) || array_count < 2) break;
      uint32_t return_bus_id;
      if(!cbor_decode_uint(&parser, &return_bus_id)) break;
      uint32_t ha_raw;
      if(!cbor_decode_uint(&parser, &ha_raw) || ha_raw > UINT16_MAX) break;
      size_t   param_cnt = array_count - 2;
      uint8_t* param_ptr = param_buffer;
      for(size_t p = 0; p < param_cnt; p++) {
        const uint8_t* start = cbor_get_current_position(&parser);
        if(!cbor_skip_value(&parser)) break;
        size_t len = cbor_get_current_position(&parser) - start;
        if(param_ptr + len > param_buffer + sizeof(param_buffer)) {
          SC_LOG_W("LoRa Manager", "Buffer overflow");
          break;
        }
        memcpy(param_ptr, start, len);
        param_ptr += len;
      }
      const char* module_sn = get_module_sn_by_bus_id(target_bus_id);
      meta_data_t meta      = {
          .module_sn = module_sn ? module_sn : mcfg.DevSN,
          .h_code    = GET_HEADER((uint16_t) ha_raw),
          .a_code    = GET_ARG((uint16_t) ha_raw),
          .format    = CBOR_FORMAT,
          .len       = param_ptr - param_buffer,
      };
      switch(meta.h_code) {
        case H_GET: Parser_GET(IFACE_LORA, &meta, param_buffer); break;
        case H_SET: Parser_SET(IFACE_LORA, &meta, param_buffer); break;
        case H_OK: Parser_OK(IFACE_LORA, &meta, param_buffer); break;
        case H_ER: Parser_ER(IFACE_LORA, &meta, param_buffer); break;
        default: SC_LOG_W("LoRa Manager", "Unknown Header: %d", meta.h_code); break;
      }
    }
  skip_rx:

    /* Отправка данных */
    if(lora_cfg.TxPending && !lora_cfg.txActive && lora_cfg.TxLength > 0) {
      if(lora_send(lora_cfg.TxBuffer, lora_cfg.TxLength, SX126x_TXMODE_SYNC)) {
        lora_cfg.TxPending = false;
        lora_cfg.TxLength  = 0;
        retry_tx_count     = 0;
      } else if(++retry_tx_count >= 3) {
        lora_cfg.TxPending = false;
        lora_cfg.TxLength  = 0;
        retry_tx_count     = 0;
        SC_LOG_E("LoRa Manager", "Send Failed After 3 Retries, Packet Lost");
      }
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }

  SC_LOG_E("LoRa Manager", "Task Stopped");
  vTaskDelete(NULL);
}

/* Регистрация драйвера на шине SPI */
void Register_ESP32C3_SX1262_SPI(spi_host_device_t host_id, gpio_num_t cs_pin, gpio_num_t rst_pin, gpio_num_t busy_pin) {
  SX126x_RESET      = rst_pin;
  SX126x_BUSY       = busy_pin;
  lora_cfg.txActive = false;

  if(SX126x_RESET != GPIO_NUM_NC && GPIO_IS_VALID_GPIO(SX126x_RESET)) {
    gpio_reset_pin(SX126x_RESET);
    gpio_set_direction(SX126x_RESET, GPIO_MODE_OUTPUT);
  } else Fatal_Error("Register LORA SPI", "Invalid SX126x Reset Pin");
  if(SX126x_BUSY != GPIO_NUM_NC && GPIO_IS_VALID_GPIO(SX126x_BUSY)) {
    gpio_reset_pin(SX126x_BUSY);
    gpio_set_direction(SX126x_BUSY, GPIO_MODE_INPUT);
  } else Fatal_Error("Register LORA SPI", "Invalid SX126x BUSY Pin");

  /* Инициализация буферов */
  memset(lora_cfg.RxBuffer, 0, sizeof(lora_cfg.RxBuffer));
  memset(lora_cfg.TxBuffer, 0, sizeof(lora_cfg.TxBuffer));
  lora_cfg.RxLength                           = 0;
  lora_cfg.TxLength                           = 0;
  lora_cfg.TxPending                          = false;

  /* Регистрируем через сервис */
  spi_device_interface_config_t device_config = {
      .command_bits     = 0,                  /* Количество бит (0-16) в фазе команды (только если SPI_TRANS_VARIABLE_CMD не используется) */
      .address_bits     = 0,                  /* Количество бит (0-64) в адресной фазе (только если SPI_TRANS_VARIABLE_ADDR не используется) */
      .dummy_bits       = 0,                  /* Количество фиктивных битов, вставляемых между фазой адреса и данными */
      .mode             = 0,                  /* Режим SPI (CPOL, CPHA) (0 = 0,0; 1 = 0,1; 2 = 1,0; 3 = 1,1) */
      .duty_cycle_pos   = 128,                /* Коэффициент заполнения положительного тактового сигнала с шагом 1/256 */
      .cs_ena_pretrans  = 0,                  /* Циклы (0–16) перед транзакцией при которых пин CS будет 0 (только полудуплексный режим) */
      .cs_ena_posttrans = 0,                  /* Циклы (0–16) после транзакции при которых пин CS будет 0 */
      .clock_speed_hz   = SPI_MASTER_FREQ_8M, /* Частота тактирования SPI */
      .input_delay_ns   = 0,                  /* Время между подтверждением SCK и MISO (желательно указать при SCK более 8MHz) */
      .sample_point     = SPI_SAMPLING_POINT_PHASE_0, /* Настраиваем точки выборки принимающего бита spi master */
      .spics_io_num     = cs_pin,                     /* Пин выбора чипа */
      .flags            = 0,                          /* SPI_DEVICE_NO_DUMMY. Побитовое ИЛИ флагов SPI_DEVICE_* */
      .queue_size       = 3,    /* Сколько транзакций может находиться в очереди с помощью spi_device_queue_trans одновременно */
      .pre_cb           = NULL, /* Обратный вызов перед передачей (вызывается в контексте прерывания и должен находиться в IRAM) */
      .post_cb          = NULL, /* Обратный вызов после передачи (вызывается в контексте прерывания и должен находиться в IRAM) */
  };
  LORA_SPI_Handle = SPI_Register_Device(host_id, "LORA", &device_config);
  if(!LORA_SPI_Handle) Fatal_Error("Register LORA SPI", "Failed SPI Registration");

  /* Инициализация чипа */
  /* FRQ | TxPWR | TCXO | UseLDO | SpreadFactor 5..12 | BandWidth 0..6 | CodingRate 1..4 | PreambleLength | PayloadLen | EnCRC | InvertIRQ */
  if(Init_ESP32C3_SX1262(lora_cfg.FRQ * 1000000, lora_cfg.TxP, 3.0, false, lora_cfg.SF, lora_cfg.BW, SX126X_LORA_CR_4_5, 8, 0, true, false) != ESP_OK)
    Fatal_Error("Register LORA SPI", "Does Not Recognize the Module");

  /* Задача для роботы с LoRa */
  if(xTaskCreate(lora_manager_task, "LoRa Manager", 4096, NULL, 3, NULL) != pdPASS) Fatal_Error("Register LORA SPI", "Task Not Created");
  SC_LOG_I("Init LoRa", "");
}


/* ********************************************************** */
/* Записи NVS */
static nvs_entry_t config_entries[] = {
    {"LORA.Mode", &lora_cfg.Mode, NVS_TYPE_U8, sizeof(lora_cfg.Mode), true, NULL},
    {"LORA.FRQ", &lora_cfg.FRQ, NVS_TYPE_U16, sizeof(lora_cfg.FRQ), true, NULL},
    {"LORA.TxP", &lora_cfg.TxP, NVS_TYPE_U8, sizeof(lora_cfg.TxP), true, NULL},
    {"LORA.BW", &lora_cfg.BW, NVS_TYPE_U8, sizeof(lora_cfg.BW), true, NULL},
    {"LORA.SF", &lora_cfg.SF, NVS_TYPE_U8, sizeof(lora_cfg.SF), true, NULL},
    {NULL, NULL, 0, 0, true, NULL},
};

/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) {
  SC_LOG_D("Reset Default Config", "");
  lora_cfg.Mode = LORA_NORMAL_MODE_TASK;
  lora_cfg.FRQ  = 520;
  lora_cfg.TxP  = 3;
  lora_cfg.BW   = 5;
  lora_cfg.SF   = 7;
}

/* Возвращаем объект с настройками модуля */
static JSON* Get_Config(void) {
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;
  JSON_AddNumberToObject(root, "LORA.Mode", lora_cfg.Mode);
  JSON_AddNumberToObject(root, "LORA.ID", mcfg.DevBusID);
  JSON_AddNumberToObject(root, "LORA.FRQ", lora_cfg.FRQ);
  JSON_AddNumberToObject(root, "LORA.TxP", lora_cfg.TxP);
  JSON_AddNumberToObject(root, "LORA.BW", lora_cfg.BW);
  JSON_AddNumberToObject(root, "LORA.SF", lora_cfg.SF);
  JSON* modules_array = GetModuleList(IFACE_ROOT_MODULE | IFACE_LORA, NULL, 0);
  if(modules_array) JSON_AddItemToObject(root, "LORA.ModList", modules_array);
  return root;
}

/* Функция регистрации конфигурации */
void Init_ESP32C3_SX1262_Config(const char* group_name) {
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = config_entries,
      .on_load        = NULL,
      .on_save        = Apply_Config,
      .on_missing     = Reset_Config,
      .config_getter  = Get_Config,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err != ESP_OK) return SC_LOG_E("Init ESP32C3_SX1262 Config", "Err: %s", esp_err_to_name(err));

  /* Загружаем конфигурацию */
  err = Config_Load_NVS(group_name);
  if(err != ESP_OK) SC_LOG_E("Init ESP32C3_SX1262 Config", "Load Failed, Code: %s", esp_err_to_name(err));
  SC_LOG_I("Init ESP32C3_SX1262 Config", "");
}


/* ********************************************************** */
/* API */
uint8_t LoRa_Rx_Data(uint8_t* buffer, uint8_t max_len) {
  if(lora_cfg.RxLength == 0) return 0;
  uint8_t copy_len = (lora_cfg.RxLength < max_len) ? lora_cfg.RxLength : max_len;
  memcpy(buffer, lora_cfg.RxBuffer, copy_len);
  memset(lora_cfg.RxBuffer, 0, sizeof(lora_cfg.RxBuffer));
  lora_cfg.RxLength = 0;
  return copy_len;
}

/* Отправка пакета */
esp_err_t LoRa_Tx_Data(uint8_t* data, uint8_t len) {
  if(data == NULL || len == 0) return ESP_ERR_INVALID_ARG;
  if(lora_cfg.TxPending) return ESP_ERR_INVALID_STATE;
  memcpy(lora_cfg.TxBuffer, data, len);
  lora_cfg.TxLength  = len;
  lora_cfg.TxPending = true;
  return ESP_OK;
}

/* Статус пакета */
void GetPacketStatus(int8_t* rssi, int8_t* snr) {
  uint8_t buf[4];
  command_read(SX126X_CMD_GET_PACKET_STATUS, buf, 4);
  *rssi = (buf[3] >> 1) * -1;
  *snr  = (buf[2] < 128) ? (buf[2] >> 2) : ((buf[2] - 256) >> 2);
}
