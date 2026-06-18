// *****************************************************************************
/* Included Files */

#include "driver.h"

#if defined(CONFIG_USE_MCP2518FD)

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <freertos/queue.h>
#include <string.h>

#include "../../common/common.h"
#include "../../core/system_console/system_console.h"
#include "../../interfaces/interfaces.h"
#include "defines.h"
#include "register.h"

// *****************************************************************************
/* Defines */
#define CRCBASE                   0xFFFF
#define CRCUPPER                  1
#define SPI_DEFAULT_BUFFER_LENGTH 128

// *****************************************************************************
/* Variables */

/* Обратный порядок битов в байте */
const uint8_t BitReverseTable256[256] = {
    0x00, 0x80, 0x40, 0xC0, 0x20, 0xA0, 0x60, 0xE0, 0x10, 0x90, 0x50, 0xD0, 0x30, 0xB0, 0x70, 0xF0, 0x08, 0x88, 0x48, 0xC8, 0x28, 0xA8, 0x68, 0xE8, 0x18, 0x98,
    0x58, 0xD8, 0x38, 0xB8, 0x78, 0xF8, 0x04, 0x84, 0x44, 0xC4, 0x24, 0xA4, 0x64, 0xE4, 0x14, 0x94, 0x54, 0xD4, 0x34, 0xB4, 0x74, 0xF4, 0x0C, 0x8C, 0x4C, 0xCC,
    0x2C, 0xAC, 0x6C, 0xEC, 0x1C, 0x9C, 0x5C, 0xDC, 0x3C, 0xBC, 0x7C, 0xFC, 0x02, 0x82, 0x42, 0xC2, 0x22, 0xA2, 0x62, 0xE2, 0x12, 0x92, 0x52, 0xD2, 0x32, 0xB2,
    0x72, 0xF2, 0x0A, 0x8A, 0x4A, 0xCA, 0x2A, 0xAA, 0x6A, 0xEA, 0x1A, 0x9A, 0x5A, 0xDA, 0x3A, 0xBA, 0x7A, 0xFA, 0x06, 0x86, 0x46, 0xC6, 0x26, 0xA6, 0x66, 0xE6,
    0x16, 0x96, 0x56, 0xD6, 0x36, 0xB6, 0x76, 0xF6, 0x0E, 0x8E, 0x4E, 0xCE, 0x2E, 0xAE, 0x6E, 0xEE, 0x1E, 0x9E, 0x5E, 0xDE, 0x3E, 0xBE, 0x7E, 0xFE, 0x01, 0x81,
    0x41, 0xC1, 0x21, 0xA1, 0x61, 0xE1, 0x11, 0x91, 0x51, 0xD1, 0x31, 0xB1, 0x71, 0xF1, 0x09, 0x89, 0x49, 0xC9, 0x29, 0xA9, 0x69, 0xE9, 0x19, 0x99, 0x59, 0xD9,
    0x39, 0xB9, 0x79, 0xF9, 0x05, 0x85, 0x45, 0xC5, 0x25, 0xA5, 0x65, 0xE5, 0x15, 0x95, 0x55, 0xD5, 0x35, 0xB5, 0x75, 0xF5, 0x0D, 0x8D, 0x4D, 0xCD, 0x2D, 0xAD,
    0x6D, 0xED, 0x1D, 0x9D, 0x5D, 0xDD, 0x3D, 0xBD, 0x7D, 0xFD, 0x03, 0x83, 0x43, 0xC3, 0x23, 0xA3, 0x63, 0xE3, 0x13, 0x93, 0x53, 0xD3, 0x33, 0xB3, 0x73, 0xF3,
    0x0B, 0x8B, 0x4B, 0xCB, 0x2B, 0xAB, 0x6B, 0xEB, 0x1B, 0x9B, 0x5B, 0xDB, 0x3B, 0xBB, 0x7B, 0xFB, 0x07, 0x87, 0x47, 0xC7, 0x27, 0xA7, 0x67, 0xE7, 0x17, 0x97,
    0x57, 0xD7, 0x37, 0xB7, 0x77, 0xF7, 0x0F, 0x8F, 0x4F, 0xCF, 0x2F, 0xAF, 0x6F, 0xEF, 0x1F, 0x9F, 0x5F, 0xDF, 0x3F, 0xBF, 0x7F, 0xFF};

/* Таблица соответствия для расчета CRC */
const uint16_t crc16_table[256] = {
    0x0000, 0x8005, 0x800F, 0x000A, 0x801B, 0x001E, 0x0014, 0x8011, 0x8033, 0x0036, 0x003C, 0x8039, 0x0028, 0x802D, 0x8027, 0x0022, 0x8063, 0x0066, 0x006C,
    0x8069, 0x0078, 0x807D, 0x8077, 0x0072, 0x0050, 0x8055, 0x805F, 0x005A, 0x804B, 0x004E, 0x0044, 0x8041, 0x80C3, 0x00C6, 0x00CC, 0x80C9, 0x00D8, 0x80DD,
    0x80D7, 0x00D2, 0x00F0, 0x80F5, 0x80FF, 0x00FA, 0x80EB, 0x00EE, 0x00E4, 0x80E1, 0x00A0, 0x80A5, 0x80AF, 0x00AA, 0x80BB, 0x00BE, 0x00B4, 0x80B1, 0x8093,
    0x0096, 0x009C, 0x8099, 0x0088, 0x808D, 0x8087, 0x0082, 0x8183, 0x0186, 0x018C, 0x8189, 0x0198, 0x819D, 0x8197, 0x0192, 0x01B0, 0x81B5, 0x81BF, 0x01BA,
    0x81AB, 0x01AE, 0x01A4, 0x81A1, 0x01E0, 0x81E5, 0x81EF, 0x01EA, 0x81FB, 0x01FE, 0x01F4, 0x81F1, 0x81D3, 0x01D6, 0x01DC, 0x81D9, 0x01C8, 0x81CD, 0x81C7,
    0x01C2, 0x0140, 0x8145, 0x814F, 0x014A, 0x815B, 0x015E, 0x0154, 0x8151, 0x8173, 0x0176, 0x017C, 0x8179, 0x0168, 0x816D, 0x8167, 0x0162, 0x8123, 0x0126,
    0x012C, 0x8129, 0x0138, 0x813D, 0x8137, 0x0132, 0x0110, 0x8115, 0x811F, 0x011A, 0x810B, 0x010E, 0x0104, 0x8101, 0x8303, 0x0306, 0x030C, 0x8309, 0x0318,
    0x831D, 0x8317, 0x0312, 0x0330, 0x8335, 0x833F, 0x033A, 0x832B, 0x032E, 0x0324, 0x8321, 0x0360, 0x8365, 0x836F, 0x036A, 0x837B, 0x037E, 0x0374, 0x8371,
    0x8353, 0x0356, 0x035C, 0x8359, 0x0348, 0x834D, 0x8347, 0x0342, 0x03C0, 0x83C5, 0x83CF, 0x03CA, 0x83DB, 0x03DE, 0x03D4, 0x83D1, 0x83F3, 0x03F6, 0x03FC,
    0x83F9, 0x03E8, 0x83ED, 0x83E7, 0x03E2, 0x83A3, 0x03A6, 0x03AC, 0x83A9, 0x03B8, 0x83BD, 0x83B7, 0x03B2, 0x0390, 0x8395, 0x839F, 0x039A, 0x838B, 0x038E,
    0x0384, 0x8381, 0x0280, 0x8285, 0x828F, 0x028A, 0x829B, 0x029E, 0x0294, 0x8291, 0x82B3, 0x02B6, 0x02BC, 0x82B9, 0x02A8, 0x82AD, 0x82A7, 0x02A2, 0x82E3,
    0x02E6, 0x02EC, 0x82E9, 0x02F8, 0x82FD, 0x82F7, 0x02F2, 0x02D0, 0x82D5, 0x82DF, 0x02DA, 0x82CB, 0x02CE, 0x02C4, 0x82C1, 0x8243, 0x0246, 0x024C, 0x8249,
    0x0258, 0x825D, 0x8257, 0x0252, 0x0270, 0x8275, 0x827F, 0x027A, 0x826B, 0x026E, 0x0264, 0x8261, 0x0220, 0x8225, 0x822F, 0x022A, 0x823B, 0x023E, 0x0234,
    0x8231, 0x8213, 0x0216, 0x021C, 0x8219, 0x0208, 0x820D, 0x8207, 0x0202};

/* ********************************************************** */
/* Инициализация MCP2518FD в режиме CAN FD */
void Init_Driver() {
  /* Сброс и переход в режим конфигурации */
  if(MCP2518FD_Reset() != 0) fatal_error("Init MCP2518FD", "Reset Device");
  vTaskDelay(pdMS_TO_TICKS(25));

  uint8_t data[4];
  MCP2518FD_ReadByteArray(cREGADDR_CiCON, data, 4);
  // DEBUG_PRINT(LOG_DEBUG, "Before SetMode", "CiCON Reg: %02X %02X %02X %02X", data[0], data[1], data[2], data[3]);

  /* Переход в режим конфигурации модуля */
  if(MCP2518FD_SetOperationMode(CAN_CONFIGURATION_MODE) != 0) fatal_error("Init MCP2518FD", "Set Configuration Mode");
  CAN_OPERATION_MODE mode;
  uint8_t            attempts = 5;
  do {
    mode = MCP2518FD_GetOperationMode();
    vTaskDelay(pdMS_TO_TICKS(100));
  } while(mode != CAN_CONFIGURATION_MODE && --attempts > 0);

  MCP2518FD_ReadByteArray(cREGADDR_CiCON, data, 4);
  // DEBUG_PRINT(LOG_DEBUG, "After SetMode", "CiCON Reg: %02X %02X %02X %02X", data[0], data[1], data[2], data[3]);

  if(mode != CAN_CONFIGURATION_MODE) {
    DEBUG_PRINT(LOG_DEBUG, "MCP2518FD Get Operation Mode", "Mode: %d", mode);
    fatal_error("Init MCP2518FD", "Start Config Mode");
  }

  /* Включаем RAM и ECC */
  if(MCP2518FD_ECC_Enable() != 0) fatal_error("Init MCP2518FD", "ECC Enable");
  if(MCP2518FD_Init_RAM(0xFF) != 0) fatal_error("Init MCP2518FD", "RAM Init");

  /* Базовая конфигурация */
  CAN_CONFIG config;
  MCP2518FD_ResetConfigureObject(&config);
  config.IsoCrcEnable                  = 1; /* Включаем CRC для CAN FD */
  config.ProtocolExpectionEventDisable = 0; /* Включаем события протокола */
  config.BitRateSwitchDisable          = 0; /* Разрешаем переключение скоростей (CAN FD) */
  config.StoreInTEF                    = 0; /* Отключаем хранение в TEF */
  config.TXQEnable                     = 0; /* Отключаем Tx Queue (используем FIFO) */
  if(MCP2518FD_Configure(&config) != 0) fatal_error("Init MCP2518FD", "Control Config");

  /* Настройка FIFO передатчика */
  CAN_TX_FIFO_CONFIG txfConfig;
  MCP2518FD_TransmitChannelConfigureObjectReset(&txfConfig);
  txfConfig.FifoSize    = 7;
  txfConfig.PayLoadSize = CAN_PLSIZE_64;
  txfConfig.TxPriority  = 1;
  if(MCP2518FD_TransmitChannelConfigure(APP_TX_FIFO, &txfConfig) != 0) fatal_error("Init MCP2518FD", "Tx FIFO Config");

  /* Настройка FIFO приемника */
  CAN_RX_FIFO_CONFIG rxfConfig;
  MCP2518FD_ReceiveChannelConfigureObjectReset(&rxfConfig);
  rxfConfig.FifoSize    = 15;
  rxfConfig.PayLoadSize = CAN_PLSIZE_64;
  if(MCP2518FD_ReceiveChannelConfigure(APP_RX_FIFO, &rxfConfig) != 0) fatal_error("Init MCP2518FD", "Rx FIFO Config");

  /* Настройка фильтров (принимаем все сообщения) */
  CAN_FILTEROBJ_ID filterObj = {0};
  MCP2518FD_FilterObjectConfigure(CAN_FILTER0, &filterObj);

  CAN_MASKOBJ_ID maskObj = {0};
  MCP2518FD_FilterMaskConfigure(CAN_FILTER0, &maskObj);

  /* Связка FIFO и фильтра */
  MCP2518FD_FilterToFifoLink(CAN_FILTER0, APP_RX_FIFO, true);

  /* Настройка скорости */
  if(MCP2518FD_BitTimeConfigure(selectedBitTime, CAN_SSP_MODE_AUTO, CAN_SYSCLK_40M) != 0) fatal_error("Init MCP2518FD", "Set BitRate");

  /* Настройка прерываний передачи и приема */
  MCP2518FD_GpioModeConfigure(GPIO_MODE_INT, GPIO_MODE_INT);
  MCP2518FD_ModuleEventClear(CAN_ALL_EVENTS);
  MCP2518FD_TransmitChannelEventEnable(APP_TX_FIFO, CAN_TX_FIFO_NOT_FULL_EVENT);
  MCP2518FD_ReceiveChannelEventEnable(APP_RX_FIFO, CAN_RX_FIFO_NOT_EMPTY_EVENT);
  MCP2518FD_ModuleEventEnable(CAN_RX_EVENT | CAN_BUS_ERROR_EVENT | CAN_SYSTEM_ERROR_EVENT | CAN_RX_OVERFLOW_EVENT);

  uint8_t osc_byte;
  MCP2518FD_ReadByte(cREGADDR_CiINT + 3, &osc_byte);
  osc_byte |= 0x40;  // Bus Wake Up Interrupt Enable bit
  MCP2518FD_WriteByte(cREGADDR_CiINT + 3, osc_byte);
  MCP2518FD_ReadByte(cREGADDR_OSC, &osc_byte);
  osc_byte &= 0xF3;  // Enable Clock
  MCP2518FD_WriteByte(cREGADDR_OSC, osc_byte);
  vTaskDelay(pdMS_TO_TICKS(250));

  /* Установка режима Normal */
  if(MCP2518FD_SetOperationMode(CAN_NORMAL_MODE) != 0) fatal_error("Init MCP2518FD", "Set Normal Mode");
  vTaskDelay(pdMS_TO_TICKS(500));
  attempts = 50;
  do {
    mode = MCP2518FD_GetOperationMode();
    vTaskDelay(pdMS_TO_TICKS(50));
  } while(mode != CAN_NORMAL_MODE && --attempts > 0);
  if(mode != CAN_NORMAL_MODE) fatal_error("Init MCP2518FD", "Start Normal Mode");

  /* Диагностика */
  CAN_ERROR_STATE errorState;
  if(MCP2518FD_ErrorStateGet(&errorState) == 0) { /*DEBUG_PRINT(LOG_DEBUG, "Init MCP2518FD", "CAN FD State: 0x%02X", errorState);*/
  }
}

