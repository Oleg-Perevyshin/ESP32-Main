/* components/modules/imu.c */

#include "imu.h"

#if defined(CONFIG_USE_IMU)

#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../../main/main.h"
#include "../common/common.h"
#include "../system_console/system_console.h"

/* ********************************************************** */
/* Инициализация IMU */
void Init_IMU(uint8_t priority, size_t task_size) {
  vTaskDelay(pdMS_TO_TICKS(25));

#if defined(CONFIG_USE_ICM42688)
  /* Инициализация ICM42688 */
  Init_ICM42688(priority, task_size);
#endif

  DEBUG_PRINT(LOG_INFO, "Init IMU", "");
}

#endif