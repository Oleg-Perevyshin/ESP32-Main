/* components/core/module_service/module_service.c */
#include "module_service.h"

#include <endian.h>
#include <math.h>

#include "config_service.h"
#include "system_console.h"

/* ********************************************************** */
#define MAX_BUS_ID_HASH    256 /* Простая хеш-таблица */
#define MAX_PARAMS_PER_CMD 8

/* Виртуальный модуль */
typedef struct {
  char                   bind_key[16]; /* Ключ привязки */
  void*                  inst_data;    /* Данные модуля */
  size_t                 inst_size;    /* Размер данных */
  const ms_bind_entry_t* bindings;     /* Привязки команд */
} virtual_module_t;

/* Кэш для быстрого доступа к реальным модулям */
typedef struct real_module_cache {
  uint8_t                   bus_id;         /* Ключ поиска */
  char                      bind_key[16];   /* Текущий ключ привязки */
  char                      cat_dev_id[16]; /* Кэшированный CatDevID */
  const mod_list_t*         mod;            /* Указатель на оригинал в mcfg */
  struct real_module_cache* next;           /* Для хеш-таблицы */
} real_module_cache_t;

/* Контекст сервиса */
static struct {
  /* Виртуальные модули */
  virtual_module_t virtuals[MAX_EXT_MODULES];
  uint8_t          virtual_count;

  /* Кэш реальных модулей (для быстрого доступа) */
  real_module_cache_t real_cache[MAX_EXT_MODULES];
  uint8_t             real_count;

  /* Прямой доступ по bus_id (0xFF = нет модуля) */
  uint8_t bus_id_to_index[256]; /* Индекс в real_cache или 0xFF */

  /* Обратный поиск: bind_key -> bus_id */
  struct {
    char    bind_key[16];
    uint8_t bus_id;
  } bind_to_bus[MAX_EXT_MODULES];
  uint8_t bind_to_bus_count;

  /* Список всех bind_key для JSON */
  char   bind_keys[MAX_EXT_MODULES][16];
  size_t bind_key_count;

  /* Флаг необходимости синхронизации */
  bool need_sync;
} s_ctx = {0};

/* ********************************************************** */
/* Вспомогательная функция для поиска binding по CatDevID, HA и индексу */
static const ms_bind_entry_t* find_binding(const virtual_module_t* virt, const char* cat_dev_id, uint16_t ha, uint8_t index) {
  if(!virt || !virt->bindings || !cat_dev_id) return NULL;
  for(const ms_bind_entry_t* b = virt->bindings; b->CatDevID != NULL; b++) {
    if(strcmp(b->CatDevID, cat_dev_id) == 0 && b->ha == ha && b->index == index) { return b; }
  }
  return NULL;
}

/* Подсчет количества параметров для команды */
static uint8_t count_params(const virtual_module_t* virt, const char* cat_dev_id, uint16_t ha) {
  if(!virt || !virt->bindings || !cat_dev_id) return 0;
  uint8_t max_index = 0;
  for(const ms_bind_entry_t* b = virt->bindings; b->CatDevID != NULL; b++) {
    if(b->ha == ha && b->index >= max_index && strcmp(b->CatDevID, cat_dev_id) == 0) max_index = b->index + 1;
  }
  return max_index;
}

/* Поиск bus_id по bind_key */
uint8_t Module_FindBusIdByBindKey(const char* bind_key) {
  if(!bind_key) return 0;

  for(int i = 0; i < s_ctx.bind_to_bus_count; i++) {
    if(strcmp(s_ctx.bind_to_bus[i].bind_key, bind_key) == 0) { return s_ctx.bind_to_bus[i].bus_id; }
  }
  return 0;
}

