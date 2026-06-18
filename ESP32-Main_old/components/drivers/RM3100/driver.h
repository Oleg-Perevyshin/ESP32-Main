/********************************************************************************************************************/
/* components/magnetometer/rm3100/header.h — заголовочный файл конфигурации и интерфейса RM3100 */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_RM3100)

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#pragma pack(push, 1)

/* Конфиг и управление: CMM + TMRC + POLL + HSHAKE + BIST (без STE) + STATUS.DRDY */
typedef union {
  struct {
    /* CMM */
    uint32_t mode                          : 1;  // start/stop CMM
    uint32_t drdy_trigger_condition        : 1;  // DRDY mode (0=after full seq, 1=after any axis)

    /* TMRC - полный байт */
    uint32_t cmm_data_rate                 : 8;

    /* HSHAKE (режим сброса DRDY) */
    uint32_t drdy_clear_condition          : 4;

    /* BIST (только конфиг, запуск STE скрыт «под капотом») */
    uint32_t lr_periods_bist               : 2;
    uint32_t timeout_period_for_lr_periods : 2;
    uint32_t ste                           : 1;

    /* STATUS */
    uint32_t status                        : 1;  // read-only флаг готовности данных

    /* запас до 32 бит */
    uint32_t                               : 12;
  } bitfield;
  uint32_t word;
} CFG_t;

/* */
typedef union {
  struct {
    uint32_t cycle_count : 16;
    uint32_t enable_cmm  : 1;
    uint32_t enable_poll : 1;
    int32_t  offset      : 10;
    uint32_t reserved    : 4;
  } bitfield;
  uint32_t word;
} AXIS_X_Settings_t;

/* */
typedef union {
  struct {
    uint32_t cycle_count : 16;
    uint32_t enable_cmm  : 1;
    uint32_t enable_poll : 1;
    int32_t  offset      : 10;
    uint32_t reserved    : 4;
  } bitfield;
  uint32_t word;
} AXIS_Y_Settings_t;

/* */
typedef union {
  struct {
    uint32_t cycle_count : 16;
    uint32_t enable_cmm  : 1;
    uint32_t enable_poll : 1;
    int32_t  offset      : 10;
    uint32_t reserved    : 4;
  } bitfield;
  uint32_t word;
} AXIS_Z_Settings_t;


/* Общая структура RM3100 */
typedef struct {
  uint32_t          action;         // обработка действий
  CFG_t             settings;       // конфигурация и управление (CMM, TMRC, POLL, HSHAKE, BIST, STATUS)
  AXIS_X_Settings_t axisxsettings;  // настройка оси x
  AXIS_Y_Settings_t axisysettings;  // настройка оси y
  AXIS_Z_Settings_t axiszsettings;  // настройка оси z
} RM3100_t;

#pragma pack(pop)

/********************************************************************************************************************/
/* Возможные состояния ошибок HSHAKE */
typedef enum {
  NACK_NONE         = 1,
  NACK_UNDEFINED    = 2,
  NACK_CONFLICT     = 3,
  NACK_DATA_NOT_RDY = 4,
  NACK_0_1          = 5,
  NACK_0_2          = 6,
  NACK_1_2          = 7,
  NACK_ALL          = 8
} HSHAKE_NACK_STATUS;

/********************************************************************************************************************/
/* Режимы измерения */
typedef enum {
  MEAS_MODE_CONTINUOUS = 1,  // Непрерывный режим (CMM)
  MEAS_MODE_SINGLE     = 2   // Одиночный запуск (SMM/POLL)
} MeasurementMode;

/********************************************************************************************************************/
/* Структура инициализации CMM */
typedef struct {
  uint8_t CMM_EnDis;        // Старт/остановка CMM (START)
  uint8_t DRDY_WorkMode;    // Режим DRDM
  uint8_t CMM_Update_Rate;  // Частота обновления TMRC
} CMM_INIT_S;

/********************************************************************************************************************/
/*  */
typedef enum {
  NO_ACTION      = 1,
  SELFTEST       = 2,
  DEFAULT_CONFIG = 3,
} RM3100_Actions;

/* Глобальный объект ICM42688 с дефолтными настройками */
extern const RM3100_t RM3100_DefaultConfig;

int8_t   RM3100ReadMeasurementResult();                    // 5.5 Чтение результатов измерения
void     RM3100_ActionProcess();                           // Обработка действия
uint16_t RM3100ReadID();                                   // 5.6.3 Чтение REVID
uint8_t  RM3100GetStatus();
void     Init_RM3100(uint8_t priority, size_t task_size);  // Общая инициализация
int8_t   RM3100Configuration();

#endif