/* Универсальная функция для операций с MCP2518FD */
/* Создаем пакет для отправки по SPI и кладем в общую очередь SPI */
uint8_t MCP2518FD_Send_to_Queue(uint8_t command, uint16_t address, uint8_t* tx_data, uint16_t tx_size, uint8_t* rx_data, uint16_t rx_size) {
  if(CANFD_SPI_Handle == NULL) {
    DEBUG_PRINT(LOG_ERROR, "MCP2518FD_Send_to_Queue", "SPI Handle is NULL");
    return STATUS_ERR;
  }

  /* Определяем параметры инструкции */
  static const struct {
    const char* name;
    uint8_t     command;
    uint8_t     command_bits;
    uint8_t     address_bits;
  } commands[] = {
      {"RESET", cINSTRUCTION_RESET, 4, 12},         /* Сброс */
      {"READ", cINSTRUCTION_READ, 4, 12},           /* Чтение */
      {"READ_CRC", cINSTRUCTION_READ_CRC, 4, 12},   /* Чтение с CRC */
      {"WRITE", cINSTRUCTION_WRITE, 4, 12},         /* Запись */
      {"WRITE_CRC", cINSTRUCTION_WRITE_CRC, 4, 12}, /* Запись с CRC */
      {NULL, 0, 0, 0},                              /* Завершающий элемент */
  };

  /* Определяем параметры команды */
  const char* cmd_name     = "UNKNOWN";
  uint8_t     address_bits = 0;
  uint8_t     command_bits = 4; /* По умолчанию 4 бита для MCP2518FD */
  for(uint8_t i = 0; commands[i].name != NULL; i++) {
    if(commands[i].command == command) {
      cmd_name     = commands[i].name;
      address_bits = commands[i].address_bits;
      command_bits = commands[i].command_bits;
      break;
    }
  }

  /* Логирование */
  char msg[128];
  char data_preview[32] = "";
  if(tx_data != NULL && tx_size > 0) {
    snprintf(data_preview, sizeof(data_preview), "Data:");
    for(int i = 0; i < tx_size && i < 4; i++) {
      char temp[8];
      snprintf(temp, sizeof(temp), " %02X", tx_data[i]);
      strcat(data_preview, temp);
    }
    if(tx_size > 4) strcat(data_preview, " ...");
  }
  snprintf(msg, sizeof(msg), "%s (%02X) | Addr: %04X(%d) | Data: %s", cmd_name, command, address, address_bits, data_preview);
  // DEBUG_PRINT(LOG_DEBUG, "CANFD_SPI", "%s", msg);

  /* Создаем пакет для очереди */
  spi_device_t spi_device = {
      .data_rx      = rx_data,
      .data_tx      = tx_data,                   /* Только данные (без команды и адреса) */
      .length       = tx_size * 8 + rx_size * 8, /* Только данные в битах */
      .rx_len       = rx_size,
      .tx_len       = tx_size,
      .spi_handle   = CANFD_SPI_Handle,
      .semaphore    = CANFD_SPI_SemaphoreHandler,
      .command      = command,
      .address      = address,      /* Адрес для SPI_TRANS_VARIABLE_ADDR */
      .command_bits = command_bits, /* Всегда 8 бит команды */
      .address_bits = address_bits, /* Биты адреса (0, 8, 16, 24, 32) */
      .dummy_bits   = 0,
  };

  /* Отправляем в очередь */
  QueueHandle_t q = Get_SPI_Transmit_Queue(CONFIG_USE_MCP2518FD_HOST);
  if(xQueueSend(q, &spi_device, pdMS_TO_TICKS(100)) != pdPASS) {
    if(xQueueSend(q, &spi_device, pdMS_TO_TICKS(10)) != pdPASS) {
      DEBUG_PRINT(LOG_ERROR, "W25N01_Send_to_Queue", "Queue Persistently Full");
      return STATUS_ERR;
    }
  }

  /* Ждем завершения с таймаутом, соответствующим размеру передачи */
  uint32_t timeout_ms = 10 + (tx_size + rx_size) / 64;
  if(xSemaphoreTake(CANFD_SPI_SemaphoreHandler, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
    return STATUS_OK;
  } else {
    DEBUG_PRINT(LOG_ERROR, "MCP2518FD_Send_to_Queue", "SPI Timeout After %d ms", timeout_ms);
    return STATUS_ERR;
  }
}

/************************************************************************************/
/* Инициализация чип селекта MCP2518FD */
void MCP2518FD_IO_Init(void) {
  gpio_reset_pin(CONFIG_USE_MCP2518FD_CS_PIN);
  gpio_set_direction(CONFIG_USE_MCP2518FD_CS_PIN, GPIO_MODE_OUTPUT);
  gpio_set_pull_mode(CONFIG_USE_MCP2518FD_CS_PIN, GPIO_PULLUP_ENABLE);
  gpio_set_level(CONFIG_USE_MCP2518FD_CS_PIN, 1);
}

/* Reset */
int8_t MCP2518FD_Reset(void) { return (MCP2518FD_Send_to_Queue(cINSTRUCTION_RESET, 0x000, NULL, 0, NULL, 0) == STATUS_OK) ? 0 : -1; }

/* SPI Access Functions */
int8_t MCP2518FD_ReadByte(uint16_t address, uint8_t* rxd) {
  return (MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, rxd, 1) == STATUS_OK) ? 0 : -1;
}

int8_t MCP2518FD_WriteByte(uint16_t address, uint8_t txd) {
  return (MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, &txd, 1, NULL, 0) == STATUS_OK) ? 0 : -1;
}


int8_t MCP2518FD_ReadWord(uint16_t address, uint32_t* rxd) {
  uint8_t data[4];
  int8_t  result = (MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, data, 4) == STATUS_OK) ? 0 : -1;
  if(result == 0) { *rxd = ((uint32_t) data[0]) | ((uint32_t) data[1] << 8) | ((uint32_t) data[2] << 16) | ((uint32_t) data[3] << 24); }
  return result;
}

int8_t MCP2518FD_WriteWord(uint16_t address, uint32_t txd) {
  uint8_t data[4] = {(uint8_t) (txd & 0xFF), (uint8_t) ((txd >> 8) & 0xFF), (uint8_t) ((txd >> 16) & 0xFF), (uint8_t) ((txd >> 24) & 0xFF)};
  return (MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, data, 4, NULL, 0) == STATUS_OK) ? 0 : -1;
}


int8_t MCP2518FD_ReadHalfWord(uint16_t address, uint16_t* rxd) {
  uint8_t data[2];
  int8_t  result = (MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, data, 2) == STATUS_OK) ? 0 : -1;
  if(result == 0) { *rxd = ((uint16_t) data[0]) | ((uint16_t) data[1] << 8); }
  return result;
}

int8_t MCP2518FD_WriteHalfWord(uint16_t address, uint16_t txd) {
  uint8_t data[2] = {(uint8_t) (txd & 0xFF), (uint8_t) ((txd >> 8) & 0xFF)};
  return (MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, data, 2, NULL, 0) == STATUS_OK) ? 0 : -1;
}


int8_t MCP2518FD_ReadByteArray(uint16_t address, uint8_t* rxd, uint16_t nBytes) {
  if(nBytes == 0 || rxd == NULL) return 0;
  return (MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, rxd, nBytes) == STATUS_OK) ? 0 : -1;
}

int8_t MCP2518FD_WriteByteArray(uint16_t address, uint8_t* txd, uint16_t nBytes) {
  if(nBytes == 0 || txd == NULL) return 0;
  return (MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, txd, nBytes, NULL, 0) == STATUS_OK) ? 0 : -1;
}


int8_t MCP2518FD_ReadWordArray(uint16_t address, uint32_t* rxd, uint16_t nWords) {
  if(nWords == 0 || rxd == NULL) return 0;
  uint16_t nBytes    = nWords * 4;
  uint8_t* rx_buffer = malloc(nBytes);
  if(rx_buffer == NULL) return -1;
  int8_t result = (MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, rx_buffer, nBytes) == STATUS_OK) ? 0 : -1;
  if(result == 0) {
    for(uint16_t i = 0; i < nWords; i++) {
      rxd[i] = ((uint32_t) rx_buffer[i * 4]) | ((uint32_t) rx_buffer[i * 4 + 1] << 8) | ((uint32_t) rx_buffer[i * 4 + 2] << 16) |
               ((uint32_t) rx_buffer[i * 4 + 3] << 24);
    }
  }
  free(rx_buffer);
  return result;
}