/* ********************************************************** */
/* Синхронизация с реальными модулями */
static void sync_with_real_modules(void) {
  if(!s_ctx.need_sync) return;
  extern main_cfg_t mcfg;

  /* Сбрасываем таблицу быстрого доступа */
  memset(s_ctx.bus_id_to_index, 0xFF, sizeof(s_ctx.bus_id_to_index));
  s_ctx.real_count        = 0;
  s_ctx.bind_to_bus_count = 0;

  for(int i = 0; i < mcfg.ModCnt && i < MAX_EXT_MODULES; i++) {
    mod_list_t* mod = &mcfg.ModList[i];
    if(mod->ModBusID == 0) continue;
    real_module_cache_t* cache = &s_ctx.real_cache[s_ctx.real_count];
    memset(cache, 0, sizeof(real_module_cache_t));
    cache->bus_id = mod->ModBusID;
    strlcpy(cache->bind_key, mod->ModBindKey, sizeof(cache->bind_key));
    SC_LOG_D("Module Sync", "BindKey '%s' For BusID 0x%02X (%s)", mod->ModBindKey, mod->ModBusID, mod->ModSN);
    get_cat_dev_id_by_sn(cache->cat_dev_id, sizeof(cache->cat_dev_id), mod->ModSN);
    cache->mod                           = mod;
    s_ctx.bus_id_to_index[mod->ModBusID] = s_ctx.real_count;
    s_ctx.real_count++;

    /* Заполняем обратный поиск (если bind_key не пустой) */
    if(mod->ModBindKey[0] != '\0') {
      bool exists = false;
      for(int j = 0; j < s_ctx.bind_to_bus_count; j++) {
        if(strcmp(s_ctx.bind_to_bus[j].bind_key, mod->ModBindKey) == 0) {
          exists = true;
          break;
        }
      }
      if(!exists && s_ctx.bind_to_bus_count < MAX_EXT_MODULES) {
        strlcpy(s_ctx.bind_to_bus[s_ctx.bind_to_bus_count].bind_key, mod->ModBindKey, sizeof(s_ctx.bind_to_bus[0].bind_key));
        s_ctx.bind_to_bus[s_ctx.bind_to_bus_count].bus_id = mod->ModBusID;
        s_ctx.bind_to_bus_count++;
      }
    }
  }

  s_ctx.need_sync = false;
  SC_LOG_I("Module Sync", "Completed, Total Modules: %d", s_ctx.real_count);
}

/* Поиск по bus_id (O(1) - максимально быстро) */
static real_module_cache_t* find_real_by_bus_id(uint8_t bus_id) {
  uint8_t idx = s_ctx.bus_id_to_index[bus_id];
  if(idx == 0xFF || idx >= s_ctx.real_count) {
    SC_LOG_W("Module Find", "No Cache Entry For bus_id:%d, idx: %d", bus_id, idx);
    return NULL;
  }
  /* Проверяем целостность кэша */
  if(s_ctx.real_cache[idx].bus_id != bus_id) {
    SC_LOG_E("Module Find", "Cache Corrupted For bus_id:%d", bus_id);
    return NULL;
  }
  return &s_ctx.real_cache[idx];
}

/* ********************************************************** */
/* Инициализация и регистрация виртуальных модулей */
void Init_Module_Service(const module_descriptor_t* descriptors) {
  if(!descriptors) return SC_LOG_W("Init Module Service", "Descriptors NULL");
  s_ctx.virtual_count  = 0;
  s_ctx.bind_key_count = 0;
  for(size_t i = 0; i < MAX_EXT_MODULES; i++) {
    const module_descriptor_t* d = &descriptors[i];
    if(d->name == NULL) break;
    virtual_module_t* vm = &s_ctx.virtuals[s_ctx.virtual_count];
    memset(vm, 0, sizeof(virtual_module_t));
    strlcpy(vm->bind_key, d->name, sizeof(vm->bind_key));
    vm->inst_data = d->data;
    vm->inst_size = d->data_size;
    vm->bindings  = d->bindings;
    strlcpy(s_ctx.bind_keys[s_ctx.bind_key_count], d->name, sizeof(s_ctx.bind_keys[0]));
    s_ctx.bind_key_count++;
    s_ctx.virtual_count++;
  }
  s_ctx.need_sync = true;
  sync_with_real_modules();
  SC_LOG_I("Init Module Service", "");
}

/* Перепривязка */
bool Module_Reassign(uint8_t bus_id, const char* new_bind_key) {
  if(!new_bind_key) return false;
  extern main_cfg_t mcfg;

  /* Поиск модуля на шине */
  for(int i = 0; i < mcfg.ModCnt; i++) {
    mod_list_t* target = &mcfg.ModList[i];
    if(target->ModBusID != bus_id) continue;

    /* Проверка существования виртуального модуля */
    for(int v = 0; v < s_ctx.virtual_count; v++) {
      if(strcmp(s_ctx.virtuals[v].bind_key, new_bind_key) == 0) {
        strlcpy(target->ModBindKey, new_bind_key, sizeof(target->ModBindKey));
        SC_LOG_D("Module Reassign", "Updated BusID 0x%02X With BindKey '%s'", bus_id, new_bind_key);
        s_ctx.need_sync = true;
        sync_with_real_modules();
        Config_Save_NVS("CFG");
        return true;
      }
    }
    SC_LOG_W("Module Reassign", "Virtual Module '%s' Not Found", new_bind_key);
    return false;
  }
  SC_LOG_W("Module Reassign", "BusID 0x%02X Not Found", bus_id);
  return false;
}

