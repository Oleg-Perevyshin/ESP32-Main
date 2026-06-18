/* components/lora_relay/lora.c */

#if defined(CONFIG_USE_ESP32C3_SX1262)

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lora.h"
#include "lora_lib.h"

#define TAG     "LoRa"

#define HOST_ID SPI2_HOST

static spi_device_handle_t SpiHandle;

// Global Stuff
static uint8_t PacketParams[6];
static bool    txActive;
static bool    debugPrint;
static int     SX126x_NSS;
static int     SX126x_RESET;
static int     SX126x_BUSY;


void LoRaErrorDefault(int error) {
  if(debugPrint) ESP_LOGE(TAG, "LoRaErrorDefault = %d", error);
  while(true) { vTaskDelay(pdMS_TO_TICKS(10)); }
}

__attribute__((weak, alias("LoRaErrorDefault"))) void LoRaError(int error);


void LoRaInit(int miso, int mosi, int sclk, int nss, int rst, int busy) {
  SX126x_NSS   = nss;
  SX126x_RESET = rst;
  SX126x_BUSY  = busy;

  txActive     = false;
  debugPrint   = false;

  if(SX126x_NSS != -1) {
    if(GPIO_IS_VALID_GPIO(SX126x_NSS)) {
      gpio_reset_pin(SX126x_NSS);
      gpio_set_direction(SX126x_NSS, GPIO_MODE_OUTPUT);
      gpio_set_level(SX126x_NSS, 1);
    } else {
      ESP_LOGE("GPIO", "Invalid GPIO number: %d", SX126x_NSS);
    }
  }

  if(SX126x_RESET != -1) {
    if(GPIO_IS_VALID_GPIO(SX126x_RESET)) {
      gpio_reset_pin(SX126x_RESET);
      gpio_set_direction(SX126x_RESET, GPIO_MODE_OUTPUT);
    } else {
      ESP_LOGE("GPIO", "Invalid GPIO number: %d", SX126x_RESET);
    }
  }

  if(SX126x_BUSY != -1) {
    if(GPIO_IS_VALID_GPIO(SX126x_BUSY)) {
      gpio_reset_pin(SX126x_BUSY);
      gpio_set_direction(SX126x_BUSY, GPIO_MODE_INPUT);
    } else {
      ESP_LOGE("GPIO", "Invalid GPIO number: %d", SX126x_BUSY);
    }
  }

  spi_bus_config_t spi_bus_config = {.sclk_io_num = sclk, .mosi_io_num = mosi, .miso_io_num = miso, .quadwp_io_num = -1, .quadhd_io_num = -1};

  esp_err_t ret;
  ret = spi_bus_initialize(HOST_ID, &spi_bus_config, SPI_DMA_CH_AUTO);
  ESP_LOGI(TAG, "spi_bus_init = %d", ret);
  assert(ret == ESP_OK);

  spi_device_interface_config_t devcfg = {.clock_speed_hz = 9000000, .mode = 0, .spics_io_num = nss, .queue_size = 7, .flags = 0, .pre_cb = NULL};
  ret                                  = spi_bus_add_device(HOST_ID, &devcfg, &SpiHandle);
  ESP_LOGI(TAG, "spi_bus_add_device = %d", ret);
  assert(ret == ESP_OK);
}


void spi_write_byte(uint8_t* Dataout, size_t DataLength) {
  spi_transaction_t SPITransaction;
  if(DataLength > 0) {
    memset(&SPITransaction, 0, sizeof(spi_transaction_t));
    SPITransaction.length    = DataLength * 8;
    SPITransaction.tx_buffer = Dataout;
    SPITransaction.rx_buffer = NULL;
    spi_device_transmit(SpiHandle, &SPITransaction);
  }
}


void spi_read_byte(uint8_t* Datain, uint8_t* Dataout, size_t DataLength) {
  spi_transaction_t SPITransaction;
  if(DataLength > 0) {
    memset(&SPITransaction, 0, sizeof(spi_transaction_t));
    SPITransaction.length    = DataLength * 8;
    SPITransaction.tx_buffer = Dataout;
    SPITransaction.rx_buffer = Datain;
    spi_device_transmit(SpiHandle, &SPITransaction);
  }
}


