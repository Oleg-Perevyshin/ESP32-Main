# CBOR Mini

## Общее описание

CBOR Mini — это легковесная реализация протокола **CBOR (RFC 8949)** для встраиваемых систем. Компонент предоставляет полный набор функций для кодирования и декодирования данных в формате CBOR, а также конвертации между JSON и CBOR.

CBOR (Concise Binary Object Representation) — это бинарный формат сериализации данных, который:
- **Компактнее JSON** — меньший размер сообщений
- **Быстрее парсится** — не требует текстового разбора
- **Поддерживает бинарные данные** — напрямую, без Base64
- **Совместим с JSON** — полная конвертация туда и обратно

## Особенности

- ✅ **Полная реализация RFC 8949** — все основные типы CBOR
- ✅ **Двусторонняя конвертация** — JSON ↔ CBOR
- ✅ **Компактный код** — оптимизирован для ESP32
- ✅ **Потокобезопасный** — не использует глобальное состояние
- ✅ **Поддержка Base64** — для бинарных данных в JSON
- ✅ **Глубокая вложенность** — до 32 уровней
- ✅ **Валидация** — проверка целостности при парсинге
- ✅ **Тестовые функции** — для отладки и проверки

## Типы CBOR

```c
typedef enum {
    /* Основные типы (major types) */
    CBOR_INT        = 0,   // беззнаковое целое
    CBOR_NEG        = 1,   // отрицательное целое
    CBOR_BYTE       = 2,   // байтовая строка
    CBOR_UTF8       = 3,   // текстовая строка UTF-8
    CBOR_ARRAY      = 4,   // массив
    CBOR_MAP        = 5,   // словарь (объект)
    CBOR_TAG        = 6,   // семантический тег
    CBOR_SIMPLE     = 7,   // простые значения и float

    /* Семантические теги */
    CBOR_DATETIME   = 8,   // дата/время RFC 3339
    CBOR_EPOCH      = 9,   // Unix-время
    CBOR_BIGNUM     = 10,  // большое положительное число
    CBOR_BIGNEG     = 11,  // большое отрицательное число
    CBOR_BASE64     = 15,  // ожидается Base64
    CBOR_HEX        = 16,  // ожидается HEX

    /* Простые значения */
    CBOR_FALSE      = 20,
    CBOR_TRUE       = 21,
    CBOR_NULL       = 22,
    CBOR_UNDEF      = 23,
    CBOR_FLOAT_HALF = 25,  // float16
    CBOR_FLOAT      = 26,  // float32
    CBOR_DOUBLE     = 27,  // float64
} CBOR_e;
```

## Структура парсера/энкодера

```c
typedef struct {
    uint8_t* data;      // буфер данных
    size_t   size;      // размер буфера
    size_t   pos;       // текущая позиция
    uint32_t depth;     // текущая глубина вложенности
} cbor_t;
```

## Кодирование (Encoder)

### Инициализация
```c
void cbor_encoder_init(cbor_t* enc, uint8_t* buffer, size_t size);
```

### Создание структур
```c
// Начало словаря (объекта)
bool cbor_encode_map_start(cbor_t* enc, size_t count);

// Начало массива
bool cbor_encode_array_start(cbor_t* enc, size_t count);

// Простые значения
bool cbor_encode_null(cbor_t* enc);
bool cbor_encode_bool(cbor_t* enc, bool value);

// Числа
bool cbor_encode_uint(cbor_t* enc, uint64_t value);
bool cbor_encode_int(cbor_t* enc, int64_t value);
bool cbor_encode_float(cbor_t* enc, float value);
bool cbor_encode_double(cbor_t* enc, double value);

// Строки и бинарные данные
bool cbor_encode_string(cbor_t* enc, const char* str);
bool cbor_encode_bytes(cbor_t* enc, const uint8_t* data, size_t len);

// Получение размера закодированных данных
size_t cbor_encoder_get_size(cbor_t* enc);
```

**Пример кодирования:**
```c
uint8_t buffer[256];
cbor_t enc;

cbor_encoder_init(&enc, buffer, sizeof(buffer));

// Создаем объект { "name": "test", "value": 42 }
cbor_encode_map_start(&enc, 2);
cbor_encode_string(&enc, "name");
cbor_encode_string(&enc, "test");
cbor_encode_string(&enc, "value");
cbor_encode_uint(&enc, 42);

size_t len = cbor_encoder_get_size(&enc);
// buffer теперь содержит CBOR-данные
```

## Декодирование (Decoder)

### Инициализация парсера
```c
void cbor_decoder_poe_init(cbor_t* parser, uint8_t* data, size_t size);
```

### Пропуск значений
```c
bool cbor_skip_value(cbor_t* parser);  // пропустить одно значение
```

### Чтение значений
```c
// Простые значения
bool cbor_decode_null(cbor_t* parser);
bool cbor_decode_bool(cbor_t* parser, bool* value);

// Числа
bool cbor_decode_uint(cbor_t* parser, uint32_t* out);
bool cbor_decode_int(cbor_t* parser, int32_t* out);
bool cbor_decode_float(cbor_t* parser, float* out);
bool cbor_decode_double(cbor_t* parser, double* out);

// Строки и бинарные данные
bool cbor_decode_string(cbor_t* parser, const char** out, size_t* len);
bool cbor_decode_bytes(cbor_t* parser, const uint8_t** out, size_t* len);

// Структуры
bool cbor_decode_array_start(cbor_t* parser, size_t* count);
bool cbor_decode_map_start(cbor_t* parser, size_t* count);
```

