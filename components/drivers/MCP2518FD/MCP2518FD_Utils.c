/* components/drivers/MCP2518FD/MCP2518FD_Utils.c */
#include "MCP2518FD_Utils.h"

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_err.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <string.h>

#include "common.h"
#include "spi_service.h"
#include "system_console.h"


/* ********************************************************** */
/* Каналы для передачи и приема */
#define APP_RX_FIFO               CAN_FIFO_CH1
#define APP_TX_FIFO               CAN_FIFO_CH2

#define CRCBASE                   0xFFFF
#define CRCUPPER                  1
#define SPI_DEFAULT_BUFFER_LENGTH 128

/* ********************************************************** */
/* SPI дескриптор */
extern spi_device_handle_t CANFD_SPI_Handle;

/* Хэндлер семафора для MCP2518FD модуля */
extern SemaphoreHandle_t CANFD_SPI_SemaphoreHandler;

/* ********************************************************** */
/* Таблица соответствия для расчета CRC */
const uint16_t crc16_table[256] = {
    0x0000, 0x8005, 0x800F, 0x000A, 0x801B, 0x001E, 0x0014, 0x8011, 0x8033, 0x0036, 0x003C, 0x8039, 0x0028, 0x802D, 0x8027, 0x0022, 0x8063, 0x0066,
    0x006C, 0x8069, 0x0078, 0x807D, 0x8077, 0x0072, 0x0050, 0x8055, 0x805F, 0x005A, 0x804B, 0x004E, 0x0044, 0x8041, 0x80C3, 0x00C6, 0x00CC, 0x80C9,
    0x00D8, 0x80DD, 0x80D7, 0x00D2, 0x00F0, 0x80F5, 0x80FF, 0x00FA, 0x80EB, 0x00EE, 0x00E4, 0x80E1, 0x00A0, 0x80A5, 0x80AF, 0x00AA, 0x80BB, 0x00BE,
    0x00B4, 0x80B1, 0x8093, 0x0096, 0x009C, 0x8099, 0x0088, 0x808D, 0x8087, 0x0082, 0x8183, 0x0186, 0x018C, 0x8189, 0x0198, 0x819D, 0x8197, 0x0192,
    0x01B0, 0x81B5, 0x81BF, 0x01BA, 0x81AB, 0x01AE, 0x01A4, 0x81A1, 0x01E0, 0x81E5, 0x81EF, 0x01EA, 0x81FB, 0x01FE, 0x01F4, 0x81F1, 0x81D3, 0x01D6,
    0x01DC, 0x81D9, 0x01C8, 0x81CD, 0x81C7, 0x01C2, 0x0140, 0x8145, 0x814F, 0x014A, 0x815B, 0x015E, 0x0154, 0x8151, 0x8173, 0x0176, 0x017C, 0x8179,
    0x0168, 0x816D, 0x8167, 0x0162, 0x8123, 0x0126, 0x012C, 0x8129, 0x0138, 0x813D, 0x8137, 0x0132, 0x0110, 0x8115, 0x811F, 0x011A, 0x810B, 0x010E,
    0x0104, 0x8101, 0x8303, 0x0306, 0x030C, 0x8309, 0x0318, 0x831D, 0x8317, 0x0312, 0x0330, 0x8335, 0x833F, 0x033A, 0x832B, 0x032E, 0x0324, 0x8321,
    0x0360, 0x8365, 0x836F, 0x036A, 0x837B, 0x037E, 0x0374, 0x8371, 0x8353, 0x0356, 0x035C, 0x8359, 0x0348, 0x834D, 0x8347, 0x0342, 0x03C0, 0x83C5,
    0x83CF, 0x03CA, 0x83DB, 0x03DE, 0x03D4, 0x83D1, 0x83F3, 0x03F6, 0x03FC, 0x83F9, 0x03E8, 0x83ED, 0x83E7, 0x03E2, 0x83A3, 0x03A6, 0x03AC, 0x83A9,
    0x03B8, 0x83BD, 0x83B7, 0x03B2, 0x0390, 0x8395, 0x839F, 0x039A, 0x838B, 0x038E, 0x0384, 0x8381, 0x0280, 0x8285, 0x828F, 0x028A, 0x829B, 0x029E,
    0x0294, 0x8291, 0x82B3, 0x02B6, 0x02BC, 0x82B9, 0x02A8, 0x82AD, 0x82A7, 0x02A2, 0x82E3, 0x02E6, 0x02EC, 0x82E9, 0x02F8, 0x82FD, 0x82F7, 0x02F2,
    0x02D0, 0x82D5, 0x82DF, 0x02DA, 0x82CB, 0x02CE, 0x02C4, 0x82C1, 0x8243, 0x0246, 0x024C, 0x8249, 0x0258, 0x825D, 0x8257, 0x0252, 0x0270, 0x8275,
    0x827F, 0x027A, 0x826B, 0x026E, 0x0264, 0x8261, 0x0220, 0x8225, 0x822F, 0x022A, 0x823B, 0x023E, 0x0234, 0x8231, 0x8213, 0x0216, 0x021C, 0x8219,
    0x0208, 0x820D, 0x8207, 0x0202};

