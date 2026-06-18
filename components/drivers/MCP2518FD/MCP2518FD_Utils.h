/* components/drivers/MCP2518FD/MCP2518FD_Utils.h */
#pragma once
#include "MCP2518FD_Register.h"


int8_t             MCP2518FD_TransmitChannelLoad(CAN_FIFO_CHANNEL channel, CAN_TX_MSGOBJ* txObj, uint8_t* txd, uint32_t txdNumBytes, bool flush);
int8_t             MCP2518FD_ErrorCountStateGet(uint8_t* tec, uint8_t* rec, CAN_ERROR_STATE* flags);
int8_t             MCP2518FD_TransmitChannelStatusGet(CAN_FIFO_CHANNEL channel, CAN_TX_FIFO_STATUS* status);
int8_t             MCP2518FD_TransmitChannelReset(CAN_FIFO_CHANNEL channel);
uint32_t           MCP2518FD_DlcToDataBytes(CAN_DLC dlc);
int8_t             MCP2518FD_TransmitChannelFlush(CAN_FIFO_CHANNEL channel);
CAN_DLC            MCP2518FD_DataBytesToDlc(uint8_t n);
int8_t             MCP2518FD_ErrorStateGet(CAN_ERROR_STATE* flags);
int8_t             MCP2518FD_ModuleEventGet(CAN_MODULE_EVENT* flags);
int8_t             MCP2518FD_ReceiveChannelStatusGet(CAN_FIFO_CHANNEL channel, CAN_RX_FIFO_STATUS* status);
int8_t             MCP2518FD_ReceiveMessageGet(CAN_FIFO_CHANNEL channel, CAN_RX_MSGOBJ* rxObj, uint8_t* rxd, uint8_t nBytes);
int8_t             MCP2518FD_ReceiveChannelEventOverflowClear(CAN_FIFO_CHANNEL channel);
int8_t             MCP2518FD_ModuleEventClear(CAN_MODULE_EVENT flags);
int8_t             MCP2518FD_EccEventGet(CAN_ECC_EVENT* flags);
int8_t             MCP2518FD_EccEventClear(CAN_ECC_EVENT flags);
CAN_OPERATION_MODE MCP2518FD_GetOperationMode(void);
int8_t             MCP2518FD_ReceiveChannelReset(CAN_FIFO_CHANNEL channel);

/* Инициализация MCP2518FD в режиме CAN FD */
void Init_Driver(CAN_BITTIME_SETUP selectedBitTime);