**Пример декодирования:**
```c
uint8_t data[] = { ... };  // CBOR-данные
cbor_t parser;
cbor_decoder_poe_init(&parser, data, sizeof(data));

size_t map_count;
if(cbor_decode_map_start(&parser, &map_count)) {
    for(size_t i = 0; i < map_count; i++) {
        const char* key;
        size_t key_len;
        
        if(cbor_decode_string(&parser, &key, &key_len)) {
            // читаем значение в зависимости от ключа
            if(strncmp(key, "value", key_len) == 0) {
                uint32_t val;
                if(cbor_decode_uint(&parser, &val)) {
                    printf("value = %u\n", val);
                }
            } else {
                cbor_skip_value(&parser);  // пропускаем неизвестное поле
            }
        }
    }
}
```

## Конвертация JSON ↔ CBOR

### JSON → CBOR
```c
uint8_t* JSON_to_CBOR(JSON* json, size_t* cbor_len);
```

Конвертирует JSON-объект в CBOR-формат:
- Числа → целые или float (с проверкой точности)
- Строки → UTF-8 строки
- Массивы/объекты → массивы/словари CBOR
- Бинарные данные (ключи с "BIN"/"bin") → байтовые строки

**Пример:**
```c
JSON* root = JSON_Parse("{\"value\":42,\"name\":\"test\"}");
size_t cbor_len;
uint8_t* cbor_data = JSON_to_CBOR(root, &cbor_len);
if(cbor_data) {
    // отправить cbor_data
    free(cbor_data);
}
JSON_Delete(root);
```

### CBOR → JSON
```c
JSON* CBOR_to_JSON(uint8_t* cbor_data, size_t len);
```

Конвертирует CBOR-данные обратно в JSON:
- Целые числа → JSON Number
- Байтовые строки → JSON String в Base64
- UTF-8 строки → JSON String
- Массивы/словари → JSON Array/Object

**Пример:**
```c
uint8_t cbor_data[] = { ... };
JSON* root = CBOR_to_JSON(cbor_data, sizeof(cbor_data));
if(root) {
    char* json_str = JSON_Print(root);
    printf("%s\n", json_str);
    free(json_str);
    JSON_Delete(root);
}
```

## Тестовые функции

```c
// Генерация тестового CBOR-пакета
size_t test_encode_poe_cbor(uint8_t* buffer, size_t buffer_size);

// JSON → CBOR (тестовая обертка)
uint8_t* test_json2cbor(JSON* root, size_t* cbor_len);

// CBOR → JSON (тестовая обертка)
void test_cbor2json(uint8_t* cbor_data, size_t cbor_len);
```

## Формат командного пакета

Для обмена командами между устройствами используется следующий формат:

```cbor
{
    <bus_id1>: [<ha_code>, <param1>, <param2>, ...],
    <bus_id2>: [<ha_code>, <param1>, ...],
    ...
}
```

Где:
- `bus_id` — ID модуля на шине (uint)
- `ha_code` — упакованные header+arg (uint)
- `params` — параметры команды (типы определяются схемой)

## Пример использования в протоколе

```c
// Отправка команды на мотор
protocol_command_t cmd = {
    .mod_bus_id = 0x12,
    .HA.raw = MAKE_HA(H_SET, A_EMPTY),
    .params = &motor_data,
    .param_cnt = 2
};

uint8_t buffer[256];
size_t len = Module_BuildPacket(&cmd, 1, buffer, sizeof(buffer));
// buffer готов к отправке

// Прием и разбор пакета
void on_data_received(uint8_t* data, size_t len) {
    cbor_t parser;
    cbor_decoder_poe_init(&parser, data, len);
    
    size_t map_count;
    if(cbor_decode_map_start(&parser, &map_count)) {
        for(size_t i = 0; i < map_count; i++) {
            uint32_t bus_id;
            if(cbor_decode_uint(&parser, &bus_id)) {
                size_t array_count;
                if(cbor_decode_array_start(&parser, &array_count)) {
                    uint32_t ha;
                    if(cbor_decode_uint(&parser, &ha)) {
                        // обработать команду
                        process_command(bus_id, ha, &parser);
                    }
                }
            }
        }
    }
}
```

## Константы и ограничения

| Константа | Значение | Описание |
|-----------|----------|----------|
| `CBOR_MAX_DEPTH` | 32 | Максимальная глубина вложенности |
| `MAX_SAFE_INTEGER` | 2^53-1 | Максимальное целое без потери точности |
| `CBOR_BREAK` | 0xFF | Маркер конца для неопределенной длины |

## Зависимости

- `json_mini.h` — для конвертации JSON ↔ CBOR
- `mbedtls/base64.h` — для кодирования/декодирования Base64
- `system_console.h` — для логирования
- Стандартная библиотека C (endian.h, math.h, string.h)

## Особенности реализации

1. **Оптимизация для ESP32** — минимальное использование памяти
2. **Поддержка больших чисел** — с проверкой на потерю точности
3. **Base64 для бинарных данных** — при конвертации в JSON
4. **Рекурсивный парсинг** — с защитой от переполнения стека
5. **Валидация на каждом шаге** — невозможность выхода за границы буфера

## Преимущества использования CBOR

| Характеристика | JSON | CBOR |
|----------------|------|------|
| Размер | Большой (текст) | Маленький (бинарный) |
| Скорость парсинга | Медленно | Быстро |
| Бинарные данные | Base64 (+33%) | Нативно |
| Потоковая обработка | Сложно | Легко (skip) |
| Схемы | Нет | Есть (теги) |