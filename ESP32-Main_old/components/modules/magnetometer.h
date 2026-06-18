/* components/modules/magnetometer.h */

#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_MAGNETOMETER)

#if defined(CONFIG_USE_RM3100)
#include "../drivers/RM3100/driver.h"
#endif

#include <stddef.h>
#include <stdint.h>

void Init_Magn(uint8_t priority, size_t task_size);

/* ********************************************************** */
/* Режимы работы магнитометра */
typedef enum {
  IDLE_TASK            = 1, /* Пустой цикл */
  SINGLE_MODE_TASK     = 2, /* Одиночное чтение данных */
  CONTINUOUS_MODE_TASK = 3, /* Периодическое чтение данных */
  ACTION_TASK          = 4, /* Вспомогательные действия */
  DEFAULT_CONFIG_TASK  = 5,
  CRASH_TASK           = 6,
} magnetometer_task_t;
extern magnetometer_task_t flag_magnetometer_task;

typedef enum {
  TMRC_UNUSED  = 0,     // не используется
  TMRC_600HZ   = 2,     // ~1.7 ms
  TMRC_300HZ   = 3,     // ~3 ms
  TMRC_150HZ   = 7,     // ~7 ms
  TMRC_75HZ    = 13,    // ~13 ms
  TMRC_37HZ    = 27,    // ~27 ms
  TMRC_18HZ    = 55,    // ~55 ms
  TMRC_9HZ     = 110,   // ~110 ms
  TMRC_4_5HZ   = 220,   // ~220 ms
  TMRC_2_3HZ   = 440,   // ~440 ms
  TMRC_1_2HZ   = 800,   // ~0.8 s
  TMRC_0_6HZ   = 1600,  // ~1.6 s
  TMRC_0_3HZ   = 3300,  // ~3.3 s
  TMRC_0_15HZ  = 6700,  // ~6.7 s
  TMRC_0_075HZ = 13000  // ~13 s
} RM3100_TmrcRate_t;


#endif