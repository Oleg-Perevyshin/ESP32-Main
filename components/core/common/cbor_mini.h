/* components/utilities/cbor_mini/cbor_decoder.h | RFC 8949 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "json_mini.h"


/* Максимальное целое число, которое можно точно представить в double (2^53) */
#define MAX_SAFE_INTEGER     ((1LL << 53) - 1) /* 9007199254740991 */
#define MIN_SAFE_INTEGER     (-(1LL << 53))    /* -9007199254740992 */

#define CBOR_MAX_DEPTH       32
#define CBOR_MAJOR_MASK      0xE0
#define CBOR_ADDITIONAL_MASK 0x1F
#define CBOR_BREAK           0xFF

/* ********************************************************** */
/* Типы результатов */
typedef enum {
  /* ===== ОСНОВНЫЕ ТИПЫ (Major Types) ===== */
  /* Определяют базовую структуру данных согласно RFC 8949, раздел 3 */
  CBOR_INT        = 0, /* Major type 0: беззнаковое целое число. Хранит значения от 0 до 2^64-1 */
  CBOR_NEG        = 1, /* Major type 1: отрицательное целое число. Хранит значения от -1 до -2^64. Реальное значение вычисляется как -1 - n */
  CBOR_BYTE       = 2, /* Major type 2: байтовая строка (byte string). Последовательность произвольных байт */
  CBOR_UTF8       = 3, /* Major type 3: текстовая строка (text string). Последовательность символов Unicode в кодировке UTF-8 */
  CBOR_ARRAY      = 4, /* Major type 4: массив. Упорядоченная последовательность элементов данных */
  CBOR_MAP        = 5, /* Major type 5: словарь (map). Неупорядоченная коллекция пар ключ-значение */
  CBOR_TAG        = 6, /* Major type 6: тег (tag). Задаёт семантику для следующего элемента данных (точка расширения) */
  CBOR_SIMPLE     = 7, /* Major type 7: простые значения и числа с плавающей точкой (floats) */

  /* ===== СЕМАНТИЧЕСКИЕ ТЕГИ (Major Type 6) ===== */
  /* Стандартные теги из RFC 8949, раздел 3.4. Значение константы = (номер_тега + 8) для удобства */
  CBOR_DATETIME   = 8,  /* ТЕГ 0: Дата и время в формате RFC 3339 (текстовая строка) */
  CBOR_EPOCH      = 9,  /* ТЕГ 1: Дата и время как количество секунд от эпохи Unix 1970-01-01 (целое или float) */
  CBOR_BIGNUM     = 10, /* ТЕГ 2: Большое положительное целое число (bignum). Содержимое - байтовая строка в big-endian */
  CBOR_BIGNEG     = 11, /* ТЕГ 3: Большое отрицательное целое число (bignum). Содержимое - байтовая строка в big-endian */
  CBOR_FRACTION   = 12, /* ТЕГ 4: Десятичная дробь. Содержимое - массив из двух целых: [числитель, знаменатель] */
  CBOR_BIGFLOAT   = 13, /* ТЕГ 5: Дробь с основанием 2. Содержимое - массив из двух целых: [экспонента, мантисса] */
  /* Теги 21-24 (ожидаемое преобразование в Base64/Base16 и встроенный CBOR) */
  CBOR_BASE64URL  = 14, /* ТЕГ 21: Ожидается, что данные (any) будут представлены в Base64URL */
  CBOR_BASE64     = 15, /* ТЕГ 22: Ожидается, что данные (any) будут представлены в стандартном Base64 */
  CBOR_HEX        = 16, /* ТЕГ 23: Ожидается, что данные (any) будут представлены в шестнадцатеричном виде (Base16) */
  CBOR_DATA       = 17, /* ТЕГ 24: Встроенный CBOR-элемент (encoded CBOR data item). Содержимое - байтовая строка */

  /* ===== ПРОСТЫЕ ЗНАЧЕНИЯ (Simple Values) ===== */
  /* Предопределённые значения из RFC 8949, раздел 3.3 */
  CBOR_FALSE      = 20, /* SIMPLE VALUE 20: Логическое значение "ложь" (false) */
  CBOR_TRUE       = 21, /* SIMPLE VALUE 21: Логическое значение "истина" (true) */
  CBOR_NULL       = 22, /* SIMPLE VALUE 22: Пустое значение (null) */
  CBOR_UNDEF      = 23, /* SIMPLE VALUE 23: Неопределённое значение (undefined) */
  CBOR_NUM_BYTE   = 24, /* SIMPLE VALUE 24..31: Зарезервированы. 24 используется как маркер для 1-байтового простого значения */
  /* Числа с плавающей точкой (major type 7, additional information) */
  CBOR_FLOAT_HALF = 25, /* Число половинной точности (binary16, 2 байта) */
  CBOR_FLOAT      = 26, /* Число одинарной точности (binary32, 4 байта) */
  CBOR_DOUBLE     = 27, /* Число двойной точности (binary64, 8 байт) */

  /* ===== КОДЫ ОШИБОК ===== */
  /* Специфичные для реализации ошибки парсинга */
  CBOR_ERR        = 224, /* Общая ошибка CBOR */
  CBOR_EPARSE,           /* Ошибка парсинга: некорректный заголовок или структура */
  CBOR_EBAD,             /* Некорректное значение: unexpected simple value, нарушение семантики */
  CBOR_EBIG,             /* Слишком большой размер: превышение лимитов обработчика */
  CBOR_EMAX              /* Превышена глубина вложенности или количество элементов */
} CBOR_e;