int16_t LoRaBegin(uint32_t frequencyInHz, int8_t txPowerInDbm, float tcxoVoltage, bool useRegulatorLDO) {
  if(txPowerInDbm > 22) txPowerInDbm = 22;
  if(txPowerInDbm < -3) txPowerInDbm = -3;

  /* Сбрасываем модуль LoRa */
  vTaskDelay(pdMS_TO_TICKS(10));
  gpio_set_level(SX126x_RESET, 0);
  vTaskDelay(pdMS_TO_TICKS(20));
  gpio_set_level(SX126x_RESET, 1);
  vTaskDelay(pdMS_TO_TICKS(10));
  WaitForIdle(BUSY_WAIT, "Reset", true);

  /* Читаем */
  uint8_t wk[2];
  ReadRegister(SX126X_REG_LORA_SYNC_WORD_MSB, wk, 2);  // 0x0740
  uint16_t syncWord = (wk[0] << 8) + wk[1];
  ESP_LOGI(TAG, "Sync Word = 0x%x", syncWord);
  if(syncWord != SX126X_SYNC_WORD_PUBLIC && syncWord != SX126X_SYNC_WORD_PRIVATE) {
    ESP_LOGE(TAG, "SX126x Error, Maybe No SPI Connection");
    return ERR_INVALID_MODE;
  }

  ESP_LOGI(TAG, "SX126x Installed");
  SetStandby(SX126X_STANDBY_RC);

  /* SetDio2AsRfSwitchCtrl */
  WriteCommand(SX126X_CMD_SET_DIO2_AS_RF_SWITCH_CTRL, &(uint8_t) {true}, 1);  // 0x9D

  /* Устанавливаем TCXO, если требуется (SetDio3AsTcxoCtrl) */
  ESP_LOGI(TAG, "tcxoVoltage = %f", tcxoVoltage);
  if(tcxoVoltage > 0.0) {
    uint8_t buf_tcxo[4];
    if(fabs(tcxoVoltage - 1.6) <= 0.001) {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_1_6;
    } else if(fabs(tcxoVoltage - 1.7) <= 0.001) {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_1_7;
    } else if(fabs(tcxoVoltage - 1.8) <= 0.001) {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_1_8;
    } else if(fabs(tcxoVoltage - 2.2) <= 0.001) {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_2_2;
    } else if(fabs(tcxoVoltage - 2.4) <= 0.001) {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_2_4;
    } else if(fabs(tcxoVoltage - 2.7) <= 0.001) {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_2_7;
    } else if(fabs(tcxoVoltage - 3.0) <= 0.001) {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_3_0;
    } else {
      buf_tcxo[0] = SX126X_DIO3_OUTPUT_3_3;
    }
    uint32_t delayValue = (float) RADIO_TCXO_SETUP_TIME / 15.625;
    buf_tcxo[1]         = (uint8_t) ((delayValue >> 16) & 0xFF);
    buf_tcxo[2]         = (uint8_t) ((delayValue >> 8) & 0xFF);
    buf_tcxo[3]         = (uint8_t) (delayValue & 0xFF);
    WriteCommand(SX126X_CMD_SET_DIO3_AS_TCXO_CTRL, buf_tcxo, 4);  // 0x97
  }

  /* Передаем калибровачные параметры */
  WriteCommand(SX126X_CMD_CALIBRATE,
               &(uint8_t) {SX126X_CALIBRATE_IMAGE_ON | SX126X_CALIBRATE_ADC_BULK_P_ON | SX126X_CALIBRATE_ADC_BULK_N_ON | SX126X_CALIBRATE_ADC_PULSE_ON |
                           SX126X_CALIBRATE_PLL_ON | SX126X_CALIBRATE_RC13M_ON | SX126X_CALIBRATE_RC64K_ON},
               1);



  /* Устанавливаем режим регулятора */
  ESP_LOGI(TAG, "useRegulatorLDO = %d", useRegulatorLDO);
  if(useRegulatorLDO) {
    SetRegulatorMode(SX126X_REGULATOR_LDO);   /* Режим регулятора: LDO */
  } else {
    SetRegulatorMode(SX126X_REGULATOR_DC_DC); /* Режим регулятора: DC-DC */
  }

  /* /Установка BufferBaseAddress */
  uint8_t buf_ba[2];
  buf_ba[0] = 0;
  buf_ba[1] = 0;
  WriteCommand(SX126X_CMD_SET_BUFFER_BASE_ADDRESS, buf_ba, 2);  // 0x8F

  /* Оптимальные настройки PA +22 дБм */
  uint8_t buf_pa[4];
  buf_pa[0] = 0x04;
  buf_pa[1] = 0x07;
  buf_pa[2] = 0x00;
  buf_pa[3] = 0x01;
  WriteCommand(SX126X_CMD_SET_PA_CONFIG, buf_pa, 4);  // 0x95

  /* Ограничение тока (ток 60 мА для всего устройства, максимальный 140 мА) */
  WriteRegister(SX126X_REG_OCP_CONFIGURATION, (uint8_t[]) {(uint8_t) (60.0 / 2.5)}, 1); /* 0x08E7 */

  /* Установка мощности */
  uint8_t buf_pwr[2];
  if(txPowerInDbm > 22) {
    txPowerInDbm = 22;
  } else if(txPowerInDbm < -3) {
    txPowerInDbm = -3;
  }
  buf_pwr[0] = txPowerInDbm;
  buf_pwr[1] = (uint8_t) SX126X_PA_RAMP_200U;
  WriteCommand(SX126X_CMD_SET_TX_PARAMS, buf_pwr, 2);  // 0x8E

  /* Установка рабочей частоты */
  uint8_t  buf_freq[4];
  uint32_t freq = 0;
  uint8_t  calFreq[2];
  if(frequencyInHz > 900000000) {
    calFreq[0] = 0xE1;
    calFreq[1] = 0xE9;
  } else if(frequencyInHz > 850000000) {
    calFreq[0] = 0xD7;
    calFreq[1] = 0xDB;
  } else if(frequencyInHz > 770000000) {
    calFreq[0] = 0xC1;
    calFreq[1] = 0xC5;
  } else if(frequencyInHz > 460000000) {
    calFreq[0] = 0x75;
    calFreq[1] = 0x81;
  } else if(frequencyInHz > 425000000) {
    calFreq[0] = 0x6B;
    calFreq[1] = 0x6F;
  }
  WriteCommand(SX126X_CMD_CALIBRATE_IMAGE, calFreq, 2);  // 0x98
  freq        = (uint32_t) ((double) frequencyInHz / (double) FREQ_STEP);
  buf_freq[0] = (uint8_t) ((freq >> 24) & 0xFF);
  buf_freq[1] = (uint8_t) ((freq >> 16) & 0xFF);
  buf_freq[2] = (uint8_t) ((freq >> 8) & 0xFF);
  buf_freq[3] = (uint8_t) (freq & 0xFF);
  WriteCommand(SX126X_CMD_SET_RF_FREQUENCY, buf_freq, 4);  // 0x86

  return ERR_NONE;
}


