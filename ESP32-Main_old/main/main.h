/* main/main.h */
/* ********************************************************** */
#pragma once

#include <cJSON.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include <freertos/semphr.h>
#include <nvs_flash.h>
#include <stdbool.h>
#include <stdint.h>

#include "../applications/application.h"
#include "../components/modules/gnss.h"
#include "../components/modules/imu.h"
#include "../components/modules/magnetometer.h"

/* ********************************************************** */
/* Название раздела и путь монтирования, должно соответствовать названию в файле partition.csv */
#define BASE_PATH_FLASH         "/storage"
#define PARTITION_LABEL         "storage"
#define BASE_PATH_EXT_FLASH     "/nandflash"

/* Путь к файлу прошивки модуля */
#define BACKUP_CONFIG_PATH      "/storage/BackupConfig.json"
#define FIRMWARE_UPGRADE_PATH   "/storage/Firmware.bin"
// #define FIRMWARE_UPGRADE_TEMP_PATH   "/storage/Firmware.temp"
// #define FIRMWARE_UPGRADE_BASE64_PATH "/storage/Firmware.base64"
#define SERVER_CERTIFICATE_PATH "/storage/Certificate.pem"

#define STATUS_OK               ESP_OK
#define STATUS_ERR              ESP_FAIL

/* ********************************************************** */
/* Признак синхронизации времени */
extern bool time_synced;

/* Интерфейсы вывода данных */
typedef enum {
  DEBUG_PORT      = 1, /* Вывод пакета через отладочный UART порт */
  MAIN_PORT       = 2, /* Вывод пакета через основной UART порт */
  CAN_PORT        = 3, /* Вывод пакета через порт CAN */
  LORA_PORT       = 4, /* Вывод пакета через порт LoRa */
  WEBSOCKET_LOCAL = 5, /* Вывод пакета в WebSocket client (при подключении к устройству локально) */
  WEBSOCKET_CLOUD = 6, /* Вывод пакета в WebSocket server (при подключении к устройству через облако) */
  WEBSOCKET       = 7, /* Вывод пакета в оба WebSocket */
} output_interface_t;

/* ********************************************************** */
/* Режимы работы NVS */
typedef enum {
  NVS_IDLE_TASK         = 1, /* Пустой цикл */
  NVS_SAVE_CONFIG_TASK  = 2, /* Сохранение данных в NVS */
  NVS_READ_CONFIG_TASK  = 3, /* Чтение данных из NVS */
  NVS_RESET_CONFIG_TASK = 4, /* Установка настроек по умолчанию */
} nvs_task_t;
extern nvs_task_t flag_nvs_task;

/* ********************************************************** */
/* Режимы работы OTA (обновление прошивки) */
typedef enum {
  OTA_IDLE_TASK                          = 1, /* Пустой цикл */
  UPGRADE_YOURSELF_FROM_FILE_SYSTEM_TASK = 2, /* Обновление прошивки файлом из файловой системе */
  UPGRADE_MODULE_FROM_FILE_SYSTEM_TASK   = 3  /* Обновление прошивки по ID */
} ota_mode_task_t;
extern ota_mode_task_t flag_ota_task;

/* ********************************************************** */
/* Цель для обновления прошивки */
typedef enum { UPDATE_NOTHING = 0, UPDATE_MYSELF = 1, UPDATE_LORA = 2, UPDATE_CAN = 3, UPDATE_UART = 4 } interface_target_update_t;
extern interface_target_update_t target_upgrade_firmware;

/* ********************************************************** */
/* Режимы работы HTTP клиента */
typedef enum {
  HTTP_CLIENT_IDLE_TASK                 = 1,
  HTTP_CLIENT_CHECK_CONNECT_TASK        = 2,
  HTTP_CLIENT_GET_META_DATA_TASK        = 3,
  HTTP_CLIENT_GET_META_DATA_MODULE_TASK = 4,
  HTTP_CLIENT_GET_FW_BIN_TASK           = 5,
  HTTP_CLIENT_START_WEBSOCKET_TASK      = 6,
} http_client_mode_t;
extern http_client_mode_t flag_http_client_task;

/* ********************************************************** */
/* События для светодиода (определяет цвет) */
typedef enum {
  DEBUG_NONE = 1, /* Отладка полностью отключена */
  DEBUG_UART = 2, /* Вывод в стандартный порт UART */
  DEBUG_USB  = 3, /* Вывод в USB порт */
} debug_port_t;

/* Уровень логирования */
typedef enum {
  LEVEL_LOG_OFF     = 1, /* Вывод логов выключен */
  LEVEL_LOG_ERROR   = 2, /* Вывод только логов ошибки */
  LEVEL_LOG_WARNING = 3, /* Вывод логов ошибки и предупреждений */
  LEVEL_LOG_INFO    = 4, /* Вывод логов ошибки, предупреждений и инфо */
  LEVEL_LOG_DEBUG   = 5  /* Вывод всех логов (с отладкой) */
} debug_log_level_t;
/* Уровень логирования */
typedef enum {
  EVENT_LOG_OFF     = 1, /* Выключить индикацию */
  EVENT_LOG_ERROR   = 2, /* Задать цвета для события */
  EVENT_LOG_WARNING = 3, /* Задать цвета для события */
  EVENT_LOG_INFO    = 4, /* Задать цвета для события */
  EVENT_LOG_DEBUG   = 5  /* Задать цвета для события */
} event_debug_log_t;
#define SHORT       100
#define LONG        400

