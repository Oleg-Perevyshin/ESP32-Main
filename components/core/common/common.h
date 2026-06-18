/* components/core/common/common.h */
#pragma once

#include <esp_err.h>
#include <stdbool.h>
#include <stdint.h>

#include "cbor_mini.h"
#include "dictionary.h"
#include "json_mini.h"


/* Структура модуля в списке */
#define MAX_EXT_DEVICES 64
typedef struct {
  char     ModSN[41];      /* Серийный номер */
  iface_t  ModIface;       /* Привязка модуля к порту */
  uint8_t  ModBusID;       /* ID модуля */
  char     ModIP[16];      /* IP адрес (если модуль сетевой) */
  char     ModName[16];    /* Имя устройства */
  uint32_t ModFW;          /* Версия прошивки */
  char     ModBindKey[15]; /* Ключ привязки */
} dev_list_t;

/* Структура модуля в списке */
#define MAX_EXT_MODULES 16
typedef struct {
  char     ModSN[41];      /* Серийный номер */
  iface_t  ModIface;       /* Привязка модуля к порту */
  uint8_t  ModBusID;       /* ID модуля */
  char     ModIP[16];      /* IP адрес (если модуль сетевой) */
  char     ModName[16];    /* Имя устройства */
  uint32_t ModFW;          /* Версия прошивки */
  char     ModBindKey[15]; /* Ключ привязки */
} mod_list_t;

/* Макросы работы с заголовком и аргументом */
#define MAKE_HA(header, arg) (((uint16_t) ((header) & 0x3) << 10) | ((arg) & 0x3FF))
#define GET_HEADER(code)     (((code) >> 10) & 0x3)
#define GET_ARG(code)        ((code) & 0x3FF)

/* Вычисление минимального значения */
#define MIN(a, b)            ((a) < (b) ? (a) : (b))
#define MAX(a, b)            ((a) > (b) ? (a) : (b))

/* Заголовки передатчика (такой вид для удобства восприятия в терминале) */
#define LOG_FATAL_ERROR      "❌"
#define LOG_ERROR            "🔴"
#define LOG_WARNING          "🟡"
#define LOG_INFO             "🟢"
#define LOG_DEBUG            "🔵"

/* ********************************************************** */
/* Варианты уровней логирования */
typedef enum {
  LOG_LEVEL_OFF     = 0, /* Логирование отключено */
  LOG_LEVEL_ERROR   = 1, /* Только ошибки */
  LOG_LEVEL_WARNING = 2, /* Ошибки + предупреждения */
  LOG_LEVEL_INFO    = 3, /* Ошибки + предупреждения + информационные */
  LOG_LEVEL_DEBUG   = 4, /* Все сообщения */
} log_level_t;

/* Структура универсального элемента массива и типы значений (используется в WebSocket) */
typedef enum { TYPE_STRING, TYPE_NUMBER, TYPE_BOOLEAN, TYPE_OBJECT } DataType;
typedef struct {
  const char* log_level;  /* Уровень логирования данных */
  const char* name;       /* Имя опции */
  const char* timestamp;  /* Метка времени */
  DataType    type;       /* Тип данных */
  const char* str_value;  /* Для строковых значений */
  float       int_value;  /* Для числовых значений */
  int         bool_value; /* Для булевых значений */
  JSON*       json_value; /* Для JSON */
  const char* info;       /* Подсказка */
} Option;

/* ********************************************************** */
/* Инициализация системного цикла событий */
void Init_DefaultEventLoop(void);

/* ********************************************************** */
void print_iface(iface_t source, meta_data_t* meta_data, JSON* value, const char* log_level, const char* title, const char* msg);

/* ********************************************************** */
/* Перезагрузка модуля WiFi */
void Restart_Device(void);

/* ********************************************************** */
/* Обработка фатальной ошибки с выводом сообщения и перезаргузкой через 5 минут */
void Fatal_Error(const char* arg, const char* val);

/* Вывод HEX дампа в системную коноль */
void Print_HEX(const char* arg, const uint8_t* data, size_t len);

/* ********************************************************** */
/* ********************************************************** */
/* Расчет CRC8/ESP-IDF с поддержкой UTF-8 кодовых точек */
uint8_t get_crc8_espidf(uint8_t crc, const uint8_t* buf, size_t len);

/* Расчет CRC16/ESP-IDF */
uint16_t get_crc16_espidf(uint16_t crc, const uint8_t* buf, size_t len);

/* Расчет CRC-32/ESP-IDF файла */
uint32_t get_crc32file_espidf(const char* file_path);

/* Получить размер файла */
uint32_t Get_File_Size(const char* path);

/* ********************************************************** */
/* ********************************************************** */
/* Генерация серийного номера устройства (00.00.000-00_0000AC670000B22B00007428:65) */
bool generate_serial_number(char* serial_number, size_t size, const char* dev_id);

/* Генерация адреса устройства на шине */
uint8_t generate_dev_bus_id(const char* serial_number);

/* Валидация серийного номера */
bool validate_serial_number(const char* serial_number);

/* Генерация имени устройства (пример C4334B...0CDADC) */
bool generate_device_name(char* device_name, size_t size);

/* Генерация имени хоста (C4334B0CDADC.local) */
bool generate_host_name(char* host_name, size_t size);

/* Генерация случайного числа в заданном дианазоне */
int generate_random_int(int min, int max);

/* Генерация случайного числа с плавающей точкой в заданном диапазоне */
float generate_random_float(float min, float max);

/* Генерация случайной последовательности байт в заданном дианазоне с флагом печатаемых символов */
uint8_t* generate_random_bytes(size_t length_min, size_t length_max, bool printable_only);
/* ********************************************************** */
/* ********************************************************** */
/* Обновление/добавление модуля в массив модулей */
void update_module_list(iface_t port, const char* ip, const char* sn, const char* name, uint32_t fw, const char* bind_key);

/* Удаление модуля из массива модулей по серийному номеру или ID */
void remove_module_from_list(const char* sn, uint8_t id);

/* Возвращаем список модулей на указанному порту */
JSON* GetModuleList(iface_t port, const char* key, uint8_t percent);

/* Распаковка CBOR массива в структуру mod_list_t */
bool UnpackCBORModInfo(cbor_t* data, size_t len, mod_list_t* mod);

/* ********************************************************** */
/* Получение ModuleID по серийному номеру */
uint8_t get_bus_id_by_sn(const char* sn);

/* Получение серийный номер по ModuleID */
const char* get_module_sn_by_bus_id(uint8_t id);

/* Получение DevID по каталогу из серийного номера */
bool get_cat_dev_id_by_sn(char* out_buf, size_t buf_size, const char* dev_sn);

/* ********************************************************** */
/* Поиск кода по строке заголовка или аргумента в словаря */
uint16_t dict_find_code(const char* str, const dictionary_mapping_t* map);

/* Поиск строки заголовка или аргумента по коду в словаря */
const char* dict_find_str(uint16_t code, const dictionary_mapping_t* map);

/* Определение назначения пакета */
bool is_packet_for_us(const char* module_sn);

/* ********************************************************** */
/* ********************************************************** */
/* Функция встраивания данных в родительский JSON объект */
JSON* create_json_data(JSON* parent, const char* key, Option options[], size_t count);

/* Функция для Base64 кодирования в JSON */
JSON* encode_to_base64_json(const uint8_t* data, size_t data_len);

/* Кодирование данных в строку Base64 */
char* encode_to_base64_string(const uint8_t* data, size_t data_len);

/* Получение JSON объекта из строки value для дальнейшей обработки */
JSON* GetRootData(const char* value);
