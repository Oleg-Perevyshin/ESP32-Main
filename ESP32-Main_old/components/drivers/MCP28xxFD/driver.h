/* components/can_bus/driver_mcp28xxfd/api.h */
/*******************************************************************************
 CAN FD SPI Driver
 API function prototypes for MCP2517FD, and MCP2518FD
*******************************************************************************/
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_MCP2518FD)

// *****************************************************************************
#include <driver/spi_master.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "defines.h"

// Transmit Channels
#define APP_TX_FIFO CAN_FIFO_CH2
// Receive Channels
#define APP_RX_FIFO CAN_FIFO_CH1

typedef uint8_t CANFDSPI_MODULE_ID;

extern CAN_BITTIME_SETUP selectedBitTime;

/* ********************************************************** */
/* Семафор для работы прерывания */
extern SemaphoreHandle_t CANFD_Int_Semaphore;

/* Глобальная переменная для хранения SPI дескриптора */
extern spi_device_handle_t CANFD_SPI_Handle;

/* Хэндлер семафора для MCP2518FD модуля */
extern SemaphoreHandle_t CANFD_SPI_SemaphoreHandler;

/* Подготовка заголовка */
void prepare_can_identifier(const char* header, const char* argument, uint8_t TargetID, uint8_t ReturnID);

/* Передача пакета в CAN порт (используем расширенный идентификатор) */
void can_print(const char* header, const char* argument, const uint8_t* value, size_t value_length);

/* Инициализация порта CAN */
void Init_CAN_Port(uint8_t priority, size_t task_size);

void FDCAN_SET_UpgradeStart();
void FDCAN_SET_UpgradeProcess();
void FDCAN_OK_UpgradeStart(uint8_t* data, uint8_t id);
void FDCAN_OK_UpgradeProcess(uint8_t* data, uint8_t id);
void FDCAN_OK_UpgradeCompleted(uint8_t id);
void FDCAN_ER_UpgradeProcess(uint8_t* data, uint8_t id);
void FDCAN_ER_UpgradeError(uint8_t id);
void FDCAN_ER_UpgradeCompleted(uint8_t id);
void FDCAN_ER_CheckApp(uint8_t id);

void Init_MCP2518FD(uint8_t priority, size_t task_size);

/* ********************************************************** */
/* Инициализация MCP2518FD в режиме CAN FD */
void Init_Driver();

/************************************************************************************/
/* Инициализация чип селекта RM3100 */
void MCP2518FD_IO_Init(void);

// *****************************************************************************
/* Reset */
int8_t MCP2518FD_Reset(void);

// *****************************************************************************
// Section: SPI Access Functions
// *****************************************************************************
/* SPI Byte */
int8_t MCP2518FD_ReadByte(uint16_t address, uint8_t* rxd);
int8_t MCP2518FD_WriteByte(uint16_t address, uint8_t txd);

/* SPI Word */
int8_t MCP2518FD_ReadWord(uint16_t address, uint32_t* rxd);
int8_t MCP2518FD_WriteWord(uint16_t address, uint32_t txd);

/* SPI Read Word */
int8_t MCP2518FD_ReadHalfWord(uint16_t address, uint16_t* rxd);
int8_t MCP2518FD_WriteHalfWord(uint16_t address, uint16_t txd);

/* SPI Byte Array */
int8_t MCP2518FD_ReadByteArray(uint16_t address, uint8_t* rxd, uint16_t nBytes);
int8_t MCP2518FD_WriteByteArray(uint16_t address, uint8_t* txd, uint16_t nBytes);

/* SPI Word Array */
int8_t MCP2518FD_ReadWordArray(uint16_t address, uint32_t* rxd, uint16_t nWords);
int8_t MCP2518FD_WriteWordArray(uint16_t address, uint32_t* txd, uint16_t nWords);

// *****************************************************************************
// Section: Configuration
// *****************************************************************************
/* CAN Control register configuration */
int8_t MCP2518FD_Configure(CAN_CONFIG* config);

/* Reset Configure object to reset values */
int8_t MCP2518FD_ResetConfigureObject(CAN_CONFIG* config);

