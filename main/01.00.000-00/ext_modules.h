/* main/01.00.000-00/ext_modules.h */
#pragma once
#include <stdint.h>


/* ********************************************************** */
/* Структура данных привода */
typedef struct __attribute__((packed)) {
  uint8_t mode;   /* Режим работы (управление по скорости / управление по положению) */
  int16_t pos;    /* Целевая позиция (угловая скорость / угол) */
  float   pid[3]; /* Коэффициенты PID: Kp, Ki, Kd */
} motion_data_t;

/* Структура данных IMU */
typedef struct __attribute__((packed)) {
  int16_t orientation[3]; /* Угловая ориентация в пространстве */
  int16_t offset[3];      /* Смещения */
} imu_data_t;

/* ********************************************************** */
/* Структура переменных для внешних модулей */
typedef struct {
  motion_data_t motor_roll;
  motion_data_t motor_pitch;
  motion_data_t motor_yaw;
  imu_data_t    imu;
} ext_mod_cfg_t;
extern ext_mod_cfg_t ext_mod_cfg;

/* ********************************************************** */
/* Инициализация внешних модулей */
void Init_Ext_Modules(const char* group_name);