/* Поиск данных модуля по ключу */
void* Module_FindInstance(const char* bind_key) {
  if(!bind_key) return NULL;
  for(int i = 0; i < s_ctx.virtual_count; i++) {
    if(strcmp(s_ctx.virtuals[i].bind_key, bind_key) == 0) return s_ctx.virtuals[i].inst_data;
  }
  return NULL;
}

/* ********************************************************** */
/* Размер типа для продвижения указателя */
typedef struct {
  const uint8_t* data;
  size_t         len;
} protocol_blob_t;
static inline size_t protocol_type_size(param_type_t type) {
  switch(type) {
    case PT_NULL: return 0;
    case PT_BOOL: return sizeof(bool);
    case PT_U8: return sizeof(uint8_t);
    case PT_I8: return sizeof(int8_t);
    case PT_U16: return sizeof(uint16_t);
    case PT_I16: return sizeof(int16_t);
    case PT_U32: return sizeof(uint32_t);
    case PT_I32: return sizeof(int32_t);
    case PT_F: return sizeof(float);
    case PT_D: return sizeof(double);
    case PT_STR: return sizeof(const char*);
    case PT_BLOB: return sizeof(protocol_blob_t);
    default: return 0;
  }
}

/* ********************************************************** */
/* Сборка CBOR пакета */
size_t Module_BuildPacket(const protocol_command_t* cmds, size_t cmd_count, uint8_t* buffer, size_t buffer_size) {
  if(!cmds || !buffer || buffer_size < 16) return 0;
  sync_with_real_modules();
  cbor_t enc;
  cbor_encoder_init(&enc, buffer, buffer_size);
  if(!cbor_encode_map_start(&enc, cmd_count)) return 0;
  for(size_t i = 0; i < cmd_count; i++) {
    real_module_cache_t* real = find_real_by_bus_id(cmds[i].target_bus_id);
    if(!real) {
      SC_LOG_W("Module", "No Real Module For bus_id %d", cmds[i].target_bus_id);
      return 0;
    }
    virtual_module_t* virt = NULL;
    for(int v = 0; v < s_ctx.virtual_count; v++) {
      if(strcmp(s_ctx.virtuals[v].bind_key, real->bind_key) == 0) {
        virt = &s_ctx.virtuals[v];
        break;
      }
    }
    if(!virt) {
      SC_LOG_W("Module", "No Virtual Module For bind_key '%s'", real->bind_key);
      return 0;
    }
    uint8_t param_cnt = count_params(virt, real->cat_dev_id, cmds[i].ha);
    if(!cbor_encode_uint(&enc, cmds[i].target_bus_id)) return 0;
    if(!cbor_encode_array_start(&enc, 2 + param_cnt)) return 0;
    if(!cbor_encode_uint(&enc, cmds[i].return_bus_id)) return 0;
    if(!cbor_encode_uint(&enc, cmds[i].ha)) return 0;
    for(uint8_t p = 0; p < param_cnt; p++) {
      const ms_bind_entry_t* bind = find_binding(virt, real->cat_dev_id, cmds[i].ha, p);
      if(!bind) {
        SC_LOG_W("Module", "Missing Binding For Index %d, HA:0x%04X", p, cmds[i].ha);
        return 0;
      }
      void* var_ptr = (uint8_t*) virt->inst_data + bind->offset;
      switch(bind->type) {
        case PT_NULL:
          if(!cbor_encode_null(&enc)) return 0;
          break;
        case PT_BOOL:
          if(!cbor_encode_bool(&enc, *(bool*) var_ptr)) return 0;
          break;
        case PT_U8:
          if(!cbor_encode_uint(&enc, *(uint8_t*) var_ptr)) return 0;
          break;
        case PT_U16:
          if(!cbor_encode_uint(&enc, *(uint16_t*) var_ptr)) return 0;
          break;
        case PT_U32:
          if(!cbor_encode_uint(&enc, *(uint32_t*) var_ptr)) return 0;
          break;
        case PT_I8:
          if(!cbor_encode_int(&enc, *(int8_t*) var_ptr)) return 0;
          break;
        case PT_I16:
          if(!cbor_encode_int(&enc, *(int16_t*) var_ptr)) return 0;
          break;
        case PT_I32:
          if(!cbor_encode_int(&enc, *(int32_t*) var_ptr)) return 0;
          break;
        case PT_F:
          if(!cbor_encode_float(&enc, *(float*) var_ptr)) return 0;
          break;
        case PT_D:
          if(!cbor_encode_double(&enc, *(double*) var_ptr)) return 0;
          break;
        case PT_STR:
          if(!cbor_encode_string(&enc, *(const char**) var_ptr)) return 0;
          break;
        case PT_BLOB: {
          protocol_blob_t* blob = (protocol_blob_t*) var_ptr;
          if(!cbor_encode_bytes(&enc, blob->data, blob->len)) return 0;
          break;
        }
        default: SC_LOG_W("Module", "Unsupported type %d", bind->type); return 0;
      }
    }
  }
  return cbor_encoder_get_size(&enc);
}