// *****************************************************************************
/* Режим работы */
CAN_OPERATION_MODE MCP2518FD_GetOperationMode(void);
int8_t             MCP2518FD_SetOperationMode(CAN_OPERATION_MODE opMode);

// *****************************************************************************
// Section: CAN Transmit
// *****************************************************************************
/* Configure Transmit FIFO */
int8_t MCP2518FD_TransmitChannelConfigure(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_CONFIG* config);

/* Reset TransmitChannelConfigure object to reset values */
int8_t MCP2518FD_TransmitChannelConfigureObjectReset(CAN_TX_FIFO_CONFIG* config);

/* Configure Transmit Queue */
int8_t MCP2518FD_TransmitQueueConfigure(CAN_TX_QUEUE_CONFIG* config);

/* Reset TransmitQueueConfigure object to reset values */
int8_t MCP2518FD_TransmitQueueConfigureObjectReset(CAN_TX_QUEUE_CONFIG* config);

/* TX Channel Load (Loads data into Transmit channel. Requests transmission, if flush==true) */
int8_t MCP2518FD_TransmitChannelLoad(CAN_FIFO_CHANNEL channel, CAN_TX_MSGOBJ* txObj, uint8_t* txd, uint32_t txdNumBytes, bool flush);

/* TX Queue Load (Loads data into Transmit Queue. Requests transmission, if flush==true) */
static inline int8_t MCP2518FD_TransmitQueueLoad(CAN_TX_MSGOBJ* txObj, uint8_t* txd, uint32_t txdNumBytes, bool flush) {
  return MCP2518FD_TransmitChannelLoad(CAN_TXQUEUE_CH0, txObj, txd, txdNumBytes, flush);
}

/* TX Channel Flush (Set TXREG of one channel) */
int8_t               MCP2518FD_TransmitChannelFlush(CAN_FIFO_CHANNEL channel);
static inline int8_t MCP2518FD_TransmitQueueFlush(void) { return MCP2518FD_TransmitChannelFlush(CAN_TXQUEUE_CH0); }

/* Transmit Channel Status Get */
int8_t               MCP2518FD_TransmitChannelStatusGet(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_STATUS* status);
static inline int8_t MCP2518FD_TransmitQueueStatusGet(CAN_TX_FIFO_STATUS* status) { return MCP2518FD_TransmitChannelStatusGet(CAN_TXQUEUE_CH0, status); }

/* Transmit FIFO Reset */
int8_t               MCP2518FD_TransmitChannelReset(CAN_FIFO_CHANNEL channel);
static inline int8_t MCP2518FD_TransmitQueueReset(void) { return MCP2518FD_TransmitChannelReset(CAN_TXQUEUE_CH0); }

/* Transmit FIFO Update (Sets UINC of the transmit channel. Requests transmission, if flush==true) */
int8_t               MCP2518FD_TransmitChannelUpdate(CAN_FIFO_CHANNEL channel, bool flush);
static inline int8_t MCP2518FD_TransmitQueueUpdate(bool flush) { return MCP2518FD_TransmitChannelUpdate(CAN_TXQUEUE_CH0, flush); }

/* Request transmissions using TXREQ register */
int8_t MCP2518FD_TransmitRequestSet(CAN_TXREQ_CHANNEL txreq);

/* Get TXREQ register */
int8_t MCP2518FD_TransmitRequestGet(uint32_t* txreq);

/* Abort transmission of single FIFO (Abort transmission of TXQ) */
int8_t               MCP2518FD_TransmitChannelAbort(CAN_FIFO_CHANNEL channel);
static inline int8_t MCP2518FD_TransmitQueueAbort(void) { return MCP2518FD_TransmitChannelAbort(CAN_TXQUEUE_CH0); }

/* Abort All transmissions */
int8_t MCP2518FD_TransmitAbortAll(void);

/* Set Transmit Bandwidth Sharing Delay */
int8_t MCP2518FD_TransmitBandWidthSharingSet(CAN_TX_BANDWITH_SHARING txbws);