void LoRaConfig(uint8_t spreadingFactor, uint8_t bandwidth, uint8_t codingRate, uint16_t preambleLength, uint8_t payloadLen, bool crcOn, bool invertIrq) {
  SetStopRxTimerOnPreambleDetect(false);

  /* Настройка SymbNumTimeout */
  uint8_t data = 0;
  WriteCommand(SX126X_CMD_SET_LORA_SYMB_NUM_TIMEOUT, &data, 1);  // 0xA0

  /* Настройка типа пакета (SX126x.ModulationParams.PacketType : MODEM_LORA) */
  WriteCommand(SX126X_CMD_SET_PACKET_TYPE, &(uint8_t) {SX126X_PACKET_TYPE_LORA}, 1);  // 0x01


  /* Настройка параметров модуляции */
  uint8_t ldro = 0; /* LowDataRateOptimize ВЫКЛ */
  uint8_t mod_data[4];
  mod_data[0] = spreadingFactor;
  mod_data[1] = bandwidth;
  mod_data[2] = codingRate;
  mod_data[3] = ldro;
  WriteCommand(SX126X_CMD_SET_MODULATION_PARAMS, mod_data, 4);  // 0x8B

  /* Настройка параметров пакета */
  PacketParams[0] = (preambleLength >> 8) & 0xFF;
  PacketParams[1] = preambleLength;
  if(payloadLen) {
    PacketParams[2] = 0x01; /* Пакет фиксированной длины (неявный заголовок) */
    PacketParams[3] = payloadLen;
  } else {
    PacketParams[2] = 0x00; /* Пакет переменной длины (явный заголовок) */
    PacketParams[3] = 0xFF;
  }

  PacketParams[4] = SX126X_LORA_CRC_OFF;
  if(crcOn) PacketParams[4] = SX126X_LORA_CRC_ON;

  PacketParams[5] = 0x00;               /* Стандартная настройка сигналов LoRa I и Q */
  if(invertIrq) PacketParams[5] = 0x01; /* Настройка инвертированных сигналов LoRa I и Q */

  /* Устанавливаем правильную конфигурацию IQ */
  uint8_t iqConfigCurrent = 0;
  ReadRegister(SX126X_REG_IQ_POLARITY_SETUP, &iqConfigCurrent, 1);        // 0x0736
  iqConfigCurrent |= 0x04;                                                /* Стандартная полярность IQ */
  if(PacketParams[5] == SX126X_LORA_IQ_INVERTED) iqConfigCurrent &= 0xFB; /* Инверсная полярность IQ */

  WriteRegister(SX126X_REG_IQ_POLARITY_SETUP, &iqConfigCurrent, 1);       // 0x0736

  /* Отправляем пакет */
  WriteCommand(SX126X_CMD_SET_PACKET_PARAMS, PacketParams, 6);  // 0x8C

  /* Настройка прерываний DIO */
  uint8_t buf[8];
  buf[0] = (uint8_t) ((SX126X_IRQ_ALL >> 8) & 0x00FF);  /* Все прерывания включены */
  buf[1] = (uint8_t) (SX126X_IRQ_ALL & 0x00FF);
  buf[2] = (uint8_t) ((SX126X_IRQ_NONE >> 8) & 0x00FF); /* Прерывания на DIO1 */
  buf[3] = (uint8_t) (SX126X_IRQ_NONE & 0x00FF);
  buf[4] = (uint8_t) ((SX126X_IRQ_NONE >> 8) & 0x00FF); /* Прерывания на DIO2 */
  buf[5] = (uint8_t) (SX126X_IRQ_NONE & 0x00FF);
  buf[6] = (uint8_t) ((SX126X_IRQ_NONE >> 8) & 0x00FF); /* Прерывания на DIO3 */
  buf[7] = (uint8_t) (SX126X_IRQ_NONE & 0x00FF);
  WriteCommand(SX126X_CMD_SET_DIO_IRQ_PARAMS, buf, 8);  // 0x08

  /* Состояние не получено тайм-аут */
  SetRx(0xFFFFFF);
}