int8_t MCP2518FD_WriteWordArray(uint16_t address, uint32_t* txd, uint16_t nWords) {
  if(nWords == 0 || txd == NULL) return 0;
  uint16_t nBytes    = nWords * 4;
  uint8_t* tx_buffer = malloc(nBytes);
  if(tx_buffer == NULL) return -1;

  /* Конвертируем слова в байты (little-endian) */
  for(uint16_t i = 0; i < nWords; i++) {
    tx_buffer[i * 4]     = (uint8_t) (txd[i] & 0xFF);
    tx_buffer[i * 4 + 1] = (uint8_t) ((txd[i] >> 8) & 0xFF);
    tx_buffer[i * 4 + 2] = (uint8_t) ((txd[i] >> 16) & 0xFF);
    tx_buffer[i * 4 + 3] = (uint8_t) ((txd[i] >> 24) & 0xFF);
  }
  int8_t result = (MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, tx_buffer, nBytes, NULL, 0) == STATUS_OK) ? 0 : -1;
  free(tx_buffer);
  return result;
}


// *****************************************************************************
/* Configuration */
int8_t MCP2518FD_Configure(CAN_CONFIG* config) {
  REG_CiCON ciCon;
  ciCon.word                             = canControlResetValues[cREGADDR_CiCON / 4];
  ciCon.bF.DNetFilterCount               = config->DNetFilterCount;
  ciCon.bF.IsoCrcEnable                  = config->IsoCrcEnable;
  ciCon.bF.ProtocolExceptionEventDisable = config->ProtocolExpectionEventDisable;
  ciCon.bF.WakeUpFilterEnable            = config->WakeUpFilterEnable;
  ciCon.bF.WakeUpFilterTime              = config->WakeUpFilterTime;
  ciCon.bF.BitRateSwitchDisable          = config->BitRateSwitchDisable;
  ciCon.bF.RestrictReTxAttempts          = config->RestrictReTxAttempts;
  ciCon.bF.EsiInGatewayMode              = config->EsiInGatewayMode;
  ciCon.bF.SystemErrorToListenOnly       = config->SystemErrorToListenOnly;
  ciCon.bF.StoreInTEF                    = config->StoreInTEF;
  ciCon.bF.TXQEnable                     = config->TXQEnable;
  ciCon.bF.TxBandWidthSharing            = config->TxBandWidthSharing;
  int8_t spiTransferError                = MCP2518FD_WriteWord(cREGADDR_CiCON, ciCon.word);
  return spiTransferError;
}

int8_t MCP2518FD_ResetConfigureObject(CAN_CONFIG* config) {
  REG_CiCON ciCon;
  ciCon.word                            = canControlResetValues[cREGADDR_CiCON / 4];
  config->DNetFilterCount               = ciCon.bF.DNetFilterCount;
  config->IsoCrcEnable                  = ciCon.bF.IsoCrcEnable;
  config->ProtocolExpectionEventDisable = ciCon.bF.ProtocolExceptionEventDisable;
  config->WakeUpFilterEnable            = ciCon.bF.WakeUpFilterEnable;
  config->WakeUpFilterTime              = ciCon.bF.WakeUpFilterTime;
  config->BitRateSwitchDisable          = ciCon.bF.BitRateSwitchDisable;
  config->RestrictReTxAttempts          = ciCon.bF.RestrictReTxAttempts;
  config->EsiInGatewayMode              = ciCon.bF.EsiInGatewayMode;
  config->SystemErrorToListenOnly       = ciCon.bF.SystemErrorToListenOnly;
  config->StoreInTEF                    = ciCon.bF.StoreInTEF;
  config->TXQEnable                     = ciCon.bF.TXQEnable;
  config->TxBandWidthSharing            = ciCon.bF.TxBandWidthSharing;
  return 0;
}


// *****************************************************************************
/* Режим работы */
CAN_OPERATION_MODE MCP2518FD_GetOperationMode(void) {
  /* CiCON.OPMOD[2:0] находятся в битах 2:0 регистра CiCON+2 */
  uint8_t d                = 0;
  int8_t  spiTransferError = MCP2518FD_ReadByte(cREGADDR_CiCON + 2, &d);
  if(spiTransferError) return CAN_INVALID_MODE;
  uint8_t mode_bits = (d >> 5) & 0x07;
  switch(mode_bits) {
    case 0: return CAN_NORMAL_MODE;             // 000
    case 1: return CAN_SLEEP_MODE;              // 001
    case 2: return CAN_INTERNAL_LOOPBACK_MODE;  // 010
    case 3: return CAN_LISTEN_ONLY_MODE;        // 011
    case 4: return CAN_CONFIGURATION_MODE;      // 100
    case 5: return CAN_EXTERNAL_LOOPBACK_MODE;  // 101
    case 6: return CAN_CLASSIC_MODE;            // 110
    case 7: return CAN_RESTRICTED_MODE;         // 111
    default: return CAN_INVALID_MODE;
  }
}

int8_t MCP2518FD_SetOperationMode(CAN_OPERATION_MODE opMode) {
  uint8_t current_opmod   = 0;
  uint8_t current_reqop   = 0;

  /* 1. Читаем текущий режим OPMOD из CiCON+2 (биты 7-5) */
  int8_t spiTransferError = MCP2518FD_ReadByte(cREGADDR_CiCON + 2, &current_opmod);
  if(spiTransferError) return -1;

  /* 2. Извлекаем текущий режим OPMOD[2:0] из битов 7-5 */
  uint8_t currentMode = (current_opmod >> 5) & 0x07;

  /* 3. Если уже в нужном режиме, выходим */
  if(currentMode == opMode) { return 0; }

  /* 4. Читаем текущее значение CiCON+3 чтобы не затереть другие биты */
  spiTransferError = MCP2518FD_ReadByte(cREGADDR_CiCON + 3, &current_reqop);
  if(spiTransferError) return -2;

  /* 5. Сохраняем все биты кроме REQOP[2:0] и устанавливаем новый режим */
  current_reqop &= ~0x07;            // Очищаем биты 2:0 (REQOP)
  current_reqop |= (opMode & 0x07);  // Устанавливаем новый REQOP в биты 2:0

  /* 6. Записываем обратно */
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_CiCON + 3, current_reqop);

  return spiTransferError ? -3 : 0;
}