/* ********************************************************** */
/* Создаем пакет для отправки по SPI и кладем в общую очередь SPI */
static esp_err_t MCP2518FD_Send_to_Queue(uint8_t command, uint16_t address, uint8_t* tx_data, uint16_t tx_size, uint8_t* rx_data, uint16_t rx_size) {
  if(CANFD_SPI_Handle == NULL) {
    SC_LOG_E("MCP2518FD Send", "SPI Handle NULL");
    return ESP_FAIL;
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
  uint8_t     command_bits = 4;
  for(uint8_t i = 0; commands[i].name != NULL; i++) {
    if(commands[i].command == command) {
      cmd_name     = commands[i].name;
      address_bits = commands[i].address_bits;
      command_bits = commands[i].command_bits;
      break;
    }
  }

  /* Логирование */
  char data_preview[32] = "";
  if(tx_data != NULL && tx_size > 0) {
    for(int i = 0; i < tx_size && i < 4; i++) {
      char temp[8];
      snprintf(temp, sizeof(temp), "%02X ", tx_data[i]);
      strcat(data_preview, temp);
    }
    if(tx_size > 4) strcat(data_preview, "...");
  }
  // SC_LOG_D("MCP2518FD Send", "CMD: %s (%02X) | Addr: %04X(%d) | Data: %s", cmd_name, command, address, address_bits, data_preview);

  /* Создаем пакет для очереди */
  spi_packet_t spi_device = {
      .transaction.command_bits   = command_bits,
      .transaction.address_bits   = address_bits,
      .transaction.dummy_bits     = 0,
      .transaction.base.flags     = 0,
      .transaction.base.cmd       = command,
      .transaction.base.addr      = address,
      .transaction.base.length    = tx_size * 8 + rx_size * 8, /* Только данные в битах */
      .transaction.base.rxlength  = rx_size,
      .transaction.base.tx_buffer = tx_data,
      .transaction.base.rx_buffer = rx_data,
      .spi_handle                 = CANFD_SPI_Handle,
      .semaphore                  = CANFD_SPI_SemaphoreHandler,
  };

  /* Отправляем в очередь */
  if(SPI_Device_Send(CANFD_SPI_Handle, &spi_device) != ESP_OK) return ESP_FAIL;

  /* Ждем завершения с таймаутом, соответствующим размеру передачи */
  uint32_t timeout_ms = 10 + (tx_size + rx_size) / 64;
  if(xSemaphoreTake(CANFD_SPI_SemaphoreHandler, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
    return ESP_OK;
  } else {
    SC_LOG_E("MCP2518FD Send", "SPI Timeout After %d ms", timeout_ms);
    return ESP_FAIL;
  }
}

/* ********************************************************** */
/* Сброс чипа */
static esp_err_t MCP2518FD_Reset(void) {
  esp_err_t ret = MCP2518FD_Send_to_Queue(cINSTRUCTION_RESET, 0x000, NULL, 0, NULL, 0);
  vTaskDelay(pdMS_TO_TICKS(50));
  return ret;
}

/* ********************************************************** */
/* Примитивы работы с данными */
static int8_t MCP2518FD_ReadByte(uint16_t address, uint8_t* rxd) { return MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, rxd, 1); }
static int8_t MCP2518FD_WriteByte(uint16_t address, uint8_t txd) { return MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, &txd, 1, NULL, 0); }
static int8_t MCP2518FD_ReadWord(uint16_t address, uint32_t* rxd) {
  uint8_t data[4];
  int8_t  result = MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, data, 4);
  if(result == 0) { *rxd = ((uint32_t) data[0]) | ((uint32_t) data[1] << 8) | ((uint32_t) data[2] << 16) | ((uint32_t) data[3] << 24); }
  return result;
}
static int8_t MCP2518FD_WriteWord(uint16_t address, uint32_t txd) {
  uint8_t data[4] = {(uint8_t) (txd & 0xFF), (uint8_t) ((txd >> 8) & 0xFF), (uint8_t) ((txd >> 16) & 0xFF), (uint8_t) ((txd >> 24) & 0xFF)};
  return MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, data, 4, NULL, 0);
}
static int8_t MCP2518FD_ReadHalfWord(uint16_t address, uint16_t* rxd) {
  uint8_t data[2];
  int8_t  result = MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, data, 2);
  if(result == 0) { *rxd = ((uint16_t) data[0]) | ((uint16_t) data[1] << 8); }
  return result;
}
static int8_t MCP2518FD_WriteHalfWord(uint16_t address, uint16_t txd) {
  uint8_t data[2] = {(uint8_t) (txd & 0xFF), (uint8_t) ((txd >> 8) & 0xFF)};
  return MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, data, 2, NULL, 0);
}
static int8_t MCP2518FD_ReadByteArray(uint16_t address, uint8_t* rxd, uint16_t nBytes) {
  if(nBytes == 0 || rxd == NULL) return 0;
  return MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, rxd, nBytes);
}
static int8_t MCP2518FD_WriteByteArray(uint16_t address, uint8_t* txd, uint16_t nBytes) {
  if(nBytes == 0 || txd == NULL) return 0;
  return MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, txd, nBytes, NULL, 0);
}
static int8_t MCP2518FD_ReadWordArray(uint16_t address, uint32_t* rxd, uint16_t nWords) {
  if(nWords == 0 || rxd == NULL) return 0;
  uint16_t nBytes    = nWords * 4;
  uint8_t* rx_buffer = malloc(nBytes);
  if(rx_buffer == NULL) return -1;
  int8_t result = MCP2518FD_Send_to_Queue(cINSTRUCTION_READ, address, NULL, 0, rx_buffer, nBytes);
  if(result == 0) {
    for(uint16_t i = 0; i < nWords; i++) {
      rxd[i] = ((uint32_t) rx_buffer[i * 4]) | ((uint32_t) rx_buffer[i * 4 + 1] << 8) | ((uint32_t) rx_buffer[i * 4 + 2] << 16) |
               ((uint32_t) rx_buffer[i * 4 + 3] << 24);
    }
  }
  free(rx_buffer);
  return result;
}
static int8_t MCP2518FD_WriteWordArray(uint16_t address, uint32_t* txd, uint16_t nWords) {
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
  int8_t result = MCP2518FD_Send_to_Queue(cINSTRUCTION_WRITE, address, tx_buffer, nBytes, NULL, 0);
  free(tx_buffer);
  return result;
}

