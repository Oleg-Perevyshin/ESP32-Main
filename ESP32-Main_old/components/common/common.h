// components/common/common.h

#pragma once

#include <cJSON.h>
#include <esp_err.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../main/main.h"
#include "dictionary.h"

/* ********************************************************** */
/* Определяем перечисление для типов данных */
typedef enum { TYPE_STRING, TYPE_NUMBER } DataType;
/* Структура для хранения информации об опции */
typedef struct {
  const char* name;      /* Имя опции */
  DataType    type;      /* Тип данных */
  const char* str_value; /* Для строковых значений */
  int         int_value; /* Для целочисленных значений */
  const char* class;     /* Класс для стилизации Tailwind */
} Option;
/* Прототип функции для добавления массива опций в родительский объект */
cJSON* add_options_to_module_config(cJSON* parent, const char* key, Option options[], size_t count);

/* ********************************************************** */
/* Функции парсеров */
void ParserGET(const char* module_sn, uint8_t source_request, const char* argument, const char* value);
void ParserSET(const char* module_sn, uint8_t source_request, const char* argument, const char* value);
void ParserOK(const char* module_sn, uint8_t source_request, const char* argument, const char* value);
void ParserER(const char* module_sn, uint8_t source_request, const char* argument, const char* value);

/* ********************************************************** */
/* Функция для выполнения действий при фатальной ошибке */
void fatal_error(const char* argument, const char* value);

/* ********************************************************** */
/* Функция для полной перезагрузки модуля WiFi */
void restart(void);

/* ********************************************************** */
/* Вывод объекта с ключом ModuleConfig и объектом настроек модуля в качестве значения */
cJSON* print_basic_config(void);

/* ********************************************************** */
/* Вывод объекта с ключом APList и массивом объектов найденных точек доступа в качестве значения */
char* print_ap_list(void);

/* ********************************************************** */
/* Функция для расчета контрольной суммы CRC-8/MAXIM-DOW */
uint8_t get_crc_8(const uint8_t* data, size_t length, bool is_utf8);

/* ********************************************************** */
/* Генерация ID модуля исходя из серийного номера (если получится 0xFF, то функция подменит значение на 0xFE) */
uint8_t get_module_id(const char* data, size_t len_data);

/* ********************************************************** */
/* Функция для расчета контрольной суммы CRC-32/ISO-HDLC */
uint32_t get_crc_32(const char* filename);

/* ********************************************************** */
/* Генерация серийного номера устройства (пример FFFF-0000C43300004B0C0000DADC|F8) */
void get_serial_number(char* serial_number, size_t size, char* dev_id);

/* ********************************************************** */
/* Генерация имени устройства (пример FFFF-C4334B0CDADC) */
void get_device_name(char* device_name, size_t size);

/* ********************************************************** */
/* Генерация случайного числа в дианазоне */
int random_range(int min, int max);

/* ********************************************************** */
/* Проверка серийного номера */
bool validate_DevSN(const char* device_serial_number);

/* ********************************************************** */
/* Функция отправки пакета Status на сервер для обновления переменных */
void WEBSOCKET_PRINT(uint8_t module_id, uint8_t interface, const char* header, const char* argument, const char* title, const char* message, cJSON* payload);

/* ********************************************************** */
/* Формируем массив данных для графиков (онлайн) */
char* create_array_data(const char* devSN, const char* arrayKey, const char* names[], const int values[]);

/* ********************************************************** */
/* Формируем данные как ключ - значение для ProgressBar и подобных (онлайн) */
cJSON* create_key_number_data(const char* devSN, const char* key, const int value);

/* ********************************************************** */
/* Фспомогательная функция вывода данных в HEX формате */
void hexdump(const char* argument, const uint8_t* data, uint32_t length);

/* Фспомогательная функция вывода данных в BIN формате */
void bindump(const char* argument, const uint32_t* data, size_t length);

/* ********************************************************** */
/* Получение кода по заголовку и аргументу */
uint16_t get_code_by_string(const char* str, const dictionary_mapping_t* map, size_t map_size);

/* Получение заголовка и аргумента по коду */
const char* get_string_by_code(uint16_t code, const dictionary_mapping_t* map, size_t map_size);

/**
 * @brief   Функция для обработки зашифрованного пакета
 *
 * @param   cJSON *root: указатель на зашифрованный JSON
 * @param   cJSON **decodedJson: указатель на выделенную память для разобранного JSON
 *
 */
esp_err_t decrypt_data(char* json_string, size_t data_length, cJSON** decodedJson);

/* ********************************************************** */
/* Функция для отправки ответа на указанный интерфейс */
void print_to_source(uint8_t module_id, output_interface_t source_request, const char* header, const char* argument, const char* value_as_object, ...);

/* Обновление/добавление найденного модуля в глобальный массив модулей */
void add_module_to_list(uint8_t port, uint8_t id, const char* sn, const char* name, uint32_t fw);

/* Удаление модуля из глобального массива по серийному номеру или ID */
void remove_module_from_list(const char* sn, uint8_t id);

/* Возвращаем список модулей на указанному порту */
cJSON* get_module_list_with_port(module_port_t port, bool with_root);

/* Получение ModuleID по серийному номеру */
uint8_t get_module_id_by_sn(const char* sn);

/* Получение серийный номер по ModuleID */
const char* get_module_sn_by_id(uint8_t id);

/* Инициализация API менеджера */
void Init_API_Manager(uint8_t priority, size_t task_size);

/* Кодирование данных в base64 */
size_t encode_base64(char** base64_data_ptr, const char* raw_data);

/* Декодирование строки base64 */
size_t decode_base64(char* base64_value, unsigned char* decoded_data);

bool encode_file_to_base64_chunked(const char* input_path, const char* output_path);
bool decode_base64_file_chunked(const char* input_path, const char* output_path);

void Update_ModuleList(void);
