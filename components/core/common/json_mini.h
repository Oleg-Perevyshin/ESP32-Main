/* components/utilities/json_mini/json_mini.h */
#pragma once
#include <stdbool.h>
#include <stddef.h>


/* Типы JSON */
#define JSON_Invalid                      (0)
#define JSON_False                        (1 << 0)
#define JSON_True                         (1 << 1)
#define JSON_NULL                         (1 << 2)
#define JSON_Number                       (1 << 3)
#define JSON_String                       (1 << 4)
#define JSON_Array                        (1 << 5)
#define JSON_Object                       (1 << 6)
#define JSON_Raw                          (1 << 7)

/* Макрос для итерации по массиву или объекту */
#define JSON_ArrayForEach(element, array) for(element = (array != NULL) ? (array)->child : NULL; element != NULL; element = element->next)

/* JSON структура */
typedef struct JSON {
  struct JSON* next;      /* Указатель на следующий элемент в списке (для массивов/объектов) */
  struct JSON* prev;      /* Указатель на предыдущий элемент в списке */
  struct JSON* child;     /* Указатель на первый дочерний элемент (для массивов и объектов) */
  int          type;      /* Тип элемента: JSON_Number, JSON_String, и т.д. */
  char*        key_name;  /* Имя ключа (для элементов объекта) */
  char*        value_str; /* Значение для JSON_String и JSON_Raw */
  double       value_num; /* Для чисел с плавающей точкой */
} JSON;

/* Типы для проверки */
typedef enum {
  JSON_CHECK_INVALID = 0,
  JSON_CHECK_BOOL    = 1,
  JSON_CHECK_NULL    = 2,
  JSON_CHECK_NUMBER  = 3,
  JSON_CHECK_STRING  = 4,
  JSON_CHECK_ARRAY   = 5,
  JSON_CHECK_OBJECT  = 6,
  JSON_CHECK_RAW     = 7
} JSON_check_type;

/* ********************************************************** */
/* Парсинг JSON строки */
JSON* JSON_Parse(const char* value);

/* Вывод JSON в виде строки */
char* JSON_Print(const JSON* item);

/* ********************************************************** */
/* Удаление сущности JSON и всех подсущности */
void JSON_Delete(JSON* item);

/* ********************************************************** */
/* Получить размер массива */
int JSON_GetArraySize(const JSON* array);

/* Получить элемент массива */
JSON* JSON_GetArrayItem(const JSON* array, int index);

/* Прлучить элемент объекта по ключу */
JSON* JSON_GetObjectItem(const JSON* const object, const char* const string);

/* Проверить типа элемента */
bool JSON_IsType(const JSON* const item, JSON_check_type check);

/* ********************************************************** */
/* Создать элемент JSON соответствующего типа */
JSON* JSON_CreateNull(void);
JSON* JSON_CreateBool(bool boolean);
JSON* JSON_CreateNumber(double num);
JSON* JSON_CreateString(const char* string);
JSON* JSON_CreateRaw(const char* raw);
JSON* JSON_CreateArray(void);
JSON* JSON_CreateObject(void);

/* ********************************************************** */
/* Добавить элемент в объект (возвращает добавленный элемент или NULL) */
JSON* JSON_AddNullToObject(JSON* const object, const char* const name);
JSON* JSON_AddBoolToObject(JSON* const object, const char* const name, const bool boolean);
JSON* JSON_AddNumberToObject(JSON* const object, const char* const name, const double number);
JSON* JSON_AddStringToObject(JSON* const object, const char* const name, const char* const string);
JSON* JSON_AddRawToObject(JSON* const object, const char* const name, const char* const raw);
JSON* JSON_AddObjectToObject(JSON* const object, const char* const name);
JSON* JSON_AddArrayToObject(JSON* const object, const char* const name);

/* Добавить элемент в массив */
bool JSON_AddItemToArray(JSON* array, JSON* item);

/* Добавить элемент в объект (использует указатель на исходную строку без копирования или создает копию строки ключа) */
bool JSON_AddItemToObject(JSON* object, const char* string, JSON* item);

/* ********************************************************** */
/* Создать копию JSON структуры */
JSON* JSON_Duplicate(const JSON* item);

/* ********************************************************** */
/* Сортировка содержимого JSON */
void JSON_SortObject(JSON* const object);



/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
/* Генерация тестового JSON объекта */
JSON* test_gen_json(void);

// JSON* root = test_gen_json();
// if(!root) return;
// size_t   cbor_len;
// uint8_t* cbor_data = test_json2cbor(root, &cbor_len);
// if(!cbor_data) {
//   if(root) JSON_Delete(root);
//   vTaskDelete(NULL);
//   return;
// }
// test_cbor2json(cbor_data, cbor_len);
// if(cbor_data) free(cbor_data);
// if(root) JSON_Delete(root);