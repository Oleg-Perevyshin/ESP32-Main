/* components/ui/display.h */
/* ********************************************************** */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_DISPLAY)

#include <stddef.h>
#include <stdint.h>

void Display_IO_Init(void);
void Init_Display(uint8_t priority, size_t task_size);

#endif