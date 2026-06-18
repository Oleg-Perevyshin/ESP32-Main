# Config Service

Сервис для конфигураций с хранением данных в NVS и JSON API.

## Особенности

- **Полевое хранение** — каждый параметр сохраняется отдельным ключом в NVS (не бинарный блоб)
- **Группы конфигурации** — несколько независимых групп (Config, PM3100, ...) с собственными структурами
- **Автоматический сброс** — при отсутствии ключей в NVS (обновление прошивки) автоматически сбрасывается к значениям по умолчанию
- **JSON API** — обновление конфигурации через JSON с форматом `"Group.key": value`
- **Колбэки** — on_load, on_save, on_missing для реакции на события
- **Проверка изменений** — запись в NVS только при реальном изменении значения

## Быстрый старт

### 1. Определение структуры конфигурации

```c
typedef struct {
  uint32_t RunCnt;
  char     DevName[32];
  uint8_t  DebColor[3];
  ...
} main_cfg_t;

extern main_cfg_t basic_config;
```

### 2. Определение записей NVS

```c
static const nvs_entry_t basic_entries[] = {
  {"RunCnt", &basic_config.RunCnt, NVS_TYPE_U32, sizeof(basic_config.RunCnt), true, NULL},
  {"DevName", &basic_config.DevName, NVS_TYPE_STR, sizeof(basic_config.DevName), true, NULL},
  {"DebColor", (uint8_t*) &mcfg.DebColor, NVS_TYPE_BLOB, sizeof(mcfg.DebColor), false, NULL},
  {NULL, NULL, 0, 0, NULL},
};
```

### 3. Колбэки (опционально)

```c
static void BasicConfig_OnLoad(void) {
  SC_LOG_I("BasicConfig", "Loaded: RunCnt=%u", basic_config.RunCnt);
}

static void BasicConfig_OnSave(void) {
  SC_LOG_I("BasicConfig", "Saving...");
}

static void BasicConfig_OnMissing(void) {
  SC_LOG_W("BasicConfig", "Missing keys, resetting to defaults...");
  basic_config.RunCnt = 0;
  strcpy(basic_config.DevName, "ESP32");
  basic_config.DevID = 0;
}
```

### 4. Регистрация группы

```c
static const nvs_group_t basic_group = {
  .name = "CFG",
  .section_config = basic_entries,
  .on_load = BasicConfig_OnLoad,
  .on_save = BasicConfig_OnSave,
  .on_missing = BasicConfig_OnMissing,
};

Config_Group_Registrar(&basic_group);
```

### 5. Использование

```c
// Инициализация сервиса
Init_Config_Service();

// Регистрация групп
Config_Group_Registrar(&basic_group);
Config_Group_Registrar(&test_group);

// Загрузка конфигурации из NVS
Config_Load_NVS("CFG");
Config_Load_NVS("Test");

// Прямой доступ к структуре
basic_config.RunCnt = 10;
Config_Save_NVS("CFG");

// Обновление через JSON
JSON* request = JSON_Parse("{\"CFG.RunCnt\": 20}");
JSON* changes = JSON_CreateObject();
Config_Set(request, changes, true);  // save=true, записать в NVS
// changes = {"CFG.RunCnt": 20}
JSON_Delete(request);
JSON_Delete(changes);
```

## API

| Функция | Описание |
|---------|----------|
| `Init_Config_Service()` | Инициализация NVS partitions |
| `Config_Group_Registrar(group)` | Регистрация группы конфигурации |
| `Config_Load_NVS(group_name)` | Загрузка из NVS, авто-сброс при отсутствии ключей |
| `Config_Save_NVS(group_name)` | Сохранение в NVS (только изменённые ключи) |
| `Config_Set(root, changes, true)` | Обновление из JSON с возвратом изменений |

## Поддерживаемые типы

| NVS тип | C тип | Описание |
|---------|-------|----------|
| `NVS_TYPE_U8` | `uint8_t` | 8-бит без знака |
| `NVS_TYPE_I8` | `int8_t` | 8-бит со знаком |
| `NVS_TYPE_U16` | `uint16_t` | 16-бит без знака |
| `NVS_TYPE_I16` | `int16_t` | 16-бит со знаком |
| `NVS_TYPE_U32` | `uint32_t` | 32-бит без знака |
| `NVS_TYPE_I32` | `int32_t` | 32-бит со знаком |
| `NVS_TYPE_STR` | `char[]` | Строка (массив char) |
| `NVS_TYPE_BLOB` | `uint8_t[]` | Бинарные данные |

## Формат JSON

```json
{
  "CFG.RunCnt": 10,
  "CFG.DevName": "MyDevice",
  "Test.u8": 255
}
```

Ключ формата `Group.key` — имя группы и параметра через точку.

## Обработка отсутствующих ключей

При обновлении прошивки (изменение структуры):

1. `Config_Load_NVS()` проверяет наличие всех ключей в NVS
2. Если ключ не найден → `has_missing = true`
3. Стирается весь partition "config"
4. Вызывается `on_missing()` колбэк
5. Структура инициализируется значениями по умолчанию
6. Записывается в NVS через `Config_Save_NVS()`

## Структура проекта

```
components/config_service/
├── config_service.h  # Заголовочный файл
├── config_service.c  # Реализация
└── README.md         # Документация
```

## Пример использования в приложении

```c
void app_main(void) {
  // Инициализация
  Init_Config_Service();
  Register_Basic_Config();
  Register_Test_Config();

  // Загрузка (авто-сброс при необходимости)
  Config_Load_NVS("CFG");
  Config_Load_NVS("Test");

  // Основной цикл
  while(1) {
    // Обработка команд...
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
```