// *****************************************************************************
/* CAN Transmit */
int8_t MCP2518FD_TransmitChannelConfigure(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_CONFIG* config) {
  int8_t        spiTransferError = 0;
  uint16_t      a                = 0;
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word             = canFifoResetValues[0];
  ciFifoCon.txBF.TxEnable    = 1;
  ciFifoCon.txBF.FifoSize    = config->FifoSize;
  ciFifoCon.txBF.PayLoadSize = config->PayLoadSize;
  ciFifoCon.txBF.TxAttempts  = config->TxAttempts;
  ciFifoCon.txBF.TxPriority  = config->TxPriority;
  ciFifoCon.txBF.RTREnable   = config->RTREnable;
  a                          = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  spiTransferError           = MCP2518FD_WriteWord(a, ciFifoCon.word);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelConfigureObjectReset(CAN_TX_FIFO_CONFIG* config) {
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word      = canFifoResetValues[0];
  config->RTREnable   = ciFifoCon.txBF.RTREnable;
  config->TxPriority  = ciFifoCon.txBF.TxPriority;
  config->TxAttempts  = ciFifoCon.txBF.TxAttempts;
  config->FifoSize    = ciFifoCon.txBF.FifoSize;
  config->PayLoadSize = ciFifoCon.txBF.PayLoadSize;
  return 0;
}

int8_t MCP2518FD_TransmitQueueConfigure(CAN_TX_QUEUE_CONFIG* config) {
  int8_t       spiTransferError = 0;
  uint16_t     a                = 0;
  REG_CiTXQCON ciFifoCon;
  ciFifoCon.word             = canFifoResetValues[0];
  ciFifoCon.txBF.TxEnable    = 1;
  ciFifoCon.txBF.FifoSize    = config->FifoSize;
  ciFifoCon.txBF.PayLoadSize = config->PayLoadSize;
  ciFifoCon.txBF.TxAttempts  = config->TxAttempts;
  ciFifoCon.txBF.TxPriority  = config->TxPriority;
  a                          = cREGADDR_CiTXQCON;
  spiTransferError           = MCP2518FD_WriteWord(a, ciFifoCon.word);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitQueueConfigureObjectReset(CAN_TX_QUEUE_CONFIG* config) {
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word      = canFifoResetValues[0];
  config->TxPriority  = ciFifoCon.txBF.TxPriority;
  config->TxAttempts  = ciFifoCon.txBF.TxAttempts;
  config->FifoSize    = ciFifoCon.txBF.FifoSize;
  config->PayLoadSize = ciFifoCon.txBF.PayLoadSize;
  return 0;
}

int8_t MCP2518FD_TransmitChannelLoad(CAN_FIFO_CHANNEL channel, CAN_TX_MSGOBJ* txObj, uint8_t* txd, uint32_t txdNumBytes, bool flush) {
  uint16_t                              a;
  uint32_t                              fifoReg[3];
  uint32_t                              dataBytesInObject;
  REG_CiFIFOCON                         ciFifoCon;
  __attribute__((unused)) REG_CiFIFOSTA ciFifoSta;
  REG_CiFIFOUA                          ciFifoUa;
  int8_t                                spiTransferError = 0;
  a                                                      = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  spiTransferError                                       = MCP2518FD_ReadWordArray(a, fifoReg, 3);
  if(spiTransferError) { return -1; }
  ciFifoCon.word = fifoReg[0];
  if(!ciFifoCon.txBF.TxEnable) { return -2; }
  dataBytesInObject = MCP2518FD_DlcToDataBytes((CAN_DLC) txObj->bF.ctrl.DLC);
  if(dataBytesInObject < txdNumBytes) { return -3; }
  ciFifoSta.word = fifoReg[1];
  ciFifoUa.word  = fifoReg[2];
#ifdef USERADDRESS_TIMES_FOUR
  a = 4 * ciFifoUa.bF.UserAddress;
#else
  a = ciFifoUa.bF.UserAddress;
#endif
  a += cRAMADDR_START;
  uint8_t txBuffer[MAX_MSG_SIZE];
  txBuffer[0] = txObj->byte[0];  // not using 'for' to reduce no of instructions
  txBuffer[1] = txObj->byte[1];
  txBuffer[2] = txObj->byte[2];
  txBuffer[3] = txObj->byte[3];
  txBuffer[4] = txObj->byte[4];
  txBuffer[5] = txObj->byte[5];
  txBuffer[6] = txObj->byte[6];
  txBuffer[7] = txObj->byte[7];
  uint8_t i;
  for(i = 0; i < txdNumBytes; i++) { txBuffer[i + 8] = txd[i]; }
  uint16_t n = 0;
  uint8_t  j = 0;
  if(txdNumBytes % 4) {
    n = 4 - (txdNumBytes % 4);
    i = txdNumBytes + 8;
    for(j = 0; j < n; j++) { txBuffer[i + 8 + j] = 0; }
  }
  spiTransferError = MCP2518FD_WriteByteArray(a, txBuffer, txdNumBytes + 8 + n);
  if(spiTransferError) { return -4; }
  spiTransferError = MCP2518FD_TransmitChannelUpdate(channel, flush);
  if(spiTransferError) { return -5; }
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelFlush(CAN_FIFO_CHANNEL channel) {
  uint8_t  d                = 0;
  uint16_t a                = 0;
  int8_t   spiTransferError = 0;
  a                         = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  a += 1;
  d                = 0x02;
  spiTransferError = MCP2518FD_WriteByte(a, d);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelStatusGet(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_STATUS* status) {
  uint16_t      a   = 0;
  uint32_t      sta = 0;
  uint32_t      fifoReg[2];
  REG_CiFIFOSTA ciFifoSta;
  REG_CiFIFOCON ciFifoCon;
  int8_t        spiTransferError = 0;
  a                              = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  spiTransferError               = MCP2518FD_ReadWordArray(a, fifoReg, 2);
  if(spiTransferError) { return -1; }
  ciFifoCon.word = fifoReg[0];
  ciFifoSta.word = fifoReg[1];
  sta            = ciFifoSta.byte[0];
  if(ciFifoCon.txBF.TxRequest) { sta |= CAN_TX_FIFO_TRANSMITTING; }
  *status = (CAN_TX_FIFO_STATUS) (sta & CAN_TX_FIFO_STATUS_MASK);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelReset(CAN_FIFO_CHANNEL channel) { return MCP2518FD_ReceiveChannelReset(channel); }

int8_t MCP2518FD_TransmitChannelUpdate(CAN_FIFO_CHANNEL channel, bool flush) {
  uint16_t      a;
  REG_CiFIFOCON ciFifoCon;
  int8_t        spiTransferError = 0;
  a                              = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET) + 1;  // Byte that contains FRESET
  ciFifoCon.word                 = 0;
  ciFifoCon.txBF.UINC            = 1;
  if(flush) { ciFifoCon.txBF.TxRequest = 1; }
  spiTransferError = MCP2518FD_WriteByte(a, ciFifoCon.byte[1]);
  if(spiTransferError) { return -1; }
  return spiTransferError;
}

int8_t MCP2518FD_TransmitRequestSet(CAN_TXREQ_CHANNEL txreq) {
  int8_t   spiTransferError = 0;
  uint32_t w                = txreq;
  spiTransferError          = MCP2518FD_WriteWord(cREGADDR_CiTXREQ, w);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitRequestGet(uint32_t* txreq) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadWord(cREGADDR_CiTXREQ, txreq);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelAbort(CAN_FIFO_CHANNEL channel) {
  uint16_t a;
  uint8_t  d;
  int8_t   spiTransferError = 0;
  a                         = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  a += 1;  // byte address of TXREQ
  d                = 0x00;
  spiTransferError = MCP2518FD_WriteByte(a, d);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitAbortAll(void) {
  uint8_t d;
  int8_t  spiTransferError = 0;
  spiTransferError         = MCP2518FD_ReadByte((cREGADDR_CiCON + 3), &d);
  if(spiTransferError) { return -1; }
  d |= 0x8;
  spiTransferError = MCP2518FD_WriteByte((cREGADDR_CiCON + 3), d);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TransmitBandWidthSharingSet(CAN_TX_BANDWITH_SHARING txbws) {
  uint8_t d                = 0;
  int8_t  spiTransferError = 0;
  spiTransferError         = MCP2518FD_ReadByte((cREGADDR_CiCON + 3), &d);
  if(spiTransferError) { return -1; }
  d &= 0x0f;
  d |= (txbws << 4);
  spiTransferError = MCP2518FD_WriteByte((cREGADDR_CiCON + 3), d);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}


// *****************************************************************************
/* CAN Receive */
int8_t MCP2518FD_FilterObjectConfigure(CAN_FILTER filter, CAN_FILTEROBJ_ID* id) {
  uint16_t     a;
  REG_CiFLTOBJ fObj;
  int8_t       spiTransferError = 0;
  fObj.word                     = 0;
  fObj.bF                       = *id;
  a                             = cREGADDR_CiFLTOBJ + (filter * CiFILTER_OFFSET);
  spiTransferError              = MCP2518FD_WriteWord(a, fObj.word);
  return spiTransferError;
}

int8_t MCP2518FD_FilterMaskConfigure(CAN_FILTER filter, CAN_MASKOBJ_ID* mask) {
  uint16_t   a;
  REG_CiMASK mObj;
  int8_t     spiTransferError = 0;
  mObj.word                   = 0;
  mObj.bF                     = *mask;
  a                           = cREGADDR_CiMASK + (filter * CiFILTER_OFFSET);
  spiTransferError            = MCP2518FD_WriteWord(a, mObj.word);
  return spiTransferError;
}

int8_t MCP2518FD_FilterToFifoLink(CAN_FILTER filter, CAN_FIFO_CHANNEL channel, bool enable) {
  uint16_t          a;
  REG_CiFLTCON_BYTE fCtrl;
  int8_t            spiTransferError = 0;
  if(enable) {
    fCtrl.bF.Enable = 1;
  } else {
    fCtrl.bF.Enable = 0;
  }
  fCtrl.bF.BufferPointer = channel;
  a                      = cREGADDR_CiFLTCON + filter;
  spiTransferError       = MCP2518FD_WriteByte(a, fCtrl.byte);
  return spiTransferError;
}

int8_t MCP2518FD_FilterEnable(CAN_FILTER filter) {
  uint16_t          a;
  REG_CiFLTCON_BYTE fCtrl;
  int8_t            spiTransferError = 0;
  a                                  = cREGADDR_CiFLTCON + filter;
  spiTransferError                   = MCP2518FD_ReadByte(a, &fCtrl.byte);
  if(spiTransferError) { return -1; }
  fCtrl.bF.Enable  = 1;
  spiTransferError = MCP2518FD_WriteByte(a, fCtrl.byte);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_FilterDisable(CAN_FILTER filter) {
  uint16_t          a;
  REG_CiFLTCON_BYTE fCtrl;
  int8_t            spiTransferError = 0;
  a                                  = cREGADDR_CiFLTCON + filter;
  spiTransferError                   = MCP2518FD_ReadByte(a, &fCtrl.byte);
  if(spiTransferError) { return -1; }
  fCtrl.bF.Enable  = 0;
  spiTransferError = MCP2518FD_WriteByte(a, fCtrl.byte);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_DeviceNetFilterCountSet(CAN_DNET_FILTER_SIZE dnfc) {
  uint8_t d                = 0;
  int8_t  spiTransferError = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_CiCON, &d);
  if(spiTransferError) { return -1; }
  d &= 0x1f;
  d |= dnfc;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_CiCON, d);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveChannelConfigure(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_CONFIG* config) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  if(channel == CAN_TXQUEUE_CH0) { return -100; }
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word                   = canFifoResetValues[0];
  ciFifoCon.rxBF.TxEnable          = 0;
  ciFifoCon.rxBF.FifoSize          = config->FifoSize;
  ciFifoCon.rxBF.PayLoadSize       = config->PayLoadSize;
  ciFifoCon.rxBF.RxTimeStampEnable = config->RxTimeStampEnable;
  a                                = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  spiTransferError                 = MCP2518FD_WriteWord(a, ciFifoCon.word);
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveChannelConfigureObjectReset(CAN_RX_FIFO_CONFIG* config) {
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word            = canFifoResetValues[0];
  config->FifoSize          = ciFifoCon.rxBF.FifoSize;
  config->PayLoadSize       = ciFifoCon.rxBF.PayLoadSize;
  config->RxTimeStampEnable = ciFifoCon.rxBF.RxTimeStampEnable;
  return 0;
}

int8_t MCP2518FD_ReceiveChannelStatusGet(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_STATUS* status) {
  uint16_t      a;
  REG_CiFIFOSTA ciFifoSta;
  int8_t        spiTransferError = 0;
  ciFifoSta.word                 = 0;
  a                              = cREGADDR_CiFIFOSTA + (channel * CiFIFO_OFFSET);
  spiTransferError               = MCP2518FD_ReadByte(a, &ciFifoSta.byte[0]);
  if(spiTransferError) { return -1; }
  *status = (CAN_RX_FIFO_STATUS) (ciFifoSta.byte[0] & 0x0F);
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveMessageGet(CAN_FIFO_CHANNEL channel, CAN_RX_MSGOBJ* rxObj, uint8_t* rxd, uint8_t nBytes) {
  uint8_t                               n = 0;
  uint8_t                               i = 0;
  uint16_t                              a;
  uint32_t                              fifoReg[3];
  REG_CiFIFOCON                         ciFifoCon;
  __attribute__((unused)) REG_CiFIFOSTA ciFifoSta;
  REG_CiFIFOUA                          ciFifoUa;
  int8_t                                spiTransferError = 0;
  a                                                      = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  spiTransferError                                       = MCP2518FD_ReadWordArray(a, fifoReg, 3);
  if(spiTransferError) { return -1; }
  ciFifoCon.word = fifoReg[0];
  if(ciFifoCon.txBF.TxEnable) { return -2; }
  ciFifoSta.word = fifoReg[1];
  ciFifoUa.word  = fifoReg[2];
#ifdef USERADDRESS_TIMES_FOUR
  a = 4 * ciFifoUa.bF.UserAddress;
#else
  a = ciFifoUa.bF.UserAddress;
#endif
  a += cRAMADDR_START;
  n = nBytes + 8;
  if(ciFifoCon.rxBF.RxTimeStampEnable) { n += 4; }
  if(n % 4) { n = n + 4 - (n % 4); }
  uint8_t ba[MAX_MSG_SIZE];
  if(n > MAX_MSG_SIZE) { n = MAX_MSG_SIZE; }
  spiTransferError = MCP2518FD_ReadByteArray(a, ba, n);
  if(spiTransferError) { return -3; }
  REG_t myReg;
  myReg.byte[0]  = ba[0];
  myReg.byte[1]  = ba[1];
  myReg.byte[2]  = ba[2];
  myReg.byte[3]  = ba[3];
  rxObj->word[0] = myReg.word;
  myReg.byte[0]  = ba[4];
  myReg.byte[1]  = ba[5];
  myReg.byte[2]  = ba[6];
  myReg.byte[3]  = ba[7];
  rxObj->word[1] = myReg.word;
  if(ciFifoCon.rxBF.RxTimeStampEnable) {
    myReg.byte[0]  = ba[8];
    myReg.byte[1]  = ba[9];
    myReg.byte[2]  = ba[10];
    myReg.byte[3]  = ba[11];
    rxObj->word[2] = myReg.word;
    for(i = 0; i < nBytes; i++) { rxd[i] = ba[i + 12]; }
  } else {
    rxObj->word[2] = 0;
    for(i = 0; i < nBytes; i++) { rxd[i] = ba[i + 8]; }
  }
  spiTransferError = MCP2518FD_ReceiveChannelUpdate(channel);
  if(spiTransferError) { return -4; }
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveChannelReset(CAN_FIFO_CHANNEL channel) {
  uint16_t      a = 0;
  REG_CiFIFOCON ciFifoCon;
  int8_t        spiTransferError = 0;
  a                              = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET) + 1;
  ciFifoCon.word                 = 0;
  ciFifoCon.rxBF.FRESET          = 1;
  spiTransferError               = MCP2518FD_WriteByte(a, ciFifoCon.byte[1]);
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveChannelUpdate(CAN_FIFO_CHANNEL channel) {
  uint16_t      a = 0;
  REG_CiFIFOCON ciFifoCon;
  int8_t        spiTransferError = 0;
  ciFifoCon.word                 = 0;
  a                              = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET) + 1;
  ciFifoCon.rxBF.UINC            = 1;
  spiTransferError               = MCP2518FD_WriteByte(a, ciFifoCon.byte[1]);
  return spiTransferError;
}

// *****************************************************************************
/* Transmit Event FIFO */
int8_t MCP2518FD_TefStatusGet(CAN_TEF_FIFO_STATUS* status) {
  int8_t       spiTransferError = 0;
  uint16_t     a                = 0;
  REG_CiTEFSTA ciTefSta;
  ciTefSta.word    = 0;
  a                = cREGADDR_CiTEFSTA;
  spiTransferError = MCP2518FD_ReadByte(a, &ciTefSta.byte[0]);
  if(spiTransferError) { return -1; }
  *status = (CAN_TEF_FIFO_STATUS) (ciTefSta.byte[0] & CAN_TEF_FIFO_STATUS_MASK);
  return spiTransferError;
}

int8_t MCP2518FD_TefMessageGet(CAN_TEF_MSGOBJ* tefObj) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  uint32_t fifoReg[3];
  uint8_t  n       = 0;
  a                = cREGADDR_CiTEFCON;
  spiTransferError = MCP2518FD_ReadWordArray(a, fifoReg, 3);
  if(spiTransferError) { return -1; }
  REG_CiTEFCON ciTefCon;
  ciTefCon.word = fifoReg[0];
  __attribute__((unused)) REG_CiTEFSTA ciTefSta;
  ciTefSta.word = fifoReg[1];
  REG_CiFIFOUA ciTefUa;
  ciTefUa.word = fifoReg[2];
#ifdef USERADDRESS_TIMES_FOUR
  a = 4 * ciTefUa.bF.UserAddress;
#else
  a = ciTefUa.bF.UserAddress;
#endif
  a += cRAMADDR_START;
  n = 8;
  if(ciTefCon.bF.TimeStampEnable) { n += 4; }
  uint8_t ba[12];
  spiTransferError = MCP2518FD_ReadByteArray(a, ba, n);
  if(spiTransferError) { return -2; }
  REG_t myReg;
  myReg.byte[0]   = ba[0];
  myReg.byte[1]   = ba[1];
  myReg.byte[2]   = ba[2];
  myReg.byte[3]   = ba[3];
  tefObj->word[0] = myReg.word;
  myReg.byte[0]   = ba[4];
  myReg.byte[1]   = ba[5];
  myReg.byte[2]   = ba[6];
  myReg.byte[3]   = ba[7];
  tefObj->word[1] = myReg.word;
  if(ciTefCon.bF.TimeStampEnable) {
    myReg.byte[0]   = ba[8];
    myReg.byte[1]   = ba[9];
    myReg.byte[2]   = ba[10];
    myReg.byte[3]   = ba[11];
    tefObj->word[2] = myReg.word;
  } else {
    tefObj->word[2] = 0;
  }
  spiTransferError = MCP2518FD_TefUpdate();
  if(spiTransferError) { return -3; }
  return spiTransferError;
}

int8_t MCP2518FD_TefReset(void) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTEFCON + 1;
  REG_CiTEFCON ciTefCon;
  ciTefCon.word      = 0;
  ciTefCon.bF.FRESET = 1;
  spiTransferError   = MCP2518FD_WriteByte(a, ciTefCon.byte[1]);
  return spiTransferError;
}

int8_t MCP2518FD_TefUpdate(void) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTEFCON + 1;
  REG_CiTEFCON ciTefCon;
  ciTefCon.word    = 0;
  ciTefCon.bF.UINC = 1;
  spiTransferError = MCP2518FD_WriteByte(a, ciTefCon.byte[1]);
  return spiTransferError;
}

int8_t MCP2518FD_TefConfigure(CAN_TEF_CONFIG* config) {
  int8_t       spiTransferError = 0;
  REG_CiTEFCON ciTefCon;
  ciTefCon.word               = canFifoResetValues[0];
  ciTefCon.bF.FifoSize        = config->FifoSize;
  ciTefCon.bF.TimeStampEnable = config->TimeStampEnable;
  spiTransferError            = MCP2518FD_WriteWord(cREGADDR_CiTEFCON, ciTefCon.word);
  return spiTransferError;
}

int8_t MCP2518FD_TefConfigureObjectReset(CAN_TEF_CONFIG* config) {
  REG_CiTEFCON ciTefCon;
  ciTefCon.word           = canFifoResetValues[0];
  config->FifoSize        = ciTefCon.bF.FifoSize;
  config->TimeStampEnable = ciTefCon.bF.TimeStampEnable;
  return 0;
}


// *****************************************************************************
/* Module Events */
int8_t MCP2518FD_ModuleEventGet(CAN_MODULE_EVENT* flags) {
  int8_t        spiTransferError = 0;
  REG_CiINTFLAG intFlags;
  intFlags.word    = 0;
  spiTransferError = MCP2518FD_ReadHalfWord(cREGADDR_CiINTFLAG, &intFlags.word);
  if(spiTransferError) { return -1; }
  *flags = (CAN_MODULE_EVENT) (intFlags.word & CAN_ALL_EVENTS);
  return spiTransferError;
}

int8_t MCP2518FD_ModuleEventEnable(CAN_MODULE_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiINTENABLE;
  REG_CiINTENABLE intEnables;
  intEnables.word  = 0;
  spiTransferError = MCP2518FD_ReadHalfWord(a, &intEnables.word);
  if(spiTransferError) { return -1; }
  intEnables.word |= (flags & CAN_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteHalfWord(a, intEnables.word);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_ModuleEventDisable(CAN_MODULE_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiINTENABLE;
  REG_CiINTENABLE intEnables;
  intEnables.word  = 0;
  spiTransferError = MCP2518FD_ReadHalfWord(a, &intEnables.word);
  if(spiTransferError) { return -1; }
  intEnables.word &= ~(flags & CAN_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteHalfWord(a, intEnables.word);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_ModuleEventClear(CAN_MODULE_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiINTFLAG;
  REG_CiINTFLAG intFlags;
  intFlags.word = 0;
  intFlags.word = CAN_ALL_EVENTS;
  intFlags.word &= ~flags;
  spiTransferError = MCP2518FD_WriteHalfWord(a, intFlags.word);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_ModuleEventRxCodeGet(CAN_RXCODE* rxCode) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  uint8_t  rxCodeByte       = 0;
  a                         = cREGADDR_CiVEC + 3;
  spiTransferError          = MCP2518FD_ReadByte(a, &rxCodeByte);
  if(spiTransferError) { return -1; }
  if((rxCodeByte < CAN_RXCODE_TOTAL_CHANNELS) || (rxCodeByte == CAN_RXCODE_NO_INT)) {
    *rxCode = (CAN_RXCODE) rxCodeByte;
  } else {
    *rxCode = CAN_RXCODE_RESERVED;
  }
  return spiTransferError;
}

int8_t MCP2518FD_ModuleEventTxCodeGet(CAN_TXCODE* txCode) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  uint8_t  txCodeByte       = 0;
  a                         = cREGADDR_CiVEC + 2;
  spiTransferError          = MCP2518FD_ReadByte(a, &txCodeByte);
  if(spiTransferError) { return -1; }
  if((txCodeByte < CAN_TXCODE_TOTAL_CHANNELS) || (txCodeByte == CAN_TXCODE_NO_INT)) {
    *txCode = (CAN_TXCODE) txCodeByte;
  } else {
    *txCode = CAN_TXCODE_RESERVED;  // shouldn't get here
  }
  return spiTransferError;
}

int8_t MCP2518FD_ModuleEventFilterHitGet(CAN_FILTER* filterHit) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  uint8_t  filterHitByte    = 0;
  a                         = cREGADDR_CiVEC + 1;
  spiTransferError          = MCP2518FD_ReadByte(a, &filterHitByte);
  if(spiTransferError) { return -1; }
  *filterHit = (CAN_FILTER) filterHitByte;
  return spiTransferError;
}

int8_t MCP2518FD_ModuleEventIcodeGet(CAN_ICODE* icode) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  uint8_t  icodeByte        = 0;
  a                         = cREGADDR_CiVEC;
  spiTransferError          = MCP2518FD_ReadByte(a, &icodeByte);
  if(spiTransferError) { return -1; }
  if((icodeByte < CAN_ICODE_RESERVED) && ((icodeByte < CAN_ICODE_TOTAL_CHANNELS) || (icodeByte >= CAN_ICODE_NO_INT))) {
    *icode = (CAN_ICODE) icodeByte;
  } else {
    *icode = CAN_ICODE_RESERVED;
  }
  return spiTransferError;
}


// *****************************************************************************
/* Transmit FIFO Events */
int8_t MCP2518FD_TransmitChannelEventGet(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_EVENT* flags) {
  int8_t        spiTransferError = 0;
  uint16_t      a                = 0;
  REG_CiFIFOSTA ciFifoSta;
  ciFifoSta.word   = 0;
  a                = cREGADDR_CiFIFOSTA + (channel * CiFIFO_OFFSET);
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoSta.byte[0]);
  if(spiTransferError) { return -1; }
  *flags = (CAN_TX_FIFO_EVENT) (ciFifoSta.byte[0] & CAN_TX_FIFO_ALL_EVENTS);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitEventGet(uint32_t* txif) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadWord(cREGADDR_CiTXIF, txif);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitEventAttemptGet(uint32_t* txatif) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadWord(cREGADDR_CiTXATIF, txatif);
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelIndexGet(CAN_FIFO_CHANNEL channel, uint8_t* idx) {
  int8_t        spiTransferError = 0;
  uint16_t      a                = 0;
  REG_CiFIFOSTA ciFifoSta;
  ciFifoSta.word   = 0;
  a                = cREGADDR_CiFIFOSTA + (channel * CiFIFO_OFFSET);
  spiTransferError = MCP2518FD_ReadWord(a, &ciFifoSta.word);
  if(spiTransferError) { return -1; }
  *idx = ciFifoSta.txBF.FifoIndex;
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelEventEnable(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word   = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoCon.byte[0]);
  if(spiTransferError) { return -1; }
  ciFifoCon.byte[0] |= (flags & CAN_TX_FIFO_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, ciFifoCon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelEventDisable(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word   = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoCon.byte[0]);
  if(spiTransferError) { return -1; }
  ciFifoCon.byte[0] &= ~(flags & CAN_TX_FIFO_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, ciFifoCon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TransmitChannelEventAttemptClear(CAN_FIFO_CHANNEL channel) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiFIFOSTA + (channel * CiFIFO_OFFSET);
  REG_CiFIFOSTA ciFifoSta;
  ciFifoSta.word   = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoSta.byte[0]);
  if(spiTransferError) { return -1; }
  ciFifoSta.byte[0] &= ~CAN_TX_FIFO_ATTEMPTS_EXHAUSTED_EVENT;
  spiTransferError = MCP2518FD_WriteByte(a, ciFifoSta.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}


// *****************************************************************************
/* Receive FIFO Events */
int8_t MCP2518FD_ReceiveChannelEventGet(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT* flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  if(channel == CAN_TXQUEUE_CH0) return -100;
  REG_CiFIFOSTA ciFifoSta;
  ciFifoSta.word   = 0;
  a                = cREGADDR_CiFIFOSTA + (channel * CiFIFO_OFFSET);
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoSta.byte[0]);
  if(spiTransferError) { return -1; }
  *flags = (CAN_RX_FIFO_EVENT) (ciFifoSta.byte[0] & CAN_RX_FIFO_ALL_EVENTS);
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveEventGet(uint32_t* rxif) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadWord(cREGADDR_CiRXIF, rxif);
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveEventOverflowGet(uint32_t* rxovif) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadWord(cREGADDR_CiRXOVIF, rxovif);
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveChannelIndexGet(CAN_FIFO_CHANNEL channel, uint8_t* idx) { return MCP2518FD_TransmitChannelIndexGet(channel, idx); }

int8_t MCP2518FD_ReceiveChannelEventEnable(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  if(channel == CAN_TXQUEUE_CH0) return -100;
  a = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word   = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoCon.byte[0]);
  if(spiTransferError) { return -1; }
  ciFifoCon.byte[0] |= (flags & CAN_RX_FIFO_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, ciFifoCon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveChannelEventDisable(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  if(channel == CAN_TXQUEUE_CH0) return -100;
  a = cREGADDR_CiFIFOCON + (channel * CiFIFO_OFFSET);
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word   = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoCon.byte[0]);
  if(spiTransferError) { return -1; }
  ciFifoCon.byte[0] &= ~(flags & CAN_RX_FIFO_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, ciFifoCon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_ReceiveChannelEventOverflowClear(CAN_FIFO_CHANNEL channel) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  if(channel == CAN_TXQUEUE_CH0) return -100;
  REG_CiFIFOSTA ciFifoSta;
  ciFifoSta.word   = 0;
  a                = cREGADDR_CiFIFOSTA + (channel * CiFIFO_OFFSET);
  spiTransferError = MCP2518FD_ReadByte(a, &ciFifoSta.byte[0]);
  if(spiTransferError) { return -1; }
  ciFifoSta.byte[0] &= ~(CAN_RX_FIFO_OVERFLOW_EVENT);
  spiTransferError = MCP2518FD_WriteByte(a, ciFifoSta.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}


// *****************************************************************************
/* Transmit Event FIFO Events */
int8_t MCP2518FD_TefEventGet(CAN_TEF_FIFO_EVENT* flags) {
  int8_t       spiTransferError = 0;
  uint16_t     a                = 0;
  REG_CiTEFSTA ciTefSta;
  ciTefSta.word    = 0;
  a                = cREGADDR_CiTEFSTA;
  spiTransferError = MCP2518FD_ReadByte(a, &ciTefSta.byte[0]);
  if(spiTransferError) { return -1; }
  *flags = (CAN_TEF_FIFO_EVENT) (ciTefSta.byte[0] & CAN_TEF_FIFO_ALL_EVENTS);
  return spiTransferError;
}

int8_t MCP2518FD_TefEventEnable(CAN_TEF_FIFO_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTEFCON;
  REG_CiTEFCON ciTefCon;
  ciTefCon.word    = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &ciTefCon.byte[0]);
  if(spiTransferError) { return -1; }
  ciTefCon.byte[0] |= (flags & CAN_TEF_FIFO_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, ciTefCon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TefEventDisable(CAN_TEF_FIFO_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTEFCON;
  REG_CiTEFCON ciTefCon;
  ciTefCon.word    = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &ciTefCon.byte[0]);
  if(spiTransferError) { return -1; }
  ciTefCon.byte[0] &= ~(flags & CAN_TEF_FIFO_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, ciTefCon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TefEventOverflowClear(void) {
  int8_t       spiTransferError = 0;
  uint16_t     a                = 0;
  REG_CiTEFSTA ciTefSta;
  ciTefSta.word    = 0;
  a                = cREGADDR_CiTEFSTA;
  spiTransferError = MCP2518FD_ReadByte(a, &ciTefSta.byte[0]);
  if(spiTransferError) { return -1; }
  ciTefSta.byte[0] &= ~(CAN_TEF_FIFO_OVERFLOW_EVENT);
  spiTransferError = MCP2518FD_WriteByte(a, ciTefSta.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}


// *****************************************************************************
/* Error Handling */
int8_t MCP2518FD_ErrorCountTransmitGet(uint8_t* tec) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTREC + 1;
  spiTransferError          = MCP2518FD_ReadByte(a, tec);
  return spiTransferError;
}

int8_t MCP2518FD_ErrorCountReceiveGet(uint8_t* rec) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTREC;
  spiTransferError          = MCP2518FD_ReadByte(a, rec);
  return spiTransferError;
}

int8_t MCP2518FD_ErrorStateGet(CAN_ERROR_STATE* flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTREC + 2;
  uint8_t f                 = 0;
  spiTransferError          = MCP2518FD_ReadByte(a, &f);
  if(spiTransferError) { return -1; }
  *flags = (CAN_ERROR_STATE) (f & CAN_ERROR_ALL);
  return spiTransferError;
}

int8_t MCP2518FD_ErrorCountStateGet(uint8_t* tec, uint8_t* rec, CAN_ERROR_STATE* flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiTREC;
  REG_CiTREC ciTrec;
  ciTrec.word      = 0;
  spiTransferError = MCP2518FD_ReadWord(a, &ciTrec.word);
  if(spiTransferError) { return -1; }
  *tec   = ciTrec.byte[1];
  *rec   = ciTrec.byte[0];
  *flags = (CAN_ERROR_STATE) (ciTrec.byte[2] & CAN_ERROR_ALL);
  return spiTransferError;
}

int8_t MCP2518FD_BusDiagnosticsGet(CAN_BUS_DIAGNOSTIC* bd) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CiBDIAG0;
  uint32_t w[2];
  spiTransferError = MCP2518FD_ReadWordArray(a, w, 2);
  if(spiTransferError) { return -1; }
  CAN_BUS_DIAGNOSTIC b;
  b.word[0] = w[0];
  b.word[1] = w[1];
  *bd       = b;
  return spiTransferError;
}

int8_t MCP2518FD_BusDiagnosticsClear(void) {
  int8_t  spiTransferError = 0;
  uint8_t a                = 0;
  a                        = cREGADDR_CiBDIAG0;
  uint32_t w[2];
  w[0]             = 0;
  w[1]             = 0;
  spiTransferError = MCP2518FD_WriteWordArray(a, w, 2);
  return spiTransferError;
}


// *****************************************************************************
/* ECC */
int8_t MCP2518FD_ECC_Enable(void) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_ECCCON, &d);
  if(spiTransferError) { return -1; }
  d |= 0x01;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_ECCCON, d);
  if(spiTransferError) { return -2; }
  return 0;
}

int8_t MCP2518FD_EccDisable(void) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_ECCCON, &d);
  if(spiTransferError) { return -1; }
  d &= ~0x01;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_ECCCON, d);
  if(spiTransferError) { return -2; }
  return 0;
}

int8_t MCP2518FD_EccEventGet(CAN_ECC_EVENT* flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  uint8_t  eccStatus        = 0;
  a                         = cREGADDR_ECCSTA;
  spiTransferError          = MCP2518FD_ReadByte(a, &eccStatus);
  if(spiTransferError) { return -1; }
  *flags = (CAN_ECC_EVENT) (eccStatus & CAN_ECC_ALL_EVENTS);
  return spiTransferError;
}

int8_t MCP2518FD_EccParitySet(uint8_t parity) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_WriteByte(cREGADDR_ECCCON + 1, parity);
  return spiTransferError;
}

int8_t MCP2518FD_EccParityGet(uint8_t* parity) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadByte(cREGADDR_ECCCON + 1, parity);
  return spiTransferError;
}

int8_t MCP2518FD_EccErrorAddressGet(uint16_t* a) {
  int8_t     spiTransferError = 0;
  REG_ECCSTA reg;
  spiTransferError = MCP2518FD_ReadWord(cREGADDR_ECCSTA, &reg.word);
  if(spiTransferError) { return -1; }
  *a = reg.bF.ErrorAddress;
  return spiTransferError;
}

int8_t MCP2518FD_EccEventEnable(CAN_ECC_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_ECCCON;
  uint8_t eccInterrupts     = 0;
  spiTransferError          = MCP2518FD_ReadByte(a, &eccInterrupts);
  if(spiTransferError) { return -1; }
  eccInterrupts |= (flags & CAN_ECC_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, eccInterrupts);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_EccEventDisable(CAN_ECC_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_ECCCON;
  uint8_t eccInterrupts     = 0;
  spiTransferError          = MCP2518FD_ReadByte(a, &eccInterrupts);
  if(spiTransferError) { return -1; }
  eccInterrupts &= ~(flags & CAN_ECC_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, eccInterrupts);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_EccEventClear(CAN_ECC_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_ECCSTA;
  uint8_t eccStat           = 0;
  spiTransferError          = MCP2518FD_ReadByte(a, &eccStat);
  if(spiTransferError) { return -1; }
  eccStat &= ~(flags & CAN_ECC_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, eccStat);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}


// *****************************************************************************
/* CRC */
int8_t MCP2518FD_CrcEventEnable(CAN_CRC_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CRC + 3;
  uint8_t crc;
  spiTransferError = MCP2518FD_ReadByte(a, &crc);
  if(spiTransferError) { return -1; }
  crc |= (flags & CAN_CRC_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, crc);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_CrcEventDisable(CAN_CRC_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CRC + 3;
  uint8_t crc;
  spiTransferError = MCP2518FD_ReadByte(a, &crc);
  if(spiTransferError) { return -1; }
  crc &= ~(flags & CAN_CRC_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, crc);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_CrcEventClear(CAN_CRC_EVENT flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CRC + 2;
  uint8_t crc;
  spiTransferError = MCP2518FD_ReadByte(a, &crc);
  if(spiTransferError) { return -1; }
  crc &= ~(flags & CAN_CRC_ALL_EVENTS);
  spiTransferError = MCP2518FD_WriteByte(a, crc);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_CrcEventGet(CAN_CRC_EVENT* flags) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_CRC + 2;
  uint8_t crc;
  spiTransferError = MCP2518FD_ReadByte(a, &crc);
  if(spiTransferError) { return -1; }
  *flags = (CAN_CRC_EVENT) (crc & CAN_CRC_ALL_EVENTS);
  return spiTransferError;
}

int8_t MCP2518FD_CrcValueGet(uint16_t* crc) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadHalfWord(cREGADDR_CRC, crc);
  return spiTransferError;
}

int8_t MCP2518FD_Init_RAM(uint8_t d) {
  uint8_t  txd[SPI_DEFAULT_BUFFER_LENGTH / 2];
  uint32_t k;
  int8_t   spiTransferError = 0;
  for(k = 0; k < SPI_DEFAULT_BUFFER_LENGTH / 2; k++) { txd[k] = d; }
  uint16_t a = cRAMADDR_START;
  for(k = 0; k < ((cRAM_SIZE / SPI_DEFAULT_BUFFER_LENGTH) * 2); k++) {
    spiTransferError = MCP2518FD_WriteByteArray(a, txd, SPI_DEFAULT_BUFFER_LENGTH / 2);
    if(spiTransferError) { return -1; }
    a += SPI_DEFAULT_BUFFER_LENGTH / 2;
  }
  return spiTransferError;
}


// *****************************************************************************
/* Time Stamp */
int8_t MCP2518FD_TimeStampEnable(void) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_CiTSCON + 2, &d);
  if(spiTransferError) { return -1; }
  d |= 0x01;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_CiTSCON + 2, d);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TimeStampDisable(void) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_CiTSCON + 2, &d);
  if(spiTransferError) { return -1; }
  d &= 0x06;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_CiTSCON + 2, d);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TimeStampGet(uint32_t* ts) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_ReadWord(cREGADDR_CiTBC, ts);
  return spiTransferError;
}

int8_t MCP2518FD_TimeStampSet(uint32_t ts) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_WriteWord(cREGADDR_CiTBC, ts);
  return spiTransferError;
}