// *****************************************************************************
// Section: CAN Receive
// *****************************************************************************
/* Filter Object Configuration (Configures ID of filter object) */
int8_t MCP2518FD_FilterObjectConfigure(CAN_FILTER filter, CAN_FILTEROBJ_ID* id);

/* Filter Mask Configuration (Configures Mask of filter object) */
int8_t MCP2518FD_FilterMaskConfigure(CAN_FILTER filter, CAN_MASKOBJ_ID* mask);

/* Link Filter to FIFO (Initializes the Pointer from Filter to FIFO. Enables or disables the Filter.) */
int8_t MCP2518FD_FilterToFifoLink(CAN_FILTER filter, CAN_FIFO_CHANNEL channel, bool enable);

/* Filter Enable */
int8_t MCP2518FD_FilterEnable(CAN_FILTER filter);

/* Filter Disable */
int8_t MCP2518FD_FilterDisable(CAN_FILTER filter);

/* Set Device Net Filter Count */
int8_t MCP2518FD_DeviceNetFilterCountSet(CAN_DNET_FILTER_SIZE dnfc);

/* Configure Receive FIFO */
int8_t MCP2518FD_ReceiveChannelConfigure(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_CONFIG* config);

/* Reset ReceiveChannelConfigure object to reset value */
int8_t MCP2518FD_ReceiveChannelConfigureObjectReset(CAN_RX_FIFO_CONFIG* config);

/* Receive Channel Status Get */
int8_t MCP2518FD_ReceiveChannelStatusGet(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_STATUS* status);

/* Get Received Message (Reads Received message from channel) */
int8_t MCP2518FD_ReceiveMessageGet(CAN_FIFO_CHANNEL channel, CAN_RX_MSGOBJ* rxObj, uint8_t* rxd, uint8_t nBytes);

/* Receive FIFO Reset */
int8_t MCP2518FD_ReceiveChannelReset(CAN_FIFO_CHANNEL channel);

/* Receive FIFO Update (Sets UINC of the receive channel) */
int8_t MCP2518FD_ReceiveChannelUpdate(CAN_FIFO_CHANNEL channel);


// *****************************************************************************
// Section: Transmit Event FIFO
// *****************************************************************************
/* Transmit Event FIFO Status Get */
int8_t MCP2518FD_TefStatusGet(CAN_TEF_FIFO_STATUS* status);

/* Get Transmit Event FIFO Message (Reads Transmit Event FIFO message) */
int8_t MCP2518FD_TefMessageGet(CAN_TEF_MSGOBJ* tefObj);

/* Transmit Event FIFO Reset */
int8_t MCP2518FD_TefReset(void);

/* Transmit Event FIFO Update */
/* Sets UINC of the TEF */
int8_t MCP2518FD_TefUpdate(void);

/* Configure Transmit Event FIFO */
int8_t MCP2518FD_TefConfigure(CAN_TEF_CONFIG* config);

/* Reset TefConfigure object to reset value */
int8_t MCP2518FD_TefConfigureObjectReset(CAN_TEF_CONFIG* config);


// *****************************************************************************
// Section: Module Events
// *****************************************************************************
/* Module Event Get (Reads interrupt Flags) */
int8_t MCP2518FD_ModuleEventGet(CAN_MODULE_EVENT* flags);

/* Module Event Enable (Enables interrupts) */
int8_t MCP2518FD_ModuleEventEnable(CAN_MODULE_EVENT flags);

/* Module Event Disable (Disables interrupts) */
int8_t MCP2518FD_ModuleEventDisable(CAN_MODULE_EVENT flags);

/* Module Event Clear (Clears interrupt Flags) */
int8_t MCP2518FD_ModuleEventClear(CAN_MODULE_EVENT flags);

/* Get RX Code */
int8_t MCP2518FD_ModuleEventRxCodeGet(CAN_RXCODE* rxCode);

/* Get TX Code */
int8_t MCP2518FD_ModuleEventTxCodeGet(CAN_TXCODE* txCode);

/* Get Filter Hit */
int8_t MCP2518FD_ModuleEventFilterHitGet(CAN_FILTER* filterHit);

