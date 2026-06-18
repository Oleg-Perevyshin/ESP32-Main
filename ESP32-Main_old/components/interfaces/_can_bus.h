/* components/modules/interfaces.h */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_CAN_BUS)

#include <stddef.h>
#include <stdint.h>

/* Подготовка заголовка */
void prepare_can_identifier(const char* header, const char* argument, uint8_t TargetID, uint8_t ReturnID);

/* Передача пакета в CAN порт (используем расширенный идентификатор) */
void can_print(const char* header, const char* argument, const char* value);

/* Инициализация порта CAN */
void Init_CAN_Port(uint8_t priority, size_t task_size);

#endif