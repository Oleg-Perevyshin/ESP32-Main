## Module Service

### Общее описание

Module Service — компонент для создания **виртуальных модулей** и управления их привязкой к **реальным устройствам** на шинах (CAN, UART, SPI и т.д.).

**Ключевая особенность:** все модули используют **единую глобальную схему команд**, что упрощает код и обеспечивает целостность протокола.

### Основные возможности

- ✅ Регистрация виртуальных модулей с данными и привязками команд
- ✅ Единая схема команд для всех модулей
- ✅ Автоматическая синхронизация со списком реальных модулей из `mcfg.ModList`
- ✅ Перепривязка реального модуля к другому виртуальному по строковому ключу
- ✅ Поиск экземпляра виртуального модуля по ключу
- ✅ Сборка CBOR-пакетов для отправки команд на модули
- ✅ Сохранение списка зарегистрированных модулей в NVS
- ✅ JSON-конфигурация со списком всех `bind_key`

### Структуры данных

#### Виртуальный модуль
```c
typedef struct {
  char                     bind_key[15];     // Ключ привязки ("roll")
  const char*              CatDevID;       // ID по каталогу ("00.00.000-00")
  void*                    inst_data;        // Указатель на данные модуля
  size_t                   inst_size;        // Размер данных
  const ms_bind_entry_t*   bindings;         // Массив привязок команд
  const ms_schema_entry_t* schema;           // Единая глобальная схема
} virtual_module_t;
```

#### Реальный модуль (из common.h)
```c
typedef struct {
  iface_t  ModIface;        // Интерфейс (CAN, UART...)
  uint8_t  ModBusID;        // ID на шине
  char     ModSN[41];       // Серийный номер
  char     ModName[16];     // Имя устройства
  uint32_t ModFW;           // Версия прошивки
  char     ModBindKey[15];  // Ключ привязки
} mod_list_t;
```

#### Схема команды
```c
typedef struct {
  const char*  CatDevID;        // ID по каталогу
  uint16_t     ha;                // Упакованные header + arg
  uint8_t      param_cnt;         // Количество параметров
  param_type_t param_types[8];    // Типы параметров
} ms_schema_entry_t;
```

#### Привязка поля к команде
```c
typedef struct {
  uint16_t ha;            // Какая команда
  uint8_t   index;    // Индекс параметра
  void*     value;        // Указатель на переменную
} ms_bind_entry_t;
```

### Основные функции

#### Инициализация
```c
void Init_Module_Service(const char* group_name, const ms_schema_entry_t* schema);
```
- `group_name` — имя группы в NVS (обычно "MS")
- `schema` — **единая глобальная схема** для всех модулей

#### Регистрация виртуального модуля
```c
void Module_Register(const char* CatDevID, const char* bind_key, 
                     void* inst_data, size_t inst_size,
                     const ms_bind_entry_t* bindings);
```
- `CatDevID` — ID по каталогу ("00.00.000-00")
- `bind_key` — уникальный ключ модуля ("roll", "pitch")
- `inst_data` — указатель на структуру с данными модуля
- `bindings` — массив привязок команд к полям (терминированный NULL)

#### Работа с реальными модулями
```c
bool Module_Reassign(uint8_t bus_id, const char* new_bind_key);
```
- Перепривязывает реальный модуль к другому виртуальному
- Сохраняет изменения в NVS

```c
void* Module_FindInstance(const char* bind_key);
```
- Возвращает указатель на данные виртуального модуля

#### Протокол (CBOR)
```c
size_t Module_BuildPacket(const protocol_command_t* cmds, size_t cmd_count,
                            uint8_t* buffer, size_t buffer_size);
```
- Собирает CBOR-пакет для отправки команд
- Формат: `{ bus_id: [ha_code, param1, param2, ...], ... }`

### Пример использования

```c
/* Единая схема для всех модулей */
static const ms_schema_entry_t PROTOCOL_SCHEMA[] = {
    {.CatDevID = "00.00.000-00", 
     .HA.raw = MAKE_HA(H_GET, A_EMPTY), 
     .param_cnt = 0},
    {.CatDevID = "00.00.000-00", 
     .HA.raw = MAKE_HA(H_SET, A_EMPTY), 
     .param_cnt = 2, 
     .param_types = {PT_U8, PT_I32}},
    {.CatDevID = "00.00.000-00", 
     .HA.raw = MAKE_HA(H_SET, A_EMPTY), 
     .param_cnt = 3, 
     .param_types = {PT_F, PT_F, PT_F}},
    {0}
};

/* Данные мотора */
static motion_data_t motor_roll = {
    .mode = 1,
    .position = 75,
    .pid = {1.0f, 0.1f, 0.05f}
};

/* Привязки команд */
static const ms_bind_entry_t BINDINGS_ROLL[] = {
    {{.raw = MAKE_HA(H_GET, A_EMPTY)}, 0, &motor_roll.mode},
    {{.raw = MAKE_HA(H_SET, A_EMPTY)}, 1, &motor_roll.position},
    {{.raw = MAKE_HA(H_SET, A_EMPTY)}, 0, &motor_roll.pid[0]},
    {{.raw = MAKE_HA(H_SET, A_EMPTY)}, 1, &motor_roll.pid[1]},
    {{.raw = MAKE_HA(H_SET, A_EMPTY)}, 2, &motor_roll.pid[2]},
    {{.raw = 0}, 0, NULL}  // терминатор
};

void app_main(void) {
    /* Инициализация с единой схемой */
    Init_Module_Service("MS", PROTOCOL_SCHEMA);
    
    /* Регистрация модулей (все используют общую схему) */
    Module_Register("00.00.000-00", "roll", &motor_roll, 
                    sizeof(motor_roll), BINDINGS_ROLL);
    Module_Register("00.00.000-00", "pitch", &motor_pitch, 
                    sizeof(motor_pitch), BINDINGS_PITCH);
    
    /* Поиск данных модуля */
    motion_data_t* motor = Module_FindInstance("roll");
    
    /* Отправка команды на реальный модуль */
    protocol_command_t cmd = {
        .mod_bus_id = 0x12,  // ID мотора на шине
        .HA.raw = MAKE_HA(H_SET, A_EMPTY),
        .params = &motor_roll,
        .param_cnt = 2
    };
    
    uint8_t buffer[256];
    size_t len = Module_BuildPacket(&cmd, 1, buffer, sizeof(buffer));
    // Отправить buffer через CAN/UART...
}

/* Перепривязка модуля */
Module_Reassign(0x12, "yaw");  // Мотор с bus_id 12 теперь будет "yaw"
```

### JSON конфигурация

Компонент предоставляет JSON со списком всех зарегистрированных модулей:

```json
{
  "ModBindKey-S": ["roll", "pitch", "yaw"]
}
```

### Зависимости

- `common.h` — для `mod_list_t` и общих функций
- `config_service.h` — для работы с NVS
- `cbor_mini.h` — для кодирования/декодирования CBOR
- `json_mini.h` — для JSON конфигурации
- `system_console.h` — для логирования

### Примечания

1. **Единая схема** — все модули используют одну глобальную схему, что упрощает поддержку
2. **Привязка по строке** — `ModBindKey` связывает реальный и виртуальный модули
3. **CatDevID передается отдельно** — определяется при регистрации модуля
4. **Терминаторы** — массивы `bindings` и `schema` должны заканчиваться элементом с `ha.raw = 0`
5. **Синхронизация** — при каждом вызове `Module_BuildPacket` выполняется `sync_real_modules()`