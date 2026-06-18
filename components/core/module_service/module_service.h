/* components/core/module_service/module_service.h */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "common.h"

/* Типы данных для параметров */
typedef enum {
  PT_NULL = 0,
  PT_BOOL,
  PT_U8,
  PT_I8,
  PT_U16,
  PT_I16,
  PT_U32,
  PT_I32,
  PT_F,
  PT_D,
  PT_STR,
  PT_BLOB,
  PT_TYPE_MAX,
} param_type_t;

/* Макросы работы с заголовком и аргументом */
#define BIND(_cat, _ha, _idx, _struct, _field, _type) \
  {.CatDevID = _cat, .ha = _ha, .index = _idx, .offset = offsetof(__typeof__(_struct), _field), .type = _type}

/* Привязка поля к параметру команды */
typedef struct {
  const char*  CatDevID; /* ID по каталогу */
  uint16_t     ha;       /* Совмещенный код заголовка и аргумента */
  uint8_t      index;    /* Индекс параметра (0..) */
  uint16_t     offset;   /* Смещение поля в структуре data */
  param_type_t type;     /* Тип параметра */
} ms_bind_entry_t;

/* Команда для отправки */
typedef struct {
  uint8_t     target_bus_id; /* Кому отправляем */
  uint8_t     return_bus_id; /* Кто должен ответить (0xFF = широковещательно) */
  uint16_t    ha;            /* Совмещенный код заголовка и аргумента */
  const void* params;        /* Данные параметров */
} protocol_command_t;

typedef struct {
  const char*            name;      /* "Roll", "Pitch", "Yaw", "IMU"... */
  void*                  data;      /* Указатель на данные */
  size_t                 data_size; /* Размер данных */
  const ms_bind_entry_t* bindings;  /* Привязки команд */
} module_descriptor_t;

/* ********************************************************** */
/* Инициализация и регистрация виртуальных модулей */
void Init_Module_Service(const module_descriptor_t* descriptors);

/* Перепривязка */
bool Module_Reassign(uint8_t bus_id, const char* new_bind_key);

/* Поиск данных модуля по ключу */
void* Module_FindInstance(const char* bind_key);

/* ********************************************************** */
/* Сборка CBOR пакета */
/* TBID - target_bus_id (устройство назначения) */
/* RBID - return_bus_id (устройство, которому целевое устройство должно ответить, 0x00 - нет ответа) */
/* HA - header + argument (совмещенный заголовок и аргумент из API) */
/* P1, Pn - передаваемые параметры согласно схемы */
/* { TBID: [RBID, HA, P1, ... Pn], ..., TBID: [RBID, HA, P1, ... Pn] } */
size_t Module_BuildPacket(const protocol_command_t* cmds, size_t cmd_count, uint8_t* buffer, size_t buffer_size);

/* Сборка широковещательного пакета */
size_t Module_BuildBroadcastPacket(const protocol_command_t* cmd, size_t param_count, uint8_t* buffer, size_t buffer_size);

/* Парсинг входящего пакета */
bool Module_ParsePacket(const uint8_t* data, size_t                                                                             len,
                        void (*handler)(uint8_t bus_id, uint16_t ha, const uint8_t* params, size_t param_len, void* ctx), void* ctx);

/* ********************************************************** */
/* Поиск bus_id по bind_key */
uint8_t Module_FindBusIdByBindKey(const char* bind_key);

/* Поиск bind_key по bus_id */
const char* get_bind_key_by_bus_id(uint8_t bus_id);