/* Get ICODE */
int8_t MCP2518FD_ModuleEventIcodeGet(CAN_ICODE* icode);

// *****************************************************************************
// Section: Transmit FIFO Events
// *****************************************************************************
/* Transmit FIFO Event Get (Reads Transmit FIFO interrupt Flags) */
int8_t MCP2518FD_TransmitChannelEventGet(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_EVENT* flags);

/* Transmit Queue Event Get (Reads Transmit Queue interrupt Flags) */
static inline int8_t MCP2518FD_TransmitQueueEventGet(CAN_TX_FIFO_EVENT* flags) { return MCP2518FD_TransmitChannelEventGet(CAN_TXQUEUE_CH0, flags); }

/* Get pending interrupts of all transmit FIFOs */
int8_t MCP2518FD_TransmitEventGet(uint32_t* txif);

/* Get pending TXATIF of all transmit FIFOs */
int8_t MCP2518FD_TransmitEventAttemptGet(uint32_t* txatif);

/* Transmit FIFO Index Get (Reads Transmit FIFO Index) */
int8_t               MCP2518FD_TransmitChannelIndexGet(CAN_FIFO_CHANNEL channel, uint8_t* idx);
static inline int8_t MCP2518FD_TransmitQueueIndexGet(uint8_t* idx) { return MCP2518FD_TransmitChannelIndexGet(CAN_TXQUEUE_CH0, idx); }

/* Transmit FIFO Event Enable (Enables Transmit FIFO interrupts) */
int8_t               MCP2518FD_TransmitChannelEventEnable(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_EVENT flags);
static inline int8_t MCP2518FD_TransmitQueueEventEnable(CAN_TX_FIFO_EVENT flags) { return MCP2518FD_TransmitChannelEventEnable(CAN_TXQUEUE_CH0, flags); }

/* Transmit FIFO Event Disable (Disables Transmit FIFO interrupts) */
int8_t               MCP2518FD_TransmitChannelEventDisable(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_EVENT flags);
static inline int8_t MCP2518FD_TransmitQueueEventDisable(CAN_TX_FIFO_EVENT flags) { return MCP2518FD_TransmitChannelEventDisable(CAN_TXQUEUE_CH0, flags); }

/* Transmit FIFO Event Clear (Clears Transmit FIFO Attempts Exhausted interrupt Flag) */
int8_t               MCP2518FD_TransmitChannelEventAttemptClear(CAN_FIFO_CHANNEL channel);
static inline int8_t MCP2518FD_TransmitQueueEventAttemptClear(void) { return MCP2518FD_TransmitChannelEventAttemptClear(CAN_TXQUEUE_CH0); }

// *****************************************************************************
// Section: Receive FIFO Events
// *****************************************************************************
/* Receive FIFO Event Get (Reads Receive FIFO interrupt Flags) */
int8_t MCP2518FD_ReceiveChannelEventGet(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT* flags);

/* Get pending interrupts of all receive FIFOs */
int8_t MCP2518FD_ReceiveEventGet(uint32_t* rxif);

/* Get pending RXOVIF of all receive FIFOs */
int8_t MCP2518FD_ReceiveEventOverflowGet(uint32_t* rxovif);

/* Receive FIFO Index Get (Reads Receive FIFO Index) */
int8_t MCP2518FD_ReceiveChannelIndexGet(CAN_FIFO_CHANNEL channel, uint8_t* idx);

/* Receive FIFO Event Enable (Enables Receive FIFO interrupts) */
int8_t MCP2518FD_ReceiveChannelEventEnable(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT flags);

/* Receive FIFO Event Disable (Disables Receive FIFO interrupts) */
int8_t MCP2518FD_ReceiveChannelEventDisable(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_EVENT flags);

/* Receive FIFO Event Clear (Clears Receive FIFO Overflow interrupt Flag) */
int8_t MCP2518FD_ReceiveChannelEventOverflowClear(CAN_FIFO_CHANNEL channel);