/* Сборка широковещательного пакета */
/* { TBID: [RBID, HA, Pn...] } */
size_t Module_BuildBroadcastPacket(const protocol_command_t* cmd, size_t param_count, uint8_t* buffer, size_t buffer_size) {
  if(!cmd || !buffer || buffer_size < 16) return 0;

  cbor_t enc;
  cbor_encoder_init(&enc, buffer, buffer_size);
  if(!cbor_encode_map_start(&enc, 1)) return 0;
  if(!cbor_encode_uint(&enc, cmd->target_bus_id)) return 0;
  if(!cbor_encode_array_start(&enc, 2 + param_count)) return 0;
  if(!cbor_encode_uint(&enc, cmd->return_bus_id)) return 0;
  if(!cbor_encode_uint(&enc, cmd->ha)) return 0;

  /* Параметры (если есть) */
  if(cmd->params && param_count > 0) {
    /* Кодируем параметры в зависимости от типа */
    /* Это упрощенный пример — нужно знать типы параметров */
    const uint8_t* param_ptr = (const uint8_t*) cmd->params;
    for(uint8_t i = 0; i < param_count; i++) {
      if(!cbor_encode_uint(&enc, param_ptr[i])) return 0;
    }
  }

  return cbor_encoder_get_size(&enc);
}

/* ********************************************************** */
/* Парсинг пакета */
/* Декодирование одного параметра */
static bool decode_param(cbor_t* parser, param_type_t type, void* value_out) {
  if(!parser || !value_out) return false;
  switch(type) {
    case PT_NULL: return cbor_decode_null(parser);
    case PT_BOOL: return cbor_decode_bool(parser, (bool*) value_out);
    case PT_U8: {
      uint32_t u32;
      if(!cbor_decode_uint(parser, &u32) || u32 > UINT8_MAX) return false;
      *(uint8_t*) value_out = (uint8_t) u32;
      return true;
    }
    case PT_U16: {
      uint32_t u32;
      if(!cbor_decode_uint(parser, &u32) || u32 > UINT16_MAX) return false;
      *(uint16_t*) value_out = (uint16_t) u32;
      return true;
    }
    case PT_U32: {
      uint32_t u32;
      if(!cbor_decode_uint(parser, &u32)) return false;
      *(uint32_t*) value_out = u32;
      return true;
    }
    case PT_I8: {
      int32_t i32;
      if(!cbor_decode_int(parser, &i32) || i32 < INT8_MIN || i32 > INT8_MAX) return false;
      *(int8_t*) value_out = (int8_t) i32;
      return true;
    }
    case PT_I16: {
      int32_t i32;
      if(!cbor_decode_int(parser, &i32) || i32 < INT16_MIN || i32 > INT16_MAX) return false;
      *(int16_t*) value_out = (int16_t) i32;
      return true;
    }
    case PT_I32: {
      int32_t i32;
      if(!cbor_decode_int(parser, &i32)) return false;
      *(int32_t*) value_out = i32;
      return true;
    }
    case PT_F: {
      float f;
      if(!cbor_decode_float(parser, &f)) return false;
      *(float*) value_out = f;
      return true;
    }
    case PT_D: {
      double d;
      if(!cbor_decode_double(parser, &d)) return false;
      *(double*) value_out = d;
      return true;
    }
    case PT_STR: {
      const char* str;
      size_t      len;
      if(!cbor_decode_string(parser, &str, &len)) return false;
      *(const char**) value_out = str;
      return true;
    }
    case PT_BLOB: {
      const uint8_t* data;
      size_t         len;
      if(!cbor_decode_bytes(parser, &data, &len)) return false;
      protocol_blob_t* blob = (protocol_blob_t*) value_out;
      blob->data            = data;
      blob->len             = len;
      return true;
    }
    default: return false;
  }
}

