# JSON Mini

## Общее описание

JSON Mini — это легковесный парсер и генератор JSON, разработанный специально для встраиваемых систем с ограниченными ресурсами. Компонент предоставляет минимальный, но достаточный набор функций для работы с JSON-данными.

## Особенности

- ✅ **Компактный** — малый размер кода и потребление памяти
- ✅ **Полный цикл** — парсинг, создание, модификация, сериализация
- ✅ **Без зависимостей** — не требует сторонних библиотек
- ✅ **Потокобезопасный** — не использует глобальное состояние
- ✅ **Поддержка Unicode** — корректная работа с UTF-8 и escape-последовательностями
- ✅ **Валидация** — проверка целостности при парсинге
- ✅ **Защита от переполнения** — ограничение глубины вложенности (16 уровней)
- ✅ **Сортировка** — автоматическая сортировка ключей объектов

## Типы данных JSON

```c
#define JSON_Invalid    (0)
#define JSON_False      (1 << 0)
#define JSON_True       (1 << 1)
#define JSON_NULL       (1 << 2)
#define JSON_Number     (1 << 3)
#define JSON_String     (1 << 4)
#define JSON_Array      (1 << 5)
#define JSON_Object     (1 << 6)
#define JSON_Raw        (1 << 7)
```

## Структура JSON

```c
typedef struct JSON {
    struct JSON* next;      // Следующий элемент в списке
    struct JSON* prev;      // Предыдущий элемент в списке
    struct JSON* child;     // Первый дочерний элемент (для массивов/объектов)
    int          type;      // Тип элемента (JSON_Number, JSON_String, ...)
    char*        key_name;  // Имя ключа (для объектов)
    char*        value_str; // Строковое значение
    double       value_num; // Числовое значение
} JSON;
```

## Основные функции

### Парсинг и сериализация

```c
// Парсинг JSON-строки
JSON* JSON_Parse(const char* value);

// Сериализация JSON в строку
char* JSON_Print(const JSON* item);
```

**Пример:**
```c
const char* json_str = "{\"name\":\"test\",\"value\":42}";
JSON* root = JSON_Parse(json_str);
if(root) {
    char* output = JSON_Print(root);
    printf("%s\n", output);  // {"name":"test","value":42}
    free(output);
    JSON_Delete(root);
}
```

### Управление памятью

```c
// Удаление JSON-структуры (рекурсивно)
void JSON_Delete(JSON* item);
```

### Навигация по структуре

```c
// Получить размер массива
int JSON_GetArraySize(const JSON* array);

// Получить элемент массива по индексу
JSON* JSON_GetArrayItem(const JSON* array, int index);

// Получить элемент объекта по ключу
JSON* JSON_GetObjectItem(const JSON* object, const char* string);

// Проверить тип элемента
bool JSON_IsType(const JSON* item, JSON_check_type check);
```

**Пример навигации:**
```c
JSON* root = JSON_Parse("{\"users\":[{\"name\":\"Alice\"},{\"name\":\"Bob\"}]}");
JSON* users = JSON_GetObjectItem(root, "users");
if(users && JSON_IsType(users, JSON_CHECK_ARRAY)) {
    int count = JSON_GetArraySize(users);
    for(int i = 0; i < count; i++) {
        JSON* user = JSON_GetArrayItem(users, i);
        JSON* name = JSON_GetObjectItem(user, "name");
        if(name && JSON_IsType(name, JSON_CHECK_STRING)) {
            printf("User %d: %s\n", i, name->value_str);
        }
    }
}
JSON_Delete(root);
```

### Создание JSON-структур

```c
// Создание элементов
JSON* JSON_CreateNull(void);
JSON* JSON_CreateBool(bool boolean);
JSON* JSON_CreateNumber(double num);
JSON* JSON_CreateString(const char* string);
JSON* JSON_CreateRaw(const char* raw);
JSON* JSON_CreateArray(void);
JSON* JSON_CreateObject(void);

// Добавление в объект
JSON* JSON_AddNullToObject(JSON* object, const char* name);
JSON* JSON_AddBoolToObject(JSON* object, const char* name, bool boolean);
JSON* JSON_AddNumberToObject(JSON* object, const char* name, double number);
JSON* JSON_AddStringToObject(JSON* object, const char* name, const char* string);
JSON* JSON_AddRawToObject(JSON* object, const char* name, const char* raw);
JSON* JSON_AddObjectToObject(JSON* object, const char* name);
JSON* JSON_AddArrayToObject(JSON* object, const char* name);

// Добавление в массив
bool JSON_AddItemToArray(JSON* array, JSON* item);

// Добавление в объект (низкоуровневое)
bool JSON_AddItemToObject(JSON* object, const char* string, JSON* item);
```

**Пример создания:**
```c
JSON* root = JSON_CreateObject();
JSON_AddStringToObject(root, "name", "test");
JSON_AddNumberToObject(root, "value", 42);

JSON* arr = JSON_AddArrayToObject(root, "items");
JSON_AddItemToArray(arr, JSON_CreateString("first"));
JSON_AddItemToArray(arr, JSON_CreateString("second"));

char* json_str = JSON_Print(root);
// {"name":"test","value":42,"items":["first","second"]}
free(json_str);
JSON_Delete(root);
```

### Вспомогательные функции

