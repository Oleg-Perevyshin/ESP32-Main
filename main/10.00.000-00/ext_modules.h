/* main/00.00.000-00/ext_modules.h */
#pragma once
#include <stdint.h>

#include "common.h"

/* Структура ПИД-регулятора */
typedef struct {
  float P;     /* Пропорциональный коэффициент */
  float I;     /* Интегральный коэффициент */
  float D;     /* Дифференциальный коэффициент */
  float Limit; /* Максимальное значение выхода */
} PIDController_t;

/* Фильтр нижних частот */
typedef struct {
  float Tf; /* Постоянная времени фильтра */
} LowPassFilter_t;

/* ********************************************************** */
/* Структура данных привода */
typedef struct __attribute__((packed)) {
  uint8_t  mode;                    /* Режим работы (управление по скорости / управление по положению) */
  float    pos;                     /* Целевая позиция (угловая скорость / угол) */
  float    pid[3];                  /* Коэффициенты PID: Kp, Ki, Kd */
  bool     initialized;             /* Флаг, что мотор проинициализирован */
  uint32_t RunCnt;                  /* Количество запусков */
  char     DevSN[41];               /* Серийный номер */
  char     DevName[16];             /* Имя устройства */
  uint8_t  SCLogLevel;              /* Уровень логирования UART/USB */
  char     CatDevID[16];            /* CatDevID */
  uint32_t DevFW;                   /* Версия прошивки */
  uint8_t  BusDevID;                /* ID модуля, как правило CRC8 от серийного номера */
  uint8_t  TrgBusID;                /* ID модуля, которому назначен пакет */

  uint8_t         ControlMode;      /* Параметр, определяющий используемый контур управления */
  uint8_t         FOCModulation;    /* Параметр, определяющий алгоритм модуляции */
  uint8_t         TorqueController; /* Параметр, определяющий тип управления моментом */
  PIDController_t PIDVelocity;      /* ПИД скорости */
  PIDController_t PIDAngle;         /* ПИД положения */
  float           CurrentLimit;     /* Лимит тока */
  float           VelocityLimit;    /* Максимальная угловая скорость для позиционирования */
  float           VoltageLimit;     /* Максимальное напряжение для мотора */
  LowPassFilter_t LPFCurrentQ;      /* ФНЧ тока */
  LowPassFilter_t LPFCurrentD;      /* ФНЧ тока */
  LowPassFilter_t LPFVelocity;      /* ФНЧ скорости */
  LowPassFilter_t LPFAngle;         /* ФНЧ угла */
  float           SensorOffset;     /* Пользовательское смещение нуля сенсора */
  uint8_t         SensorDirection; /* По умолчанию CW. Если CCW, направление будет инвертировано относительно CW. Установить UNKNOWN для калибровки */
  float           ZeroElectricAngle; /* Абсолютный нулевой электрический угол - если доступен */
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

/* Инициализация внешних модулей */
void Init_Ext_Modules(const char* group_name);
