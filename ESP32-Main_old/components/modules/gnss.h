/* components/modules/gnss.h */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_GNSS)

#include <stddef.h>
#include <stdint.h>

#if defined(CONFIG_USE_TAU951M_P2)
#include "../drivers/TAU951M-P2/driver.h"
#endif

/* Инициализация GNSS модуля */
void Init_GNSS(uint8_t priority, size_t task_size);

#endif