/* Символы логирования */
#define LOG_INFO    "🟢"
#define LOG_WARNING "🟡"
#define LOG_DEBUG   "🔵"
#define LOG_ERROR   "🔴"

/* ********************************************************** */
/* Режимы работы LoRa */
typedef enum {
  LORA_DISABLED_MODE_TASK = 1, /* Модуль выключен */
  LORA_NORMAL_MODE_TASK   = 2, /* Стандартный режим работы */
  LORA_SERVICE_MODE_TASK  = 3, /* Режим для настройки и сервиса */
  LORA_UPDATE_MODE_TASK   = 4, /* Режим обновления прошивки */
  LORA_CAPTURE_MODE_TASK  = 5, /* Режим захвата */
} lora_task_t;

/* ********************************************************** */
#define MAX_FILE_SIZE   4096
#define MAX_FILES       50
#define MAX_PATH_LENGTH 32
/* Информация о файлах в файловой системе */
typedef struct {
  char   path[MAX_PATH_LENGTH];
  size_t size;
} file_info_t;

/* ********************************************************** */
/* Список обнаруженных модулей (структура общая для CAN и LoRa) */
typedef enum {
  LOCAL_MODULE = 1,   /* Текущий молуль */
  LORA_MODULE  = 2,   /* Модуль в сети LoRa */
  CAN_MODULE   = 3,   /* Модуль на шине CAN */
  I2C_MODULE   = 4,   /* Модуль на шине I2C */
  SPI_MODULE   = 5,   /* Модуль на шине SPI */
  ALL_MODULES  = 255, /* Все модули на всех портах */
} module_port_t;
extern module_port_t module_port;

#define MAX_MODULES 15
typedef struct {
  uint8_t  ModulePort;     /* Привязка модуля к порту (CAN, LoRa...) */
  uint8_t  ModuleID;       /* ID модуля, как правило CRC8 от серийного номера */
  char     ModuleSN[41];   /* Серийный номер */
  char     ModuleName[26]; /* Имя устройства */
  uint32_t ModuleFW;       /* Версия прошивки */
} module_info_t;

/* ********************************************************** */
/* Структура для передачи данных по SPI */
typedef struct {
  uint8_t*            data_rx;      /* Указатель на буфер для приёма данных */
  uint8_t*            data_tx;      /* Указатель на буфер с передаваемыми данными */
  uint32_t            length;       /* Общая длина в битах (только для данных) */
  uint16_t            rx_len;       /* Длина приема в байтах */
  uint16_t            tx_len;       /* Длина передачи в байтах (только данные) */
  spi_device_handle_t spi_handle;   /* Дескриптор SPI-устройства */
  SemaphoreHandle_t   semaphore;    /* Семафор для уведомления о завершении */
  uint8_t             command;      /* SPI команда */
  uint32_t            address;      /* SPI адрес */
  uint8_t             command_bits; /* Биты команды (0 или 8) */
  uint8_t             address_bits; /* Биты адреса (0, 8, 16, 24, 32) */
  uint8_t             dummy_bits;   /* Dummy биты */
} spi_device_t;

/* ********************************************************** */
/* Структура для передачи данных по I2C */
typedef struct {
  i2c_master_dev_handle_t i2c_dev;      /* Дескриптор I2C-устройства, через которое будет происходить передача */
  uint16_t                addr;
  const uint8_t*          write_buffer; /* Указатель на буфер с передаваемыми данными */
  size_t                  write_size;   /* Размер буфера передачи */
  uint8_t*                read_buffer;  /* Указатель на буфер для приёма данных */
  size_t                  read_size;    /* Размер буфера приёма в байтах */
  SemaphoreHandle_t       semaphore;    /* Семафор, освобождаемый по завершении передачи, чтобы уведомить задачу-инициатора о завершении операции */
} i2c_device_t;

