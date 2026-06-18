/* components/system_console/system_console.h */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../../main/main.h"

/* ********************************************************** */
/* Передача пакета в отладочный порт [SOH]HEADER[US]Key[STX]Value[ETX]CRC8[EOT] */
void DEBUG_PRINT(const char* header, const char* argument, const char* format, ...);

/* Инициализация порта отладки */
void Init_Debug_Port(uint8_t priority, size_t task_size, debug_port_t new_port);
