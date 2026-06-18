/* components/lora/lora.h */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_LORA)

#include <stddef.h>

/* Флаг работы подрежима обновления прошивки модуля LoRa */
extern uint8_t flag_lora_update;

void ParserLoRaGET(uint8_t module_id, const char* argument, const char* value);
void ParserLoRaSET(uint8_t module_id, const char* argument, const char* value);

#pragma pack(push, 1)
/* Структура пакета LoRa */
typedef struct {
  uint8_t  TargetID;     /* ID целевого модуля */
  uint8_t  ReturnID;     /* ID модуля куда вернуть данные (как правило ID текущего модуля) */
  uint8_t  HeaderCode;   /* Код заголовка */
  uint16_t ArgumentCode; /* Код аргумента */
  uint8_t  DataLen;      /* Длина данных */
  uint8_t  Data[130];    /* Данные (максимум 128 Байт данных в режиме обновления прошивки) */
  uint8_t  CRC;          /* Контрольная сумма CRC8 для TargetID + ReturnID + HeaderCode + ArgumentCode + data_len + data */
} lora_packet_t;

/* Структура ответа на поиск модулей и краткую информацию */
typedef struct {
  uint8_t  ModuleBusID;    /* ID модуля, как правило CRC8 от серийного номера */
  char     ModuleSN[41];   /* Серийный номер */
  char     ModuleName[27]; /* Имя устройства */
  uint32_t ModuleFW;       /* Версия прошивки */
} module_capture_info_t;

/* Полная структура настроек удаленного модуля LoRa */
typedef struct {
  uint8_t  ModuleBusID;       /* ID удаленного модуля (CRC8 от серийного модуля) */
  char     ModuleSN[41];      /* Серийный номер */
  char     ModuleName[27];    /* Имя устройства */
  uint32_t ModuleFW;          /* Версия прошивки */
  uint8_t  ModuleMode;        /* Режим работы модуля */
  uint8_t  SingleInterval;    /* Время сна между итерациями измерения */
  uint8_t  TelemetryInterval; /* Интервал передачи телеметрии в циклах чтения магнитометра */
  uint16_t MagneticThreshold; /* Порог абсолютной индукции магнитного поля (0...800) */
  uint16_t Frequency;         /* Частота (470..520 MHz) */
  uint8_t  TxPower;           /* Мощность передатчика (0..22dBm) */
  uint8_t  Bandwidth;         /* Ширина канала (0..6) */
  uint8_t  SpreadingFactor;   /* Спред фактор (5..12) */
} lora_module_config_t;

/* Настройки удаленного модуля LoRa, которые передаются для применения и сохранения */
typedef struct {
  uint8_t  ModuleBusID;       /* ID удаленного модуля (CRC8 от серийного модуля) */
  char     ModuleName[27];    /* Имя устройства */
  uint8_t  ModuleMode;        /* Режим работы модуля */
  uint8_t  SingleInterval;    /* Время сна между итерациями измерения */
  uint8_t  TelemetryInterval; /* Интервал передачи телеметрии в циклах чтения магнитометра */
  uint16_t MagneticThreshold; /* Порог абсолютной индукции магнитного поля (0...800) */
  uint16_t Frequency;         /* Частота (470..520 MHz) */
  uint8_t  TxPower;           /* Мощность передатчика (0..22dBm) */
  uint8_t  Bandwidth;         /* Ширина канала (0..6) */
  uint8_t  SpreadingFactor;   /* Спред фактор (5..12) */
} lora_module_config_save_t;

/* Ответ на запрос о начале обновления прошивки (размер полезных данных в кадре) */
typedef struct {
  uint8_t PayloadSize;
} lora_module_update_preparation_t;

/* Структура данных с текущим номером кадра во время обновления прошивки */
typedef struct {
  uint32_t FrameIndex; /* Номер текущего кадра */
} lora_module_current_frame_t;

/* Структура режима роботы LoRa модуля */
typedef struct {
  uint8_t ModuleMode; /* Режим работы модуля LoRa */
} lora_module_mode_t;

/* Уровень абсолютной индукции магнитного поля (0...800) */
typedef struct {
  uint16_t MagneticField;
} lora_module_stream_t;

/* Структура данных телеметрии от удаленного LoRa модуля (напряжение батареи, температура) */
typedef struct {
  uint8_t BatteryVoltage;
  int8_t  Temperature;
} lora_module_telemetry_t;
#pragma pack(pop)

/* ********************************************************** */
/* Функция формирования и отправки пакета LoRa */
void lora_print(uint8_t module_id, const char* header, const char* argument, const uint8_t* data, size_t data_len);

/* ********************************************************** */
/* Перезапуск модуля с новыми параметрами */
void Restart_LoRa(void);

/* Инициализация блока LoRa */
void Init_LoRa(uint8_t priority, size_t task_size);

#endif