/* ********************************************************** */
/* Парсинг входящего пакета */
bool Module_ParsePacket(const uint8_t* data, size_t                                                                             len,
                        void (*handler)(uint8_t bus_id, uint16_t ha, const uint8_t* params, size_t param_len, void* ctx), void* ctx) {
  if(!data || len < 4) return false;

  /* Синхронизируемся с реальными модулями */
  if(s_ctx.need_sync) sync_with_real_modules();

  cbor_t parser;
  cbor_decoder_poe_init(&parser, (uint8_t*) data, len);

  /* Читаем map */
  size_t map_count;
  if(!cbor_decode_map_start(&parser, &map_count) || map_count == 0) {
    SC_LOG_W("Module Parse", "Invalid CBOR map");
    return false;
  }

  /* Буфер для параметров (на стеке, быстро) */
  uint8_t param_buffer[MAX_PARAMS_PER_CMD * 8];

  for(size_t i = 0; i < map_count; i++) {
    /* Читаем target_bus_id (ключ map) */
    uint32_t target_bus_id;
    if(!cbor_decode_uint(&parser, &target_bus_id) || target_bus_id > UINT8_MAX) {
      SC_LOG_W("Module Parse", "Failed to decode target_bus_id");
      return false;
    }

    /* Читаем массив команды */
    size_t array_count;
    if(!cbor_decode_array_start(&parser, &array_count) || array_count < 2) {
      SC_LOG_W("Module Parse", "Invalid command array");
      return false;
    }

    /* Читаем return_bus_id */
    uint32_t return_bus_id;
    if(!cbor_decode_uint(&parser, &return_bus_id) || return_bus_id > UINT8_MAX) {
      SC_LOG_W("Module Parse", "Failed to decode return_bus_id");
      return false;
    }

    /* Читаем HA */
    uint32_t ha_raw;
    if(!cbor_decode_uint(&parser, &ha_raw) || ha_raw > UINT16_MAX) {
      SC_LOG_W("Module Parse", "Failed to decode HA");
      return false;
    }
    uint16_t ha               = ha_raw;

    /* Находим реальный модуль по target_bus_id */
    // real_module_cache_t* real = NULL;
    // if(target_bus_id == 0xFF) {
    //   for(int m = 0; m < s_ctx.real_count; m++) {
    //     // process_command_for_module(&s_ctx.reals[m], return_bus_id, ha, &parser, array_count, handler, ctx);
    //   }
    //   continue;
    // } else {
    //   real = find_real_by_bus_id((uint8_t) target_bus_id);
    //   if(!real) {
    //     SC_LOG_W("Module Parse", "No Real Module For bus_id %d", target_bus_id);
    //     for(size_t j = 2; j < array_count; j++) {
    //       if(!cbor_skip_value(&parser)) return false;
    //     }
    //     continue;
    //   }
    //   // process_command_for_module(real, return_bus_id, ha, &parser, array_count, handler, ctx);
    // }

    real_module_cache_t* real = find_real_by_bus_id((uint8_t) target_bus_id);
    if(!real) {
      SC_LOG_W("Module Parse", "No real module for bus_id %d", target_bus_id);
      /* Пропускаем остаток массива */
      for(size_t j = 2; j < array_count; j++) {
        if(!cbor_skip_value(&parser)) return false;
      }
      continue;
    }

    /* Находим виртуальный модуль по bind_key */
    virtual_module_t* virt = NULL;
    for(int v = 0; v < s_ctx.virtual_count; v++) {
      if(strcmp(s_ctx.virtuals[v].bind_key, real->bind_key) == 0) {
        virt = &s_ctx.virtuals[v];
        break;
      }
    }

    if(!virt) {
      SC_LOG_W("Module Parse", "No virtual module for bind_key '%s'", real->bind_key);
      /* Пропускаем остаток массива */
      for(size_t j = 2; j < array_count; j++) {
        if(!cbor_skip_value(&parser)) return false;
      }
      continue;
    }

    /* Получаем схему команды из bindings */
    uint8_t param_cnt = count_params(virt, real->cat_dev_id, ha);
    if(param_cnt == 0) {
      SC_LOG_W("Module Parse", "No parameters defined for %s HA:0x%04X", real->cat_dev_id, ha);
      /* Пропускаем остаток массива */
      for(size_t j = 2; j < array_count; j++) {
        if(!cbor_skip_value(&parser)) return false;
      }
      continue;
    }

    /* Проверяем количество параметров в пакете */
    if(array_count - 2 != param_cnt) {
      SC_LOG_W("Module Parse", "Parameter count mismatch: expected %d, got %d", param_cnt, array_count - 2);
      /* Пропускаем остаток массива */
      for(size_t j = 2; j < array_count; j++) {
        if(!cbor_skip_value(&parser)) return false;
      }
      continue;
    }

    /* Декодируем параметры */
    uint8_t* param_ptr = param_buffer;
    bool     params_ok = true;

    for(uint8_t p = 0; p < param_cnt; p++) {
      /* Находим binding для этого параметра */
      const ms_bind_entry_t* bind = find_binding(virt, real->cat_dev_id, ha, p);
      if(!bind) {
        SC_LOG_W("Module Parse", "No binding for index %d", p);
        params_ok = false;
        break;
      }

      /* Декодируем параметр */
      if(!decode_param(&parser, bind->type, param_ptr)) {
        SC_LOG_W("Module Parse", "Failed to decode parameter %d", p);
        params_ok = false;
        break;
      }

      /* Продвигаем указатель */
      param_ptr += protocol_type_size(bind->type);
    }

    if(!params_ok) {
      SC_LOG_W("Module Parse", "Failed to decode parameters");
      continue;
    }

    /* Вычисляем длину параметров */
    size_t param_len = param_ptr - param_buffer;

    /* Логируем полученную команду */
    // SC_LOG_I("Module Parse", "Received from bus:%d (return to:%d) bind:'%s' HA:0x%04X params:%d", (uint16_t) target_bus_id, (uint16_t)
    // return_bus_id,
    //          real->bind_key, ha.raw, param_cnt);

    /* Применяем binding'и к данным модуля */
    param_ptr        = param_buffer;
    for(uint8_t p = 0; p < param_cnt; p++) {
      const ms_bind_entry_t* bind = find_binding(virt, real->cat_dev_id, ha, p);
      if(!bind) continue;

      /* Копируем данные в структуру модуля */
      void* dst = (uint8_t*) virt->inst_data + bind->offset;
      memcpy(dst, param_ptr, protocol_type_size(bind->type));

      /* Продвигаем указатель */
      param_ptr += protocol_type_size(bind->type);
    }

    /* Вызываем обработчик, если он предоставлен */
    if(handler) { handler((uint16_t) target_bus_id, ha, param_buffer, param_len, ctx); }
  }

  return true;
}