int8_t MCP2518FD_TimeStampModeConfigure(CAN_TS_MODE mode) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_CiTSCON + 2, &d);
  if(spiTransferError) { return -1; }
  d &= 0x01;
  d |= mode << 1;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_CiTSCON + 2, d);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_TimeStampPrescalerSet(uint16_t ps) {
  int8_t spiTransferError = 0;
  spiTransferError        = MCP2518FD_WriteHalfWord(cREGADDR_CiTSCON, ps);
  return spiTransferError;
}


// *****************************************************************************
/* Oscillator and Bit Time */
int8_t MCP2518FD_OscillatorEnable(void) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_OSC, &d);
  if(spiTransferError) { return -1; }
  d &= ~0x4;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_OSC, d);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_OscillatorControlSet(CAN_OSC_CTRL ctrl) {
  int8_t  spiTransferError = 0;
  REG_OSC osc;
  osc.word          = 0;
  osc.bF.PllEnable  = ctrl.PllEnable;
  osc.bF.OscDisable = ctrl.OscDisable;
  osc.bF.SCLKDIV    = ctrl.SclkDivide;
  osc.bF.CLKODIV    = ctrl.ClkOutDivide;
#ifndef MCP2517FD
  osc.bF.LowPowerModeEnable = ctrl.LowPowerModeEnable;
#endif
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_OSC, osc.byte[0]);
  return spiTransferError;
}

