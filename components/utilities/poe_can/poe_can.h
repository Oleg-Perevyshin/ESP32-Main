/* components/utilities/poe_can/poe_canfd.h */
#pragma once
#include <stdint.h>


/* Отправка пакета в драйвер CANFD */
void CANFD_Send(const char* header, const char* argument, const uint8_t* value, size_t value_length, uint8_t TrgBusID, uint8_t RetBusID);

/* Инициализация протокола POE-CANFD */
void Init_POE_CANFD(void);