void LoRaDebugPrint(bool enable) { debugPrint = enable; }

/* Прием данных */
uint8_t LoRaReceive(uint8_t* pData, int16_t len) {
  uint8_t  rxLen   = 0;
  uint16_t irqRegs = GetIrqStatus();
  if(irqRegs & SX126X_IRQ_RX_DONE) {
    // ClearIrqStatus(SX126X_IRQ_RX_DONE);
    ClearIrqStatus(SX126X_IRQ_ALL);
    rxLen = ReadBuffer(pData, len);
  }
  return rxLen;
}

/* Передача данных */
bool LoRaSend(uint8_t* pData, int16_t len, uint8_t mode) {
  uint16_t irqStatus;
  bool     rv = false;

  if(txActive == false) {
    txActive = true;
    if(PacketParams[2] == 0x00) PacketParams[3] = len;            /* Пакет переменной длины (явный заголовок) */

    WriteCommand(SX126X_CMD_SET_PACKET_PARAMS, PacketParams, 6);  // 0x8C

    // ClearIrqStatus(SX126X_IRQ_TX_DONE | SX126X_IRQ_TIMEOUT);
    ClearIrqStatus(SX126X_IRQ_ALL);

    WriteBuffer(pData, len);
    SetTx(1000);

    if(mode & SX126x_TXMODE_SYNC) {
      irqStatus = GetIrqStatus();
      while((!(irqStatus & SX126X_IRQ_TX_DONE)) && (!(irqStatus & SX126X_IRQ_TIMEOUT))) {
        vTaskDelay(pdMS_TO_TICKS(1));
        irqStatus = GetIrqStatus();
      }
      if(debugPrint) {
        ESP_LOGI(TAG, "irqStatus=0x%x", irqStatus);
        if(irqStatus & SX126X_IRQ_TX_DONE) ESP_LOGI(TAG, "SX126X_IRQ_TX_DONE");
        if(irqStatus & SX126X_IRQ_TIMEOUT) ESP_LOGI(TAG, "SX126X_IRQ_TIMEOUT");
      }
      txActive = false;
      SetRx(0xFFFFFF);
      if(irqStatus & SX126X_IRQ_TX_DONE) rv = true;
    } else {
      rv = true;
    }
  }
  if(debugPrint) ESP_LOGI(TAG, "Send rv = 0x%x", rv);
  return rv;
}