/* Поиск bind_key по bus_id */
const char* get_bind_key_by_bus_id(uint8_t bus_id) {
  real_module_cache_t* real = find_real_by_bus_id(bus_id);
  if(real) return real->bind_key;
  return NULL;
}

void BindModKey(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  const char* value = (const char*) data;
  JSON*       root  = GetRootData(value);
  if(!root) return SC_LOG_W("API SET ClearNVS", "Failed Parse JSON");
  JSON* mod_sn       = JSON_GetObjectItem(root, "ModSN");
  JSON* mod_bind_key = JSON_GetObjectItem(root, "ModBindKey");
  if(JSON_IsType(mod_sn, JSON_CHECK_STRING) && JSON_IsType(mod_bind_key, JSON_CHECK_STRING)) {
    for(int i = 0; i < mcfg.ModCnt; i++) {
      if(strcmp(mcfg.ModList[i].ModSN, mod_sn->value_str) == 0) {
        strlcpy(mcfg.ModList[i].ModBindKey, mod_bind_key->value_str, sizeof(mcfg.ModList[i].ModBindKey));
        SC_LOG_D("BindModKey", "Bound '%s' For %s", mod_bind_key->value_str, mod_sn->value_str);
        Module_Reassign(mcfg.ModList[i].ModBusID, mod_bind_key->value_str);
        break;
      }
    }
  }
  JSON* module_list = GetModuleList(ALL_MODULES, "CFG.ModList", 0);
  if(module_list) {
    print_iface(source_request, meta_data, module_list, LOG_INFO, "System", "Got Module List");
    JSON_Delete(module_list);
  } else SC_LOG_E("API GET ModuleList", "");
  if(root) JSON_Delete(root);
}