/* ********************************************************** */
/* Установка и поручение режима работы чипа */
static int8_t MCP2518FD_SetOperationMode(CAN_OPERATION_MODE opMode) {
  uint8_t current_opmod    = 0;
  uint8_t current_reqop    = 0;
  int8_t  spiTransferError = MCP2518FD_ReadByte(cREGADDR_CiCON + 2, &current_opmod);
  if(spiTransferError) return -1;
  uint8_t currentMode = (current_opmod >> 5) & 0x07;
  if(currentMode == opMode) return 0;
  spiTransferError = MCP2518FD_ReadByte(cREGADDR_CiCON + 3, &current_reqop);
  if(spiTransferError) return -2;
  current_reqop &= ~0x07;
  current_reqop |= (opMode & 0x07);
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_CiCON + 3, current_reqop);
  return spiTransferError ? -3 : 0;
}
CAN_OPERATION_MODE MCP2518FD_GetOperationMode(void) {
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
/* ********************************************************** */
/* Включение/отключение ECC */
static int8_t MCP2518FD_ECC_Enable(void) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_ECCCON, &d);
  if(spiTransferError) { return -1; }
  d |= 0x01;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_ECCCON, d);
  if(spiTransferError) { return -2; }
  return 0;
}
static int8_t MCP2518FD_EccDisable(void) {
  int8_t  spiTransferError = 0;
  uint8_t d                = 0;
  spiTransferError         = MCP2518FD_ReadByte(cREGADDR_ECCCON, &d);
  if(spiTransferError) { return -1; }
  d &= ~0x01;
  spiTransferError = MCP2518FD_WriteByte(cREGADDR_ECCCON, d);
  if(spiTransferError) { return -2; }
  return 0;
}

