/* components/modules/display.h */

#pragma once

#include <driver/gpio.h>

#include "sdkconfig.h"


#if defined(CONFIG_USE_DISPLAY)

#include <stddef.h>
#include <stdint.h>

#include "../drivers/Display/driver.h"

// void Init_Display(uint8_t priority, size_t task_size);

#endif