void GetPacketStatus(int8_t* rssiPacket, int8_t* snrPacket) {
  uint8_t buf[4];
  ReadCommand(SX126X_CMD_GET_PACKET_STATUS, buf, 4);  // 0x14
  *rssiPacket = (buf[3] >> 1) * -1;
  (buf[2] < 128) ? (*snrPacket = buf[2] >> 2) : (*snrPacket = ((buf[2] - 256) >> 2));
}


void Wakeup(void) { GetStatus(); }


void SetStandby(uint8_t mode) {
  uint8_t data = mode;
  WriteCommand(SX126X_CMD_SET_STANDBY, &data, 1);  // 0x80
}


uint8_t GetStatus(void) {
  uint8_t rv;
  ReadCommand(SX126X_CMD_GET_STATUS, &rv, 1);  // 0xC0
  return rv;
}



void SetRegulatorMode(uint8_t mode) {
  uint8_t data = mode;
  WriteCommand(SX126X_CMD_SET_REGULATOR_MODE, &data, 1);  // 0x96
}


void SetStopRxTimerOnPreambleDetect(bool enable) {
  ESP_LOGI(TAG, "SetStopRxTimerOnPreambleDetect enable=%d", enable);
  // uint8_t data = (uint8_t)enable;
  uint8_t data = 0;
  if(enable) data = 1;
  WriteCommand(SX126X_CMD_STOP_TIMER_ON_PREAMBLE, &data, 1);  // 0x9F
}



uint16_t GetIrqStatus(void) {
  uint8_t data[3];
  ReadCommand(SX126X_CMD_GET_IRQ_STATUS, data, 3);  // 0x12
  return (data[1] << 8) | data[2];
}


void ClearIrqStatus(uint16_t irq) {
  uint8_t buf[2];
  buf[0] = (uint8_t) (((uint16_t) irq >> 8) & 0x00FF);
  buf[1] = (uint8_t) ((uint16_t) irq & 0x00FF);
  WriteCommand(SX126X_CMD_CLEAR_IRQ_STATUS, buf, 2);  // 0x02
}