/* Интерфейс для сборки командных пакетов */
typedef struct {
  uint8_t* data;
  size_t   size;
  size_t   pos;
  uint32_t depth;
} cbor_t;

/* ********************************************************** */
/**
 * @brief Инициализация CBOR энкодера
 * @param enc Указатель на структуру энкодера
 * @param buffer Буфер для записи
 * @param size Размер буфера
 */
void cbor_encoder_init(cbor_t* enc, uint8_t* buffer, size_t size);

/* Создание сущностей CBOR */
bool cbor_encode_map_start(cbor_t* enc, size_t count);
bool cbor_encode_array_start(cbor_t* enc, size_t count);
bool cbor_encode_null(cbor_t* enc);
bool cbor_encode_bool(cbor_t* enc, bool value);
bool cbor_encode_uint(cbor_t* enc, uint64_t value);
bool cbor_encode_int(cbor_t* enc, int64_t value);
bool cbor_encode_float(cbor_t* enc, float value);
bool cbor_encode_double(cbor_t* enc, double value);
bool cbor_encode_string(cbor_t* enc, const char* str);
bool cbor_encode_bytes(cbor_t* enc, const uint8_t* data, size_t len);

/**
 * @brief Получить размер закодированных данных
 * @param enc Энкодер
 * @return Размер в байтах
 */
size_t cbor_encoder_get_size(cbor_t* enc);

/* ********************************************************** */
/* ********************************************************** */
/* Инициализация парсера */
void cbor_decoder_poe_init(cbor_t* parser, uint8_t* data, size_t size);


/* Пропуск одного значения (рекурсивно) */
bool cbor_skip_value(cbor_t* parser);

/* Получение текущей позиции в CBOR потоке */
uint8_t* cbor_get_current_position(cbor_t* parser);

/* Парсинг uint */
bool cbor_decode_null(cbor_t* parser);
bool cbor_decode_bool(cbor_t* parser, bool* value);
bool cbor_decode_uint(cbor_t* parser, uint32_t* out);
bool cbor_decode_int(cbor_t* parser, int32_t* out);
bool cbor_decode_float(cbor_t* parser, float* out);
bool cbor_decode_double(cbor_t* parser, double* out);
bool cbor_decode_string(cbor_t* parser, const char** out, size_t* len);
bool cbor_decode_bytes(cbor_t* parser, const uint8_t** out, size_t* len);

/* Парсинг начала массива */
bool cbor_decode_array_start(cbor_t* parser, size_t* count);

/* Парсинг начала map */
bool cbor_decode_map_start(cbor_t* parser, size_t* count);

/* ********************************************************** */
/* ********************************************************** */
/* Раздел работы с JSON */
/* Преобразование JSON в CBOR */
uint8_t* JSON_to_CBOR(JSON* json, size_t* len);

/* Преобразование CBOR в JSON */
JSON* CBOR_to_JSON(uint8_t* cbore_data, size_t len);


/* ********************************************************** */
/* ********************************************************** */
/* Тестовые функции */
size_t   test_encode_poe_cbor(uint8_t* buffer, size_t buffer_size);
uint8_t* test_json2cbor(JSON* root, size_t* cbor_len);
void     test_cbor2json(uint8_t* cbor_data, size_t cbor_len);

// JSON* root = test_gen_json();
// if(!root) return;
// size_t   cbor_len;
// uint8_t* cbor_data = test_json2cbor(root, &cbor_len);
// if(!cbor_data) {
//   if(root) JSON_Delete(root);
//   return;
// }
// test_cbor2json(cbor_data, cbor_len);
// if(cbor_data) free(cbor_data);
// if(root) JSON_Delete(root);