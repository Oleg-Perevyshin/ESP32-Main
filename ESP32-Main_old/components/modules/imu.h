/* components/modules/imu.h */

#pragma once

#include <driver/gpio.h>

#include "sdkconfig.h"

#if defined(CONFIG_USE_IMU)

#include <stddef.h>
#include <stdint.h>

#if defined(CONFIG_USE_ICM42688)
#include "../drivers/ICM42688/config.h"
#include "../drivers/ICM42688/driver.h"
#endif

void Init_IMU(uint8_t priority, size_t task_size);

#endif