// *****************************************************************************
// Section: Transmit Event FIFO Events
// *****************************************************************************
/* Transmit Event FIFO Event Get (Reads Transmit Event FIFO interrupt Flags) */
int8_t MCP2518FD_TefEventGet(CAN_TEF_FIFO_EVENT* flags);

/* Transmit Event FIFO Event Enable (Enables Transmit Event FIFO interrupts) */
int8_t MCP2518FD_TefEventEnable(CAN_TEF_FIFO_EVENT flags);

/* Transmit Event FIFO Event Disable (Disables Transmit Event FIFO interrupts) */
int8_t MCP2518FD_TefEventDisable(CAN_TEF_FIFO_EVENT flags);

/* Transmit Event FIFO Event Clear (Clears Transmit Event FIFO Overflow interrupt Flag) */
int8_t MCP2518FD_TefEventOverflowClear(void);

// *****************************************************************************
// Section: Error Handling
// *****************************************************************************
/* Transmit Error Count Get */
int8_t MCP2518FD_ErrorCountTransmitGet(uint8_t* tec);

/* Receive Error Count Get */
int8_t MCP2518FD_ErrorCountReceiveGet(uint8_t* rec);

/* Error State Get */
int8_t MCP2518FD_ErrorStateGet(CAN_ERROR_STATE* flags);

/* Error Counts and Error State Get (Returns content of complete CiTREC) */
int8_t MCP2518FD_ErrorCountStateGet(uint8_t* tec, uint8_t* rec, CAN_ERROR_STATE* flags);

/* Get Bus Diagnostic Registers: all data at once, since we want to keep them in synch */
int8_t MCP2518FD_BusDiagnosticsGet(CAN_BUS_DIAGNOSTIC* bd);

/* Clear Bus Diagnostic Registers */
int8_t MCP2518FD_BusDiagnosticsClear(void);

// *****************************************************************************
// Section: ECC
// *****************************************************************************
/* Enable ECC */
int8_t MCP2518FD_ECC_Enable(void);

/* Disable ECC */
int8_t MCP2518FD_EccDisable(void);

/* ECC Event Get */
int8_t MCP2518FD_EccEventGet(CAN_ECC_EVENT* flags);

/* Set ECC Parity */
int8_t MCP2518FD_EccParitySet(uint8_t parity);

/* Get ECC Parity */
int8_t MCP2518FD_EccParityGet(uint8_t* parity);

/* Get ECC Error Address */
int8_t MCP2518FD_EccErrorAddressGet(uint16_t* a);

/* ECC Event Enable */
int8_t MCP2518FD_EccEventEnable(CAN_ECC_EVENT flags);

/* ECC Event Disable */
int8_t MCP2518FD_EccEventDisable(CAN_ECC_EVENT flags);

/* ECC Event Clear */
int8_t MCP2518FD_EccEventClear(CAN_ECC_EVENT flags);

/* Initialize RAM */
int8_t MCP2518FD_Init_RAM(uint8_t d);


// *****************************************************************************
// Section: CRC
// *****************************************************************************
/* CRC Event Enable */
int8_t MCP2518FD_CrcEventEnable(CAN_CRC_EVENT flags);

/* CRC Event Disable */
int8_t MCP2518FD_CrcEventDisable(CAN_CRC_EVENT flags);

/* CRC Event Clear */
int8_t MCP2518FD_CrcEventClear(CAN_CRC_EVENT flags);

/* CRC Event Get */
int8_t MCP2518FD_CrcEventGet(CAN_CRC_EVENT* flags);

/* Get CRC Value from device */
int8_t MCP2518FD_CrcValueGet(uint16_t* crc);


// *****************************************************************************
// Section: Time Stamp
// *****************************************************************************
/* Time Stamp Enable */
int8_t MCP2518FD_TimeStampEnable(void);

/* Time Stamp Disable */
int8_t MCP2518FD_TimeStampDisable(void);

/* Time Stamp Get */
int8_t MCP2518FD_TimeStampGet(uint32_t* ts);

/* Time Stamp Set */
int8_t MCP2518FD_TimeStampSet(uint32_t ts);

/* Time Stamp Mode Configure */
int8_t MCP2518FD_TimeStampModeConfigure(CAN_TS_MODE mode);

