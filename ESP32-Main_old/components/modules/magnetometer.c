/* components/modules/magnetometer.c */

#include "magnetometer.h"

#if defined(CONFIG_USE_MAGNETOMETER)

#if defined(CONFIG_USE_RM3100)
#include "../drivers/RM3100/driver.h"
#endif

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <freertos/FreeRTOS.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../common/common.h"
#include "../core/system_console/system_console.h"


/* ********************************************************** */
/* Инициализация магнитометра */
void Init_Magn(uint8_t priority, size_t task_size) {
#if defined(CONFIG_USE_RM3100)
  Init_RM3100(priority, task_size);
#endif

  DEBUG_PRINT(LOG_INFO, "Init Magn", "");
}

#endif