int8_t MCP2518FD_OscillatorControlObjectReset(CAN_OSC_CTRL* ctrl) {
  REG_OSC osc;
  osc.word           = mcp25xxfdControlResetValues[0];
  ctrl->PllEnable    = osc.bF.PllEnable;
  ctrl->OscDisable   = osc.bF.OscDisable;
  ctrl->SclkDivide   = osc.bF.SCLKDIV;
  ctrl->ClkOutDivide = osc.bF.CLKODIV;
  return 0;
}

int8_t MCP2518FD_OscillatorStatusGet(CAN_OSC_STATUS* status) {
  int8_t  spiTransferError = 0;
  REG_OSC osc;
  osc.word = 0;
  CAN_OSC_STATUS stat;
  spiTransferError = MCP2518FD_ReadByte(cREGADDR_OSC + 1, &osc.byte[1]);
  if(spiTransferError) { return -1; }
  stat.PllReady  = osc.bF.PllReady;
  stat.OscReady  = osc.bF.OscReady;
  stat.SclkReady = osc.bF.SclkReady;
  *status        = stat;
  return spiTransferError;
}

int8_t MCP2518FD_BitTimeConfigure(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode, CAN_SYSCLK_SPEED clk) {
  int8_t spiTransferError = 0;
  switch(clk) {
    case CAN_SYSCLK_40M:
      spiTransferError = MCP2518FD_BitTimeConfigureNominal40MHz(bitTime);
      if(spiTransferError) return spiTransferError;
      spiTransferError = MCP2518FD_BitTimeConfigureData40MHz(bitTime, sspMode);
      break;
    case CAN_SYSCLK_20M:
      spiTransferError = MCP2518FD_BitTimeConfigureNominal20MHz(bitTime);
      if(spiTransferError) return spiTransferError;
      spiTransferError = MCP2518FD_BitTimeConfigureData20MHz(bitTime, sspMode);
      break;
    case CAN_SYSCLK_10M:
      spiTransferError = MCP2518FD_BitTimeConfigureNominal10MHz(bitTime);
      if(spiTransferError) return spiTransferError;
      spiTransferError = MCP2518FD_BitTimeConfigureData10MHz(bitTime, sspMode);
      break;
    default: spiTransferError = -1; break;
  }
  return spiTransferError;
}

