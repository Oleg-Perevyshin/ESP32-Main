/* applications/dev_00_00_000_00/dev_00_00_000_00.h */

#pragma once

#if defined(DEV_00_00_000_00)

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mahony_filter.h"

typedef struct Device_00_00_000_00_t {
  ICM42688_t            ICM42688;       /* Драйвер (упакованный) */
  RM3100_t              RM3100;
  FilterSettings_t      FilterSettings; /* Фильтр (упакованный) */
  attitudeEulerAngles_t attitude;
} Device_00_00_000_00_t;

void Device_InitDefaults(Device_00_00_000_00_t* device);

/* ********************************************************** */
/* Инициализация  */
void Init_Orientation(uint8_t priority, size_t task_size);

#endif