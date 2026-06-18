/* components/common/dictionary.h */
#pragma once
#include <stddef.h>
#include <stdint.h>


/* Автоматический расчет размера массива */
extern const size_t HEADER_MAP_SIZE;
extern const size_t ARGUMENT_MAP_SIZE;

/* Структура данных в словаре */
typedef struct {
  const char* arg_str; /* Строковое представление */
  uint16_t    code;    /* Соответствующий код (заголовок 0..3, аргумент 0..1023) */
} dictionary_mapping_t;

/* Словарь Заголовков (2 бита, 0..3) */
extern dictionary_mapping_t header_map[];

/* Словарь Аргументов (10 бит, 0..1023) */
extern dictionary_mapping_t argument_map[];
