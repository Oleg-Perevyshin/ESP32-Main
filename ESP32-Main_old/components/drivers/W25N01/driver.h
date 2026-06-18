// components/ext_storage_w25n01/ext_storage_w25n01.h
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sdkconfig.h"

#define W25N01_PIN_NUM_CS 13

#if defined(CONFIG_USE_W25N01)

/* ********************************************************** */
/* Размонтирование файловой системы */
void Unmount_Ext_File_System(void);

/* ********************************************************** */
/* Монтирование файловой системы */
void Init_W25N01(uint8_t priority, size_t task_size);

/************************************************************************************/
/* Инициализация чип селекта W25N01 */
void W25N01_IO_Init(void);

#endif