void SetRx(uint32_t timeout) {
  if(debugPrint) ESP_LOGI(TAG, "SetRx Timeout = %" PRIu32, timeout);
  SetStandby(SX126X_STANDBY_RC);
  uint8_t buf[3];
  buf[0] = (uint8_t) ((timeout >> 16) & 0xFF);
  buf[1] = (uint8_t) ((timeout >> 8) & 0xFF);
  buf[2] = (uint8_t) (timeout & 0xFF);
  WriteCommand(SX126X_CMD_SET_RX, buf, 3);  // 0x82
  for(int retry = 0; retry < 10; retry++) {
    if((GetStatus() & 0x70) == 0x50) break;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  if((GetStatus() & 0x70) != 0x50) {
    ESP_LOGE(TAG, "SetRx Illegal Status");
    LoRaError(ERR_INVALID_SETRX_STATE);
  }
}


void SetTx(uint32_t timeoutInMs) {
  if(debugPrint) ESP_LOGI(TAG, "SetTx TimeoutInMs = %" PRIu32, timeoutInMs);
  SetStandby(SX126X_STANDBY_RC);
  uint8_t  buf[3];
  uint32_t tout = timeoutInMs;
  if(timeoutInMs != 0) {
    uint32_t timeoutInUs = timeoutInMs * 1000;
    tout                 = (uint32_t) (timeoutInUs / 0.015625);
  }
  if(debugPrint) ESP_LOGI(TAG, "SetTx timeoutInMs = %" PRIu32 " tout = %" PRIu32, timeoutInMs, tout);
  buf[0] = (uint8_t) ((tout >> 16) & 0xFF);
  buf[1] = (uint8_t) ((tout >> 8) & 0xFF);
  buf[2] = (uint8_t) (tout & 0xFF);
  WriteCommand(SX126X_CMD_SET_TX, buf, 3);  // 0x83
  for(int retry = 0; retry < 10; retry++) {
    if((GetStatus() & 0x70) == 0x60) break;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  if((GetStatus() & 0x70) != 0x60) {
    ESP_LOGE(TAG, "SetTx Illegal Status");
    LoRaError(ERR_INVALID_SETTX_STATE);
  }
}


bool WaitForIdle(unsigned long timeout, char* text, bool stop) {
  bool       ret   = true;
  TickType_t start = xTaskGetTickCount();
  vTaskDelay(pdMS_TO_TICKS(1));
  while(xTaskGetTickCount() - start < (timeout / portTICK_PERIOD_MS)) {
    if(gpio_get_level(SX126x_BUSY) == 0) break;
    vTaskDelay(pdMS_TO_TICKS(1));
  }
  if(gpio_get_level(SX126x_BUSY)) {
    if(stop) {
      ESP_LOGE(TAG, "WaitForIdle Timeout text=%s timeout=%lu start=%" PRIu32, text, timeout, start);
      LoRaError(ERR_IDLE_TIMEOUT);
    } else {
      ESP_LOGW(TAG, "WaitForIdle Timeout text=%s timeout=%lu start=%" PRIu32, text, timeout, start);
      ret = false;
    }
  }
  return ret;
}


uint8_t ReadBuffer(uint8_t* rxData, int16_t rxDataLen) {
  uint8_t offset        = 0;
  uint8_t payloadLength = 0;
  uint8_t buf_status[3];
  ReadCommand(SX126X_CMD_GET_RX_BUFFER_STATUS, buf_status, 3);  // 0x13
  payloadLength = buf_status[1];
  offset        = buf_status[2];
  if(payloadLength > rxDataLen) {
    ESP_LOGW(TAG, "ReadBuffer rxDataLen too small. Payload Length = %d rxDataLen = %d", payloadLength, rxDataLen);
    return 0;
  }

  WaitForIdle(BUSY_WAIT, "start ReadBuffer", true);

  uint8_t* buf;
  buf = malloc(payloadLength + 3);
  if(buf != NULL) {
    buf[0] = SX126X_CMD_READ_BUFFER; /* 0x1E */
    buf[1] = offset;                 /* Смещение в RX FIFO */
    buf[2] = SX126X_CMD_NOP;
    memset(&buf[3], SX126X_CMD_NOP, payloadLength);
    spi_read_byte(buf, buf, payloadLength + 3);
    memcpy(rxData, &buf[3], payloadLength);
    free(buf);
  } else {
    ESP_LOGE(TAG, "ReadBuffer malloc fail");
    payloadLength = 0;
  }

  WaitForIdle(BUSY_WAIT, "end ReadBuffer", false);

  return payloadLength;
}


void WriteBuffer(uint8_t* txData, int16_t txDataLen) {
  WaitForIdle(BUSY_WAIT, "start WriteBuffer", true);
  uint8_t* buf;
  buf = malloc(txDataLen + 2);
  if(buf != NULL) {
    buf[0] = SX126X_CMD_WRITE_BUFFER;  // 0x0E
    buf[1] = 0;                        // offset in tx fifo
    memcpy(&buf[2], txData, txDataLen);
    spi_write_byte(buf, txDataLen + 2);
    free(buf);
  } else {
    ESP_LOGE(TAG, "WriteBuffer malloc fail");
  }

  WaitForIdle(BUSY_WAIT, "end WriteBuffer", false);
}

/* Запись в регистр */
void WriteRegister(uint16_t reg, uint8_t* data, uint8_t numBytes) {
  WaitForIdle(BUSY_WAIT, "start WriteRegister", true);

  if(debugPrint) {
    ESP_LOGI(TAG, "WriteRegister: REG=0x%02x", reg);
    for(uint8_t n = 0; n < numBytes; n++) { ESP_LOGI(TAG, "DataOut: %02x ", data[n]); }
  }

  /* Начало передачи */
  uint8_t buf[16];
  buf[0] = SX126X_CMD_WRITE_REGISTER;
  buf[1] = (reg & 0xFF00) >> 8;
  buf[2] = reg & 0xff;
  memcpy(&buf[3], data, numBytes);
  spi_write_byte(buf, 3 + numBytes);

  WaitForIdle(BUSY_WAIT, "End WriteRegister", false);
}

/* Чтение регистра */
void ReadRegister(uint16_t reg, uint8_t* data, uint8_t numBytes) {
  WaitForIdle(BUSY_WAIT, "start ReadRegister", true);
  if(debugPrint) ESP_LOGI(TAG, "ReadRegister: REG = 0x%02x", reg);

  /* Начало передачи */
  uint8_t buf[16];
  memset(buf, SX126X_CMD_NOP, sizeof(buf));
  buf[0] = SX126X_CMD_READ_REGISTER;
  buf[1] = (reg & 0xFF00) >> 8;
  buf[2] = reg & 0xff;
  spi_read_byte(buf, buf, 4 + numBytes);
  memcpy(data, &buf[4], numBytes);
  if(debugPrint) {
    for(uint8_t n = 0; n < numBytes; n++) { ESP_LOGI(TAG, "DataIn: %02x ", data[n]); }
  }

  WaitForIdle(BUSY_WAIT, "end ReadRegister", false);
}

/* Запись команды с повтором */
void WriteCommand(uint8_t cmd, uint8_t* data, uint8_t numBytes) {
  uint8_t status;

  /* Проверка на превышение размера буфера */
  if(numBytes > 15) {
    ESP_LOGE(TAG, "Data Size Exceeds Buffer Limit");
    return;
  }

  for(int retry = 1; retry < 10; retry++) {
    WaitForIdle(BUSY_WAIT, "start WriteCommand", true);
    if(debugPrint) ESP_LOGI(TAG, "WriteCommand: CMD=0x%02x", cmd);

    /* Начало передачи */
    uint8_t buf[16];
    buf[0] = cmd;
    memcpy(&buf[1], data, numBytes);
    spi_read_byte(buf, buf, numBytes + 1);

    uint8_t cmd_status = buf[1] & 0xe;

    /* Обработка статусов */
    switch(cmd_status) {
      case SX126X_STATUS_CMD_TIMEOUT:
      case SX126X_STATUS_CMD_INVALID:
      case SX126X_STATUS_CMD_FAILED: status = cmd_status; break;

      case 0:
      case 7: status = SX126X_STATUS_SPI_FAILED; break;

      default:
        status = 0;  // Успех
        break;
    }

    WaitForIdle(BUSY_WAIT, "end WriteCommand", false);

    if(status == 0) break; /* Успех, выходим из цикла */

    ESP_LOGW(TAG, "WriteCommand status = %02x retry = %d", status, retry);
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  if(status != 0) {
    ESP_LOGE(TAG, "SPI Transaction Error: 0x%02x", status);
    LoRaError(ERR_SPI_TRANSACTION);
  }
}

/* Чтение команды */
void ReadCommand(uint8_t cmd, uint8_t* data, uint8_t numBytes) {
  bool stop = false;
  for(int retry = 0; retry < 10; retry++) {
    if(retry == 9) stop = true;
    bool ret = WaitForIdle(BUSY_WAIT, "Start ReadCommand", stop);
    if(ret == true) break;
    ESP_LOGW(TAG, "WaitForIdle fail retry=%d", retry);
    vTaskDelay(pdMS_TO_TICKS(1));
  }
  if(debugPrint) ESP_LOGI(TAG, "ReadCommand: CMD=0x%02x", cmd);
  uint8_t buf[16];
  memset(buf, SX126X_CMD_NOP, sizeof(buf));
  buf[0] = cmd;
  spi_read_byte(buf, buf, 1 + numBytes);
  if(data != NULL && numBytes) memcpy(data, &buf[1], numBytes);
  vTaskDelay(pdMS_TO_TICKS(1));
  WaitForIdle(BUSY_WAIT, "end ReadCommand", false);
}

#endif