int8_t MCP2518FD_BitTimeConfigureNominal40MHz(CAN_BITTIME_SETUP bitTime) {
  int8_t       spiTransferError = 0;
  REG_CiNBTCFG ciNbtcfg;
  ciNbtcfg.word = canControlResetValues[cREGADDR_CiNBTCFG / 4];
  switch(bitTime) {
      // All 500K
    case CAN_500K_1M:
    case CAN_500K_2M:
    case CAN_500K_3M:
    case CAN_500K_4M:
    case CAN_500K_5M:
    case CAN_500K_6M7:
    case CAN_500K_8M:
    case CAN_500K_10M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 62;
      ciNbtcfg.bF.TSEG2 = 15;
      ciNbtcfg.bF.SJW   = 15;
      break;

      // All 250K
    case CAN_250K_500K:
    case CAN_250K_833K:
    case CAN_250K_1M:
    case CAN_250K_1M5:
    case CAN_250K_2M:
    case CAN_250K_3M:
    case CAN_250K_4M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 126;
      ciNbtcfg.bF.TSEG2 = 31;
      ciNbtcfg.bF.SJW   = 31;
      break;

    case CAN_1000K_4M:
    case CAN_1000K_8M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 30;
      ciNbtcfg.bF.TSEG2 = 7;
      ciNbtcfg.bF.SJW   = 7;
      break;

    case CAN_125K_500K:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 254;
      ciNbtcfg.bF.TSEG2 = 63;
      ciNbtcfg.bF.SJW   = 63;
      break;

    default: return -1; break;
  }
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiNBTCFG, ciNbtcfg.word);
  return spiTransferError;
}

int8_t MCP2518FD_BitTimeConfigureData40MHz(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode) {
  int8_t       spiTransferError = 0;
  REG_CiDBTCFG ciDbtcfg;
  REG_CiTDC    ciTdc;
  ciDbtcfg.word     = canControlResetValues[cREGADDR_CiDBTCFG / 4];
  ciTdc.word        = 0;
  ciTdc.bF.TDCMode  = CAN_SSP_MODE_AUTO;
  uint32_t tdcValue = 0;
  switch(bitTime) {
    case CAN_500K_1M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 30;
      ciDbtcfg.bF.TSEG2  = 7;
      ciDbtcfg.bF.SJW    = 7;
      // SSP
      ciTdc.bF.TDCOffset = 31;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_2M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 14;
      ciDbtcfg.bF.TSEG2  = 3;
      ciDbtcfg.bF.SJW    = 3;
      // SSP
      ciTdc.bF.TDCOffset = 15;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_3M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 8;
      ciDbtcfg.bF.TSEG2  = 2;
      ciDbtcfg.bF.SJW    = 2;
      // SSP
      ciTdc.bF.TDCOffset = 9;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_4M:
    case CAN_1000K_4M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 6;
      ciDbtcfg.bF.TSEG2  = 1;
      ciDbtcfg.bF.SJW    = 1;
      // SSP
      ciTdc.bF.TDCOffset = 7;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_5M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 4;
      ciDbtcfg.bF.TSEG2  = 1;
      ciDbtcfg.bF.SJW    = 1;
      // SSP
      ciTdc.bF.TDCOffset = 5;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_6M7:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 3;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 4;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_8M:
    case CAN_1000K_8M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 2;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 3;
      ciTdc.bF.TDCValue  = 1;
      break;
    case CAN_500K_10M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 1;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 2;
      ciTdc.bF.TDCValue  = 0;
      break;

    case CAN_250K_500K:
    case CAN_125K_500K:
      ciDbtcfg.bF.BRP    = 1;
      ciDbtcfg.bF.TSEG1  = 30;
      ciDbtcfg.bF.TSEG2  = 7;
      ciDbtcfg.bF.SJW    = 7;
      // SSP
      ciTdc.bF.TDCOffset = 31;
      ciTdc.bF.TDCValue  = tdcValue;
      ciTdc.bF.TDCMode   = CAN_SSP_MODE_OFF;
      break;
    case CAN_250K_833K:
      ciDbtcfg.bF.BRP    = 1;
      ciDbtcfg.bF.TSEG1  = 17;
      ciDbtcfg.bF.TSEG2  = 4;
      ciDbtcfg.bF.SJW    = 4;
      // SSP
      ciTdc.bF.TDCOffset = 18;
      ciTdc.bF.TDCValue  = tdcValue;
      ciTdc.bF.TDCMode   = CAN_SSP_MODE_OFF;
      break;
    case CAN_250K_1M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 30;
      ciDbtcfg.bF.TSEG2  = 7;
      ciDbtcfg.bF.SJW    = 7;
      // SSP
      ciTdc.bF.TDCOffset = 31;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_1M5:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 18;
      ciDbtcfg.bF.TSEG2  = 5;
      ciDbtcfg.bF.SJW    = 5;
      // SSP
      ciTdc.bF.TDCOffset = 19;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_2M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 14;
      ciDbtcfg.bF.TSEG2  = 3;
      ciDbtcfg.bF.SJW    = 3;
      // SSP
      ciTdc.bF.TDCOffset = 15;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_3M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 8;
      ciDbtcfg.bF.TSEG2  = 2;
      ciDbtcfg.bF.SJW    = 2;
      // SSP
      ciTdc.bF.TDCOffset = 9;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_4M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 6;
      ciDbtcfg.bF.TSEG2  = 1;
      ciDbtcfg.bF.SJW    = 1;
      // SSP
      ciTdc.bF.TDCOffset = 7;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    default: return -1; break;
  }
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiDBTCFG, ciDbtcfg.word);
  if(spiTransferError) { return -2; }
#ifdef REV_A
  ciTdc.bF.TDCOffset = 0;
  ciTdc.bF.TDCValue  = 0;
#endif
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiTDC, ciTdc.word);
  if(spiTransferError) { return -3; }
  return spiTransferError;
}

int8_t MCP2518FD_BitTimeConfigureNominal20MHz(CAN_BITTIME_SETUP bitTime) {
  int8_t       spiTransferError = 0;
  REG_CiNBTCFG ciNbtcfg;
  ciNbtcfg.word = canControlResetValues[cREGADDR_CiNBTCFG / 4];

  // Arbitration Bit rate
  switch(bitTime) {
      // All 500K
    case CAN_500K_1M:
    case CAN_500K_2M:
    case CAN_500K_4M:
    case CAN_500K_5M:
    case CAN_500K_6M7:
    case CAN_500K_8M:
    case CAN_500K_10M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 30;
      ciNbtcfg.bF.TSEG2 = 7;
      ciNbtcfg.bF.SJW   = 7;
      break;

      // All 250K
    case CAN_250K_500K:
    case CAN_250K_833K:
    case CAN_250K_1M:
    case CAN_250K_1M5:
    case CAN_250K_2M:
    case CAN_250K_3M:
    case CAN_250K_4M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 62;
      ciNbtcfg.bF.TSEG2 = 15;
      ciNbtcfg.bF.SJW   = 15;
      break;

    case CAN_1000K_4M:
    case CAN_1000K_8M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 14;
      ciNbtcfg.bF.TSEG2 = 3;
      ciNbtcfg.bF.SJW   = 3;
      break;

    case CAN_125K_500K:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 126;
      ciNbtcfg.bF.TSEG2 = 31;
      ciNbtcfg.bF.SJW   = 31;
      break;

    default: return -1; break;
  }
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiNBTCFG, ciNbtcfg.word);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_BitTimeConfigureData20MHz(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode) {
  int8_t       spiTransferError = 0;
  REG_CiDBTCFG ciDbtcfg;
  REG_CiTDC    ciTdc;
  ciDbtcfg.word     = canControlResetValues[cREGADDR_CiDBTCFG / 4];
  ciTdc.word        = 0;
  ciTdc.bF.TDCMode  = CAN_SSP_MODE_AUTO;
  uint32_t tdcValue = 0;

  // Data Bit rate and SSP
  switch(bitTime) {
    case CAN_500K_1M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 14;
      ciDbtcfg.bF.TSEG2  = 3;
      ciDbtcfg.bF.SJW    = 3;
      // SSP
      ciTdc.bF.TDCOffset = 15;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_2M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 6;
      ciDbtcfg.bF.TSEG2  = 1;
      ciDbtcfg.bF.SJW    = 1;
      // SSP
      ciTdc.bF.TDCOffset = 7;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_4M:
    case CAN_1000K_4M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 2;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 3;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_5M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 1;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 2;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_6M7:
    case CAN_500K_8M:
    case CAN_500K_10M:
    case CAN_1000K_8M:
      // qDebug("Data Bitrate not feasible with this clock!");
      return -1;
      break;

    case CAN_250K_500K:
    case CAN_125K_500K:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 30;
      ciDbtcfg.bF.TSEG2  = 7;
      ciDbtcfg.bF.SJW    = 7;
      // SSP
      ciTdc.bF.TDCOffset = 31;
      ciTdc.bF.TDCValue  = tdcValue;
      ciTdc.bF.TDCMode   = CAN_SSP_MODE_OFF;
      break;
    case CAN_250K_833K:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 17;
      ciDbtcfg.bF.TSEG2  = 4;
      ciDbtcfg.bF.SJW    = 4;
      // SSP
      ciTdc.bF.TDCOffset = 18;
      ciTdc.bF.TDCValue  = tdcValue;
      ciTdc.bF.TDCMode   = CAN_SSP_MODE_OFF;
      break;
    case CAN_250K_1M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 14;
      ciDbtcfg.bF.TSEG2  = 3;
      ciDbtcfg.bF.SJW    = 3;
      // SSP
      ciTdc.bF.TDCOffset = 15;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_1M5:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 8;
      ciDbtcfg.bF.TSEG2  = 2;
      ciDbtcfg.bF.SJW    = 2;
      // SSP
      ciTdc.bF.TDCOffset = 9;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_2M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 6;
      ciDbtcfg.bF.TSEG2  = 1;
      ciDbtcfg.bF.SJW    = 1;
      // SSP
      ciTdc.bF.TDCOffset = 7;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_3M:
      // qDebug("Data Bitrate not feasible with this clock!");
      return -1;
      break;
    case CAN_250K_4M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 2;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 3;
      ciTdc.bF.TDCValue  = tdcValue;
      break;

    default: return -1; break;
  }
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiDBTCFG, ciDbtcfg.word);
  if(spiTransferError) { return -2; }