/* Time Stamp Prescaler Set */
int8_t MCP2518FD_TimeStampPrescalerSet(uint16_t ps);

// *****************************************************************************
// Section: Oscillator and Bit Time
// *****************************************************************************
/* Enable oscillator to wake-up from sleep */
int8_t MCP2518FD_OscillatorEnable(void);

/* Set Oscillator Control */
int8_t MCP2518FD_OscillatorControlSet(CAN_OSC_CTRL ctrl);
int8_t MCP2518FD_OscillatorControlObjectReset(CAN_OSC_CTRL* ctrl);

/* Get Oscillator Status */
int8_t MCP2518FD_OscillatorStatusGet(CAN_OSC_STATUS* status);

/* Configure Bit Time registers (based on CAN clock speed) */
int8_t MCP2518FD_BitTimeConfigure(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode, CAN_SYSCLK_SPEED clk);

/* Configure Nominal bit time for 40MHz system clock */
int8_t MCP2518FD_BitTimeConfigureNominal40MHz(CAN_BITTIME_SETUP bitTime);

/* Configure Data bit time for 40MHz system clock */
int8_t MCP2518FD_BitTimeConfigureData40MHz(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode);

/* Configure Nominal bit time for 20MHz system clock */
int8_t MCP2518FD_BitTimeConfigureNominal20MHz(CAN_BITTIME_SETUP bitTime);

/* Configure Data bit time for 20MHz system clock */
int8_t MCP2518FD_BitTimeConfigureData20MHz(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode);

/* Configure Nominal bit time for 10MHz system clock */
int8_t MCP2518FD_BitTimeConfigureNominal10MHz(CAN_BITTIME_SETUP bitTime);

/* Configure Data bit time for 10MHz system clock */
int8_t MCP2518FD_BitTimeConfigureData10MHz(CAN_BITTIME_SETUP bitTime, CAN_SSP_MODE sspMode);


// *****************************************************************************
// Section: GPIO
// *****************************************************************************
/* Initialize GPIO Mode */
int8_t MCP2518FD_GpioModeConfigure(GPIO_PIN_MODE gpio0, GPIO_PIN_MODE gpio1);

/* Initialize GPIO Direction */
int8_t MCP2518FD_GpioDirectionConfigure(GPIO_PIN_DIRECTION gpio0, GPIO_PIN_DIRECTION gpio1);

/* Enable Transceiver Standby Control */
int8_t MCP2518FD_GpioStandbyControlEnable(void);

/* Disable Transceiver Standby Control */
int8_t MCP2518FD_GpioStandbyControlDisable(void);

/* Configure Open Drain Interrupts */
int8_t MCP2518FD_GpioInterruptPinsOpenDrainConfigure(GPIO_OPEN_DRAIN_MODE mode);

/* Configure Open Drain TXCAN */
int8_t MCP2518FD_GpioTransmitPinOpenDrainConfigure(GPIO_OPEN_DRAIN_MODE mode);

/* GPIO Output Pin Set */
int8_t MCP2518FD_GpioPinSet(GPIO_PIN_POS pos, GPIO_PIN_STATE latch);

/* GPIO Input Pin Read */
int8_t MCP2518FD_GpioPinRead(GPIO_PIN_POS pos, GPIO_PIN_STATE* state);

/* Configure CLKO Pin */
int8_t MCP2518FD_GpioClockOutputConfigure(GPIO_CLKO_MODE mode);


// *****************************************************************************
// Section: Miscellaneous
// *****************************************************************************
/* DLC to number of actual data bytes conversion */
uint32_t MCP2518FD_DlcToDataBytes(CAN_DLC dlc);

/* FIFO Index Get */
int8_t MCP2518FD_FifoIndexGet(CAN_FIFO_CHANNEL channel, uint8_t* mi);

/* Calculate CRC16 */
uint16_t MCP2518FD_CalculateCRC16(uint8_t* data, uint16_t size);

/* Data bytes to DLC conversion */
CAN_DLC MCP2518FD_DataBytesToDlc(uint8_t n);

#endif