/* ********************************************************** */
/* Структура с настройками модуля */
typedef struct {
  /* Данные об устройстве */
  uint32_t DevRun;           /* Количество запусков изделия (максимум 9.999) */
  char     DevID[13];        /* Код изделия */
  char     DevSN[41];        /* Серийный номер */
  uint8_t  DevModuleID;      /* ID главного модуля (CRC от серийного номера) */
  char     NewDevID[13];     /* Новый код шлюза при обновлении прошивки */
  uint32_t NewDevFW;         /* Версия шлюза на сервере */
  char     ModuleSN[41];     /* Новый код модуля при обновлении прошивки */
  uint32_t ModuleFW;         /* Версия модуля на сервере */
  uint32_t CrcFW;            /* CRC32 файла прошивки на сервере */
  char     DevName[27];      /* Имя устройства (02.51.000-09_C4334B0CDADC) */

  char         HostName[33]; /* Имя хоста (02.51.000-09_C4334B0CDADC.local) */
  char         DevTag[2];    /* Тэг привязки */
  uint8_t      WiFiMode;     /* Режим работы WiFi */
  uint8_t      CapPortal;    /* Флаг что запускать при подключении к устройству (обычный интерфейс или Captive Portal) */
  uint8_t      DebColor[3];  /* Цвет (r, g, b) */
  debug_port_t DebPort;      /* Порт сервисного взаимодействия и логирования */
  uint8_t      DebLevel;     /* Уровень логирования */

  /* Параметры WEB */
  char WebUser[17]; /* Имя пользователя для доступа к закрытым областям */
  char WebPsw[17];  /* Пароль для доступа к закрытым областям */

  /* Настройки режима STA */
  char    StaSSID[33]; /* SSID точки доступа для подключения устройства */
  char    StaPSK[65];  /* Пароль точки доступа */
  uint8_t IPMode;      /* IP адрес устройства (динамический или статический) */
  char    StaIP[16];   /* IP адрес устройства, если IPMode установлен как STATIC_IP */
  char    StaMS[16];   /* Маска подсети, если IPMode установлен как STATIC_IP */
  char    StaGW[16];   /* IP адрес шлюза, если IPMode установлен как STATIC_IP */

  /* Настройки режима AP */
  char ApSSID[33]; /* SSID точки доступа для подключения устройства */
  char ApPSK[65];  /* Пароль от точки доступа */
  char ApIP[16];   /* IP адрес устройства, если ipMode установлен как STATIC_IP */
  char ApMS[16];   /* Маска подсети, если ipMode установлен как STATIC_IP */
  char ApGW[16];   /* IP адрес шлюза, если ipMode установлен как STATIC_IP */

  /* Файловая система */
  uint32_t    FSTotal;
  uint32_t    FSUsed;
  uint32_t    FSFree;
  uint8_t     FileCount;
  file_info_t FSList[MAX_FILES];

  /* Список обнаруженных модулей */
  uint8_t       ModuleCount;
  module_info_t ModuleList[MAX_MODULES];

  uint8_t ModuleID; /* ID модуля, который шлет данные (например в WebSocket) */
  uint8_t TargetID; /* ID целевого модуля (для байтового режима обмена) */

#if defined(CONFIG_USE_LORA)
  /* Переменные для конкретного модуля */
  uint8_t LoRaR1;    /* Состояние реле 1 */
  uint8_t LoRaR1Del; /* Время активного состояния 1 */
  uint8_t LoRaR2;    /* Состояние реле 2 */
  uint8_t LoRaR2Del; /* Время активного состояния 2 */

  uint8_t  LoRaMode; /* Режим работы модуля LoRa */
  uint16_t LoRaFRQ;  /* LoRa частота (470..520) */
  uint8_t  LoRaTxP;  /* LoRa мощность передатчика (0..22dBm) */
  uint8_t  LoRaBW;   /* LoRa Ширина канала (0..6) */
  uint8_t  LoRaSF;   /* LoRa фактор распространения (5..12) */
#endif

#if defined(CONFIG_USE_RM3100)
  /* Настройки магнитометра RM3100 */
  RM3100_t RM3100;
#endif

#if defined(DEV_00_00_000_00)
  Device_00_00_000_00_t Device_00_00_000_00;
#endif

  // #if defined(CONFIG_USE_ICM42688)
  //   ICM42688_t            ICM42688;
  //   attitudeEulerAngles_t attitude;  // absolute angle inclination in multiple of 0.1 degree    180 deg = 1800
  // #endif

#if defined(CONFIG_USE_GNSS)
  gnss_data_t gnss_data;
#endif


} main_config_t;
extern main_config_t config;

/* Структура для сообщения в очереди (используем в отправке пакетов WebSocket) */
typedef struct {
  uint8_t* encrypted_data; /* Указатель на зашифрованные данные */
  size_t   length_data;    /* Длина данных */
  uint32_t timestamp_ms;   /* Метка времени создания (например, xTaskGetTickCount() * portTICK_PERIOD_MS) */
  uint8_t  retry_count;    /* Сколько раз пытались отправить */
  uint8_t  max_retries;    /* Максимальное число попыток (можно задать при формировании) */
} websockets_encrypted_message_t;

/* Структура для описания ключей, значений, их типов и размера */
typedef struct {
  const char* key; /* 15 - Maximum length of NVS key name */
  void*       value;
  nvs_type_t  type;
  size_t      size;
  void (*on_update)();
} nvs_entry_t;

/* ------------------ Массив массивов ------------------ */
/* Здесь мы описываем "корневой" массив, который хранит ссылки на другие массивы */
typedef struct {
  const char*  name;           /* имя группы */
  nvs_entry_t* section_config; /* указатель на массив записей */
} config_group_t;
extern config_group_t config_group[];