```c
// Создание копии JSON-структуры
JSON* JSON_Duplicate(const JSON* item);

// Сортировка ключей объекта (алфавитный порядок)
void JSON_SortObject(JSON* object);
```

**Пример сортировки:**
```c
JSON* root = JSON_Parse("{\"z\":1,\"a\":2,\"m\":3}");
JSON_SortObject(root);
char* sorted = JSON_Print(root);
// {"a":2,"m":3,"z":1}
free(sorted);
JSON_Delete(root);
```

## Макросы для итерации

```c
#define JSON_ArrayForEach(element, array) \
    for(element = (array)->child; element != NULL; element = element->next)
```

**Пример итерации:**
```c
JSON* root = JSON_Parse("{\"a\":1,\"b\":2,\"c\":3}");
JSON* item;
JSON_ArrayForEach(item, root) {
    printf("Key: %s, Value: %f\n", item->key_name, item->value_num);
}
JSON_Delete(root);
```

## Константы и ограничения

| Константа | Значение | Описание |
|-----------|----------|----------|
| `JSON_NESTING_LIMIT` | 16 | Максимальная глубина вложенности |
| `JSON_CIRCULAR_LIMIT` | 100 | Лимит для обнаружения циклических ссылок |
| `JSON_MAX_BUFFER_SIZE` | 8192 | Максимальный размер JSON-буфера |
| `MAX_SAFE_INTEGER` | 2^53-1 | Максимальное целое число без потери точности |
| `MIN_SAFE_INTEGER` | -2^53 | Минимальное целое число без потери точности |

## Типы для проверки

```c
typedef enum {
    JSON_CHECK_INVALID = 0,
    JSON_CHECK_BOOL,     // JSON_True или JSON_False
    JSON_CHECK_NULL,     // JSON_NULL
    JSON_CHECK_NUMBER,   // JSON_Number
    JSON_CHECK_STRING,   // JSON_String
    JSON_CHECK_ARRAY,    // JSON_Array
    JSON_CHECK_OBJECT,   // JSON_Object
    JSON_CHECK_RAW       // JSON_Raw
} JSON_check_type;
```

## Примеры использования

### Простой парсинг и модификация
```c
// Парсим JSON
JSON* root = JSON_Parse("{\"count\":5,\"active\":true}");

// Читаем значения
JSON* count = JSON_GetObjectItem(root, "count");
if(count && JSON_IsType(count, JSON_CHECK_NUMBER)) {
    int val = (int)count->value_num;
    printf("Count: %d\n", val);
}

// Модифицируем
JSON_Delete(JSON_GetObjectItem(root, "active"));  // удаляем поле
JSON_AddStringToObject(root, "status", "ok");      // добавляем новое

// Сериализуем
char* updated = JSON_Print(root);
printf("%s\n", updated);  // {"count":5,"status":"ok"}

// Очищаем
free(updated);
JSON_Delete(root);
```

### Создание сложной структуры
```c
JSON* create_config(void) {
    JSON* root = JSON_CreateObject();
    
    // Простые поля
    JSON_AddStringToObject(root, "device", "sensor");
    JSON_AddNumberToObject(root, "version", 1.0);
    
    // Массив значений
    JSON* readings = JSON_AddArrayToObject(root, "readings");
    JSON_AddItemToArray(readings, JSON_CreateNumber(23.5));
    JSON_AddItemToArray(readings, JSON_CreateNumber(24.1));
    JSON_AddItemToArray(readings, JSON_CreateNumber(22.8));
    
    // Вложенный объект
    JSON* params = JSON_AddObjectToObject(root, "params");
    JSON_AddNumberToObject(params, "threshold", 30.0);
    JSON_AddBoolToObject(params, "alarm", false);
    
    return root;
}

// Использование
JSON* config = create_config();
char* json = JSON_Print(config);
// {"device":"sensor","version":1,"readings":[23.5,24.1,22.8],"params":{"threshold":30,"alarm":false}}
free(json);
JSON_Delete(config);
```

### Обработка массивов
```c
const char* data = "[10,20,30,40,50]";
JSON* arr = JSON_Parse(data);

if(arr && JSON_IsType(arr, JSON_CHECK_ARRAY)) {
    int sum = 0;
    int size = JSON_GetArraySize(arr);
    
    for(int i = 0; i < size; i++) {
        JSON* item = JSON_GetArrayItem(arr, i);
        if(item && JSON_IsType(item, JSON_CHECK_NUMBER)) {
            sum += (int)item->value_num;
        }
    }
    
    printf("Sum: %d, Average: %.2f\n", sum, (float)sum/size);
}

JSON_Delete(arr);
```

## Особенности реализации

1. **Потокобезопасность**: все функции работают с переданными указателями, не используя глобальные переменные
2. **Unicode**: полная поддержка UTF-8 и escape-последовательностей (\uXXXX)
3. **Производительность**: оптимизирован для работы на ESP32 и подобных MCU
4. **Память**: все выделения производятся через malloc/free, легко заменить на свои аллокаторы
5. **Целочисленная точность**: предупреждает о потере точности при работе с большими числами

## Зависимости

- `system_console.h` — для логирования (можно отключить)
- Стандартная библиотека C (stdlib.h, string.h, math.h, ctype.h)

## Ограничения

- Максимальный размер JSON — 8KB (настраивается)
- Глубина вложенности — не более 16 уровней
- Числа с плавающей точкой хранятся как double