/* Работа с RAM */
static int8_t MCP2518FD_Init_RAM(uint8_t d) {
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

/* Работа с базовой конфигурацией */
static int8_t MCP2518FD_ResetConfigureObject(CAN_CONFIG* config) {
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
static int8_t MCP2518FD_Configure(CAN_CONFIG* config) {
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

/* Работа с FIFO передатчика */
static int8_t MCP2518FD_TransmitChannelConfigureObjectReset(CAN_TX_FIFO_CONFIG* config) {
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word      = canFifoResetValues[0];
  config->RTREnable   = ciFifoCon.txBF.RTREnable;
  config->TxPriority  = ciFifoCon.txBF.TxPriority;
  config->TxAttempts  = ciFifoCon.txBF.TxAttempts;
  config->FifoSize    = ciFifoCon.txBF.FifoSize;
  config->PayLoadSize = ciFifoCon.txBF.PayLoadSize;
  return 0;
}
static int8_t MCP2518FD_TransmitChannelConfigure(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_CONFIG* config) {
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

/* Работа с FIFO приемника */
static int8_t MCP2518FD_ReceiveChannelConfigureObjectReset(CAN_RX_FIFO_CONFIG* config) {
  REG_CiFIFOCON ciFifoCon;
  ciFifoCon.word            = canFifoResetValues[0];
  config->FifoSize          = ciFifoCon.rxBF.FifoSize;
  config->PayLoadSize       = ciFifoCon.rxBF.PayLoadSize;
  config->RxTimeStampEnable = ciFifoCon.rxBF.RxTimeStampEnable;
  return 0;
}
static int8_t MCP2518FD_ReceiveChannelConfigure(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_CONFIG* config) {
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

/* Фильтры, маски, связывание */
static int8_t MCP2518FD_FilterObjectConfigure(CAN_FILTER filter, CAN_FILTEROBJ_ID* id) {
  uint16_t     a;
  REG_CiFLTOBJ fObj;
  int8_t       spiTransferError = 0;
  fObj.word                     = 0;
  fObj.bF                       = *id;
  a                             = cREGADDR_CiFLTOBJ + (filter * CiFILTER_OFFSET);
  spiTransferError              = MCP2518FD_WriteWord(a, fObj.word);
  return spiTransferError;
}
static int8_t MCP2518FD_FilterMaskConfigure(CAN_FILTER filter, CAN_MASKOBJ_ID* mask) {
  uint16_t   a;
  REG_CiMASK mObj;
  int8_t     spiTransferError = 0;
  mObj.word                   = 0;
  mObj.bF                     = *mask;
  a                           = cREGADDR_CiMASK + (filter * CiFILTER_OFFSET);
  spiTransferError            = MCP2518FD_WriteWord(a, mObj.word);
  return spiTransferError;
}
static int8_t MCP2518FD_FilterToFifoLink(CAN_FILTER filter, CAN_FIFO_CHANNEL channel, bool enable) {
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

/* Настройка скоростных параметров интерфейса */
static int8_t MCP2518FD_BitTimeConfigure(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode) {
  int8_t      spiTransferError = 0;
  const char* mode_names[]     = {"CAN_250K_1M", "CAN_250K_2M",  "CAN_250K_4M",  "CAN_500K_1M", "CAN_500K_2M",
                                  "CAN_500K_4M", "CAN_1000K_1M", "CAN_1000K_2M", "CAN_1000K_4M"};
  if(bitTime >= sizeof(mode_names) / sizeof(mode_names[0])) {
    SC_LOG_E("CAN Timing", "Invalid bitTime: %d", bitTime);
    return -1;
  }
  SC_LOG_D("CAN Timing", "Configuring: %s", mode_names[bitTime]);

  /* Определяем структуру для хранения параметров тайминга */
  typedef struct {
    uint8_t brp;
    uint8_t tseg1;
    uint8_t tseg2;
    uint8_t sjw;
  } BitTiming_t;

  /* Локальные таблицы настроек (номинальная скорость) */
  static const BitTiming_t nominal_40mhz[] = {
      {0, 126, 31, 31}, /* CAN_250K_1M */
      {0, 126, 31, 31}, /* CAN_250K_2M */
      {0, 126, 31, 31}, /* CAN_250K_4M */
      {0, 62, 15, 15},  /* CAN_500K_1M */
      {0, 62, 15, 15},  /* CAN_500K_2M */
      {0, 62, 15, 15},  /* CAN_500K_4M */
      {0, 30, 7, 7},    /* CAN_1000K_1M */
      {0, 30, 7, 7},    /* CAN_1000K_2M */
      {0, 30, 7, 7},    /* CAN_1000K_4M */
  };

  /* Структура для данных таймингов (скорость данных) */
  typedef struct {
    BitTiming_t timing;
    uint8_t     tdc_offset;
    uint8_t     tdc_value;
    uint8_t     tdc_mode; /* 0 = OFF, 1 = AUTO */
  } DataTiming_t;

  /* Таблицы настроек данных */
  static const DataTiming_t data_40mhz[] = {
      {{0, 30, 7, 7}, 31, 0, 1}, /* CAN_250K_1M (1.05Mbit/s) */
      {{0, 14, 3, 3}, 15, 0, 1}, /* CAN_250K_2M (2.22Mbit/s) */
      {{0, 6, 1, 1}, 7, 0, 1},   /* CAN_250K_4M (5Mbit/s) */
      {{0, 30, 7, 7}, 31, 0, 1}, /* CAN_500K_1M */
      {{0, 14, 3, 3}, 15, 0, 1}, /* CAN_500K_2M */
      {{0, 6, 1, 1}, 7, 0, 1},   /* CAN_500K_4M */
      {{0, 30, 7, 7}, 31, 0, 1}, /* CAN_1000K_1M */
      {{0, 14, 3, 3}, 15, 0, 1}, /* CAN_1000K_2M */
      {{0, 6, 1, 1}, 7, 0, 1},   /* CAN_1000K_4M */
  };

  /* Настройка номинальной скорости с проверкой границ массива */
  const BitTiming_t* nominal            = nominal_40mhz;
  size_t             nominal_table_size = sizeof(nominal_40mhz) / sizeof(nominal_40mhz[0]);
  if(bitTime >= nominal_table_size) return -1;
  REG_CiNBTCFG ciNbtcfg;
  ciNbtcfg.word     = canControlResetValues[cREGADDR_CiNBTCFG / 4];
  ciNbtcfg.bF.BRP   = nominal[bitTime].brp;
  ciNbtcfg.bF.TSEG1 = nominal[bitTime].tseg1;
  ciNbtcfg.bF.TSEG2 = nominal[bitTime].tseg2;
  ciNbtcfg.bF.SJW   = nominal[bitTime].sjw;
  spiTransferError  = MCP2518FD_WriteWord(cREGADDR_CiNBTCFG, ciNbtcfg.word);
  if(spiTransferError) return spiTransferError;

  /* Настройка скорости данных с проверкой границ массива */
  const DataTiming_t* data_table      = data_40mhz;
  size_t              data_table_size = sizeof(data_40mhz) / sizeof(data_40mhz[0]);
  if(bitTime >= data_table_size) return -2;
  REG_CiDBTCFG ciDbtcfg;
  REG_CiTDC    ciTdc;
  ciDbtcfg.word            = canControlResetValues[cREGADDR_CiDBTCFG / 4];
  ciTdc.word               = 0;
  const DataTiming_t* data = &data_table[bitTime];
  ciDbtcfg.bF.BRP          = data->timing.brp;
  ciDbtcfg.bF.TSEG1        = data->timing.tseg1;
  ciDbtcfg.bF.TSEG2        = data->timing.tseg2;
  ciDbtcfg.bF.SJW          = data->timing.sjw;

  if(sspMode == CAN_SSP_MODE_OFF) {
    ciTdc.bF.TDCMode   = CAN_SSP_MODE_OFF;
    ciTdc.bF.TDCOffset = 0;
    ciTdc.bF.TDCValue  = 0;
  } else {
    ciTdc.bF.TDCMode   = (data->tdc_mode) ? CAN_SSP_MODE_AUTO : CAN_SSP_MODE_OFF;
    ciTdc.bF.TDCOffset = data->tdc_offset;
    ciTdc.bF.TDCValue  = data->tdc_value;
  }

#ifdef REV_A
  ciTdc.bF.TDCOffset = 0;
  ciTdc.bF.TDCValue  = 0;
#endif

  /* Запись настроек */
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiDBTCFG, ciDbtcfg.word);
  if(spiTransferError) return -3;
  spiTransferError = MCP2518FD_WriteWord(cREGADDR_CiTDC, ciTdc.word);
  if(spiTransferError) return -4;
  return 0;
}

/* Настройка GPIO */
static int8_t MCP2518FD_GpioModeConfigure(GPIO_PIN_MODE gpio0, GPIO_PIN_MODE gpio1) {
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

/* Очистка событий модуля */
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

/* Включение событий передающего и принимающего FIFO, а так же модуля */
static int8_t MCP2518FD_TransmitChannelEventEnable(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_EVENT flags) {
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
static int8_t MCP2518FD_ReceiveChannelEventEnable(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT flags) {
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
static int8_t MCP2518FD_ModuleEventEnable(CAN_MODULE_EVENT flags) {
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
static int8_t MCP2518FD_TransmitChannelUpdate(CAN_FIFO_CHANNEL channel, bool flush) {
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

/* Доступны снаружи */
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
int8_t   MCP2518FD_TransmitChannelReset(CAN_FIFO_CHANNEL channel) { return MCP2518FD_ReceiveChannelReset(channel); }
uint32_t MCP2518FD_DlcToDataBytes(CAN_DLC dlc) {
  uint32_t dataBytesInObject = 0;
  if(dlc < CAN_DLC_12) dataBytesInObject = dlc;
  else {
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
int8_t MCP2518FD_ModuleEventGet(CAN_MODULE_EVENT* flags) {
  int8_t        spiTransferError = 0;
  REG_CiINTFLAG intFlags;
  intFlags.word    = 0;
  spiTransferError = MCP2518FD_ReadHalfWord(cREGADDR_CiINTFLAG, &intFlags.word);
  if(spiTransferError) { return -1; }
  *flags = (CAN_MODULE_EVENT) (intFlags.word & CAN_ALL_EVENTS);
  return spiTransferError;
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

/* ********************************************************** */
/* Инициализация MCP2518FD в режиме CAN FD */
void Init_Driver(CAN_BITTIME_SETUP speed_mode) {
  if(MCP2518FD_Reset() != ESP_OK) Fatal_Error("Init MCP2518FD", "Reset Device");

  /* Переход в режим конфигурации модуля */
  if(MCP2518FD_SetOperationMode(CAN_CONFIGURATION_MODE) != 0) Fatal_Error("Init MCP2518FD", "Set Configuration Mode");
  CAN_OPERATION_MODE mode;
  uint8_t            attempts = 3;
  do {
    mode = MCP2518FD_GetOperationMode();
    vTaskDelay(pdMS_TO_TICKS(100));
  } while(mode != CAN_CONFIGURATION_MODE && --attempts > 0);
  if(mode != CAN_CONFIGURATION_MODE) Fatal_Error("Init MCP2518FD", "Start Config Mode");

  /* Включаем RAM и инициализируем RAM */
  if(MCP2518FD_ECC_Enable() != 0) Fatal_Error("Init MCP2518FD", "ECC Enable");
  if(MCP2518FD_Init_RAM(0xFF) != 0) Fatal_Error("Init MCP2518FD", "RAM Init");

  /* Базовая конфигурация */
  CAN_CONFIG config;
  MCP2518FD_ResetConfigureObject(&config);
  config.IsoCrcEnable                  = 1; /* Включаем CRC для CAN FD */
  config.ProtocolExpectionEventDisable = 0; /* Включаем события протокола */
  config.BitRateSwitchDisable          = 0; /* Разрешаем переключение скоростей (CAN FD) */
  config.StoreInTEF                    = 0; /* Отключаем хранение в TEF */
  config.TXQEnable                     = 0; /* Отключаем Tx Queue (используем FIFO) */
  if(MCP2518FD_Configure(&config) != 0) Fatal_Error("Init MCP2518FD", "Control Config");

  /* Настройка FIFO передатчика */
  CAN_TX_FIFO_CONFIG txfConfig;
  MCP2518FD_TransmitChannelConfigureObjectReset(&txfConfig);
  txfConfig.TxAttempts  = 1;             /* 01 = Three retransmission attempts */
  txfConfig.FifoSize    = 15;            /* 16 сообщений */
  txfConfig.PayLoadSize = CAN_PLSIZE_64; /* Сообщение 72 байта */
  txfConfig.TxPriority  = 1;
  if(MCP2518FD_TransmitChannelConfigure(APP_TX_FIFO, &txfConfig) != 0) Fatal_Error("Init MCP2518FD", "Tx FIFO Config");

  /* Настройка FIFO приемника */
  CAN_RX_FIFO_CONFIG rxfConfig;
  MCP2518FD_ReceiveChannelConfigureObjectReset(&rxfConfig);
  rxfConfig.FifoSize          = 11;            /* 12 сообщений */
  rxfConfig.PayLoadSize       = CAN_PLSIZE_64; /* Сообщение 72 байта */
  rxfConfig.RxTimeStampEnable = 0;
  if(MCP2518FD_ReceiveChannelConfigure(APP_RX_FIFO, &rxfConfig) != 0) Fatal_Error("Init MCP2518FD", "Rx FIFO Config");

  /* Настройка фильтров и масок (принимаем все сообщения), связываем FIFO и фильтр */
  CAN_FILTEROBJ_ID filterObj = {0};
  if(MCP2518FD_FilterObjectConfigure(CAN_FILTER0, &filterObj) != 0) Fatal_Error("Init MCP2518FD", "Filter Object Config");
  CAN_MASKOBJ_ID maskObj = {0};
  if(MCP2518FD_FilterMaskConfigure(CAN_FILTER0, &maskObj) != 0) Fatal_Error("Init MCP2518FD", "Filter Mask Config");
  if(MCP2518FD_FilterToFifoLink(CAN_FILTER0, APP_RX_FIFO, true) != 0) Fatal_Error("Init MCP2518FD", "Filter to FIFO Link");

  /* Настройка скоростного режима интерфейса */
  if(MCP2518FD_BitTimeConfigure(speed_mode, CAN_SSP_MODE_AUTO) != 0) Fatal_Error("Init MCP2518FD", "Set BitRate");

  /* Настройка прерываний передачи и приема */
  if(MCP2518FD_GpioModeConfigure(GPIO_MODE_INT, GPIO_MODE_INT) != 0) Fatal_Error("Init MCP2518FD", "Configure GPIO");
  MCP2518FD_ModuleEventClear(CAN_ALL_EVENTS);

  /* Включение событий передающего и принимающего FIFO, а так же модуля */
  if(MCP2518FD_TransmitChannelEventEnable(APP_TX_FIFO, CAN_TX_FIFO_NOT_FULL_EVENT) != 0) Fatal_Error("Init MCP2518FD", "Enable TX FIFO Event");
  if(MCP2518FD_ReceiveChannelEventEnable(APP_RX_FIFO, CAN_RX_FIFO_NOT_EMPTY_EVENT) != 0) Fatal_Error("Init MCP2518FD", "Enable RX FIFO Event");
  if(MCP2518FD_ModuleEventEnable(CAN_RX_EVENT | CAN_BUS_ERROR_EVENT | CAN_SYSTEM_ERROR_EVENT | CAN_RX_OVERFLOW_EVENT) != 0)
    Fatal_Error("Init MCP2518FD", "Enable Module Events");


  uint8_t osc_byte;
  MCP2518FD_ReadByte(cREGADDR_CiINT + 3, &osc_byte);
  osc_byte |= 0x40;  // Bus Wake Up Interrupt Enable bit
  MCP2518FD_WriteByte(cREGADDR_CiINT + 3, osc_byte);
  MCP2518FD_ReadByte(cREGADDR_OSC, &osc_byte);
  osc_byte &= 0xF3;  // Enable Clock
  MCP2518FD_WriteByte(cREGADDR_OSC, osc_byte);
  vTaskDelay(pdMS_TO_TICKS(250));

  /* Установка режима Normal */
  if(MCP2518FD_SetOperationMode(CAN_NORMAL_MODE) != 0) Fatal_Error("Init MCP2518FD", "Set Normal Mode");
  vTaskDelay(pdMS_TO_TICKS(500));
  attempts = 50;
  do {
    mode = MCP2518FD_GetOperationMode();
    vTaskDelay(pdMS_TO_TICKS(50));
  } while(mode != CAN_NORMAL_MODE && --attempts > 0);
  if(mode != CAN_NORMAL_MODE) Fatal_Error("Init MCP2518FD", "Start Normal Mode");

  /* Диагностика */
  uint8_t errorStateByte = 0;
  if(MCP2518FD_ReadByte(cREGADDR_CiTREC + 2, &errorStateByte) == 0) {
    CAN_ERROR_STATE errorState = (CAN_ERROR_STATE) (errorStateByte & CAN_ERROR_ALL);
    SC_LOG_D("Init MCP2518FD", "CAN FD State: 0x%02X", errorState);
  } else SC_LOG_W("Init MCP2518FD", "Failed to read error state");
}
