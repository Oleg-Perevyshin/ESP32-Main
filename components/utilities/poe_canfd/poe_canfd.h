/* components/utilities/poe_canfd/poe_canfd.h */
#pragma once
#include <stdint.h>
#include <string.h>

#include "common.h"


/* Отправка пакета в драйвер CANFD */
void CAN_FD_Send(meta_data_t* meta_data, JSON* value);

/* Инициализация протокола POE-CANFD */
void Init_POE_CANFD(void);

/* Обработка CANFD сообщений */
void CANFD_DataProcess(uint32_t id, uint8_t dlc, uint8_t* RxData);