#ifdef REV_A
  ciTdc.bF.TDCOffset = 0;
  ciTdc.bF.TDCValue  = 0;
#endif
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiTDC, ciTdc.word);
  if(spiTransferError) { return -3; }
  return spiTransferError;
}

int8_t MCP2518FD_BitTimeConfigureNominal10MHz(CAN_BITTIME_SETUP bitTime) {
  int8_t       spiTransferError = 0;
  REG_CiNBTCFG ciNbtcfg;
  ciNbtcfg.word = canControlResetValues[cREGADDR_CiNBTCFG / 4];

  // Arbitration Bit rate
  switch(bitTime) {
      // All 500K
    case CAN_500K_1M:
    case CAN_500K_2M:
    case CAN_500K_4M:
    case CAN_500K_5M:
    case CAN_500K_6M7:
    case CAN_500K_8M:
    case CAN_500K_10M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 14;
      ciNbtcfg.bF.TSEG2 = 3;
      ciNbtcfg.bF.SJW   = 3;
      break;

      // All 250K
    case CAN_250K_500K:
    case CAN_250K_833K:
    case CAN_250K_1M:
    case CAN_250K_1M5:
    case CAN_250K_2M:
    case CAN_250K_3M:
    case CAN_250K_4M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 30;
      ciNbtcfg.bF.TSEG2 = 7;
      ciNbtcfg.bF.SJW   = 7;
      break;

    case CAN_1000K_4M:
    case CAN_1000K_8M:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 7;
      ciNbtcfg.bF.TSEG2 = 2;
      ciNbtcfg.bF.SJW   = 2;
      break;

    case CAN_125K_500K:
      ciNbtcfg.bF.BRP   = 0;
      ciNbtcfg.bF.TSEG1 = 62;
      ciNbtcfg.bF.TSEG2 = 15;
      ciNbtcfg.bF.SJW   = 15;
      break;

    default: return -1; break;
  }
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiNBTCFG, ciNbtcfg.word);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_BitTimeConfigureData10MHz(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode) {
  int8_t       spiTransferError = 0;
  REG_CiDBTCFG ciDbtcfg;
  REG_CiTDC    ciTdc;
  ciDbtcfg.word     = canControlResetValues[cREGADDR_CiDBTCFG / 4];
  ciTdc.word        = 0;
  ciTdc.bF.TDCMode  = CAN_SSP_MODE_AUTO;
  uint32_t tdcValue = 0;

  // Data Bit rate and SSP
  switch(bitTime) {
    case CAN_500K_1M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 6;
      ciDbtcfg.bF.TSEG2  = 1;
      ciDbtcfg.bF.SJW    = 1;
      // SSP
      ciTdc.bF.TDCOffset = 7;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_2M:
      // Data BR
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 2;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 3;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_500K_4M:
    case CAN_500K_5M:
    case CAN_500K_6M7:
    case CAN_500K_8M:
    case CAN_500K_10M:
    case CAN_1000K_4M:
    case CAN_1000K_8M:
      // qDebug("Data Bitrate not feasible with this clock!");
      return -1;
      break;

    case CAN_250K_500K:
    case CAN_125K_500K:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 14;
      ciDbtcfg.bF.TSEG2  = 3;
      ciDbtcfg.bF.SJW    = 3;
      // SSP
      ciTdc.bF.TDCOffset = 15;
      ciTdc.bF.TDCValue  = tdcValue;
      ciTdc.bF.TDCMode   = CAN_SSP_MODE_OFF;
      break;
    case CAN_250K_833K:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 7;
      ciDbtcfg.bF.TSEG2  = 2;
      ciDbtcfg.bF.SJW    = 2;
      // SSP
      ciTdc.bF.TDCOffset = 8;
      ciTdc.bF.TDCValue  = tdcValue;
      ciTdc.bF.TDCMode   = CAN_SSP_MODE_OFF;
      break;
    case CAN_250K_1M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 6;
      ciDbtcfg.bF.TSEG2  = 1;
      ciDbtcfg.bF.SJW    = 1;
      // SSP
      ciTdc.bF.TDCOffset = 7;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_1M5:
      // qDebug("Data Bitrate not feasible with this clock!");
      return -1;
      break;
    case CAN_250K_2M:
      ciDbtcfg.bF.BRP    = 0;
      ciDbtcfg.bF.TSEG1  = 2;
      ciDbtcfg.bF.TSEG2  = 0;
      ciDbtcfg.bF.SJW    = 0;
      // SSP
      ciTdc.bF.TDCOffset = 3;
      ciTdc.bF.TDCValue  = tdcValue;
      break;
    case CAN_250K_3M:
    case CAN_250K_4M:
      // qDebug("Data Bitrate not feasible with this clock!");
      return -1;
      break;

    default: return -1; break;
  }
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiDBTCFG, ciDbtcfg.word);
  if(spiTransferError) { return -2; }
#ifdef REV_A
  ciTdc.bF.TDCOffset = 0;
  ciTdc.bF.TDCValue  = 0;
#endif
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiTDC, ciTdc.word);
  if(spiTransferError) { return -3; }
  return spiTransferError;
}


// *****************************************************************************
/* GPIO */
int8_t MCP2518FD_GpioModeConfigure(GPIO_PIN_MODE gpio0, GPIO_PIN_MODE gpio1) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON + 3;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[3]);
  if(spiTransferError) { return -1; }
  iocon.bF.PinMode0 = gpio0;
  iocon.bF.PinMode1 = gpio1;
  spiTransferError  = MCP2518FD_WriteByte(a, iocon.byte[3]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_GpioDirectionConfigure(GPIO_PIN_DIRECTION gpio0, GPIO_PIN_DIRECTION gpio1) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[0]);
  if(spiTransferError) { return -1; }
  iocon.bF.TRIS0   = gpio0;
  iocon.bF.TRIS1   = gpio1;
  spiTransferError = MCP2518FD_WriteByte(a, iocon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_GpioStandbyControlEnable(void) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[0]);
  if(spiTransferError) { return -1; }
  iocon.bF.XcrSTBYEnable = 1;
  spiTransferError       = MCP2518FD_WriteByte(a, iocon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_GpioStandbyControlDisable(void) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[0]);
  if(spiTransferError) { return -1; }
  iocon.bF.XcrSTBYEnable = 0;
  spiTransferError       = MCP2518FD_WriteByte(a, iocon.byte[0]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_GpioInterruptPinsOpenDrainConfigure(GPIO_OPEN_DRAIN_MODE mode) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON + 3;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[3]);
  if(spiTransferError) { return -1; }
  iocon.bF.INTPinOpenDrain = mode;
  spiTransferError         = MCP2518FD_WriteByte(a, iocon.byte[3]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_GpioTransmitPinOpenDrainConfigure(GPIO_OPEN_DRAIN_MODE mode) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON + 3;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[3]);
  if(spiTransferError) { return -1; }
  iocon.bF.TXCANOpenDrain = mode;
  spiTransferError        = MCP2518FD_WriteByte(a, iocon.byte[3]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_GpioPinSet(GPIO_PIN_POS pos, GPIO_PIN_STATE latch) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON + 1;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[1]);
  if(spiTransferError) { return -1; }

  switch(pos) {
    case GPIO_PIN_0: iocon.bF.LAT0 = latch; break;
    case GPIO_PIN_1: iocon.bF.LAT1 = latch; break;
    default: return -1; break;
  }

  spiTransferError = MCP2518FD_WriteByte(a, iocon.byte[1]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}

int8_t MCP2518FD_GpioPinRead(GPIO_PIN_POS pos, GPIO_PIN_STATE* state) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON + 2;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[2]);
  if(spiTransferError) { return -1; }
  switch(pos) {
    case GPIO_PIN_0: *state = (GPIO_PIN_STATE) iocon.bF.GPIO0; break;
    case GPIO_PIN_1: *state = (GPIO_PIN_STATE) iocon.bF.GPIO1; break;
    default: return -1; break;
  }
  return spiTransferError;
}

int8_t MCP2518FD_GpioClockOutputConfigure(GPIO_CLKO_MODE mode) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  a                         = cREGADDR_IOCON + 3;
  REG_IOCON iocon;
  iocon.word       = 0;
  spiTransferError = MCP2518FD_ReadByte(a, &iocon.byte[3]);
  if(spiTransferError) { return -1; }
  iocon.bF.SOFOutputEnable = mode;
  spiTransferError         = MCP2518FD_WriteByte(a, iocon.byte[3]);
  if(spiTransferError) { return -2; }
  return spiTransferError;
}


// *****************************************************************************
/* Miscellaneous */
uint32_t MCP2518FD_DlcToDataBytes(CAN_DLC dlc) {
  uint32_t dataBytesInObject = 0;
  asm volatile("nop");
  asm volatile("nop");
  if(dlc < CAN_DLC_12) {
    dataBytesInObject = dlc;
  } else {
    switch(dlc) {
      case CAN_DLC_12: dataBytesInObject = 12; break;
      case CAN_DLC_16: dataBytesInObject = 16; break;
      case CAN_DLC_20: dataBytesInObject = 20; break;
      case CAN_DLC_24: dataBytesInObject = 24; break;
      case CAN_DLC_32: dataBytesInObject = 32; break;
      case CAN_DLC_48: dataBytesInObject = 48; break;
      case CAN_DLC_64: dataBytesInObject = 64; break;
      default: break;
    }
  }
  return dataBytesInObject;
}

int8_t MCP2518FD_FifoIndexGet(CAN_FIFO_CHANNEL channel, uint8_t* mi) {
  int8_t   spiTransferError = 0;
  uint16_t a                = 0;
  uint8_t  b                = 0;
  a                         = cREGADDR_CiFIFOSTA + (channel * CiFIFO_OFFSET);
  a += 1;  // byte[1]
  spiTransferError = MCP2518FD_ReadByte(a, &b);
  if(spiTransferError) { return -1; }
  *mi = b & 0x1f;
  return spiTransferError;
}

uint16_t MCP2518FD_CalculateCRC16(uint8_t* data, uint16_t size) {
  uint16_t init = CRCBASE;
  uint8_t  index;
  while(size-- != 0) {
    index = (((uint8_t) (init >> 8)) & 0xFF) ^ *data++;
    init  = (init << 8) ^ crc16_table[index];
  }
  return init;
}

CAN_DLC MCP2518FD_DataBytesToDlc(uint8_t n) {
  CAN_DLC dlc = CAN_DLC_0;
  if(n <= 4) {
    dlc = CAN_DLC_4;
  } else if(n <= 8) {
    dlc = CAN_DLC_8;
  } else if(n <= 12) {
    dlc = CAN_DLC_12;
  } else if(n <= 16) {
    dlc = CAN_DLC_16;
  } else if(n <= 20) {
    dlc = CAN_DLC_20;
  } else if(n <= 24) {
    dlc = CAN_DLC_24;
  } else if(n <= 32) {
    dlc = CAN_DLC_32;
  } else if(n <= 48) {
    dlc = CAN_DLC_48;
  } else if(n <= 64) {
    dlc = CAN_DLC_64;
  }
  return dlc;
}

#endif