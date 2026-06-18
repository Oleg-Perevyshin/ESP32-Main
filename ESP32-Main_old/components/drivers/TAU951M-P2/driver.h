/* components/drivers/TAU951M-P2/driver.h */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_TAU951M_P2)

#include <stddef.h>
#include <stdint.h>

/* Бинарный протокол ALLYSTAR */
#define TAU951M_START_SEQ       0xF1D9 /* Синхронизация сообщения */
#define TAU951M_CLASS_NAV       0x01   /* Навигационные данные */
#define TAU951M_CLASS_ACK       0x05   /* Подтверждение */
#define TAU951M_CLASS_CFG       0x06   /* Конфигурация */
#define TAU951M_CLASS_MON       0x0A   /* Мониторинг */
#define TAU951M_CLASS_AID       0x0B   /* Вспомогательные данные */

/* NMEA константы */
#define TAU951M_NMEA_CLASS      0xF0 /* Класс для NMEA сообщений */
#define TAU951M_MSG_GGA         0x00 /* Global Positioning System Fix Data */
#define TAU951M_MSG_GLL         0x01 /* Geographic Position - Latitude/Longitude */
#define TAU951M_MSG_GSA         0x02 /* GPS DOP and Active Satellites */
#define TAU951M_MSG_GSV         0x03 /* Satellites in View */
#define TAU951M_MSG_RMC         0x04 /* Recommended Minimum */
#define TAU951M_MSG_VTG         0x05 /* Track made good and Ground speed */

/* CFG команды */
#define TAU951M_CFG_MSG         0x01 /* Message rate configuration */
#define TAU951M_CFG_PRT         0x00 /* Port configuration */
#define TAU951M_CFG_PPS         0x04 /* Pulse Per Second configuration */
#define TAU951M_CFG_NAVSAT      0x3E /* Navigation satellite configuration */

/* Размеры буферов */
#define TAU951M_BUFFER_SIZE     4096 /* Основной буфер приема */
#define TAU951M_NMEA_SIZE       256  /* Буфер для одной NMEA строки */
#define TAU951M_MAX_PAYLOAD     1024 /* Максимальный размер payload */
#define TAU951M_MAX_CHKSUM      8    /* Fletcher-8 checksum size */

/* Константы для парсинга */
#define TAU951M_NMEA_PREFIX     '$'  /* Префикс NMEA сообщений */
#define TAU951M_BIN_PREFIX1     0xF1 /* Первый байт синхронизации */
#define TAU951M_BIN_PREFIX2     0xD9 /* Второй байт синхронизации */

/* Статус фиксации */
#define TAU951M_STATUS_NO_FIX   0 /* Нет фиксации */
#define TAU951M_STATUS_2D_FIX   1 /* 2D фиксация */
#define TAU951M_STATUS_DGPS_FIX 2 /* DGPS фиксация */
#define TAU951M_STATUS_RTK_FIX  3 /* RTK фиксация */
#define TAU951M_STATUS_3D_FIX   4 /* 3D фиксация */

/* Максимальные значения спутников */
#define TAU951M_MAX_SATS_GSA    32 /* Максимум спутников в GSA */
#define TAU951M_MAX_SATS_GSV    12 /* Максимум спутников в одном GSV */

/* Константы времени */
#define TAU951M_TIME_SCALE      10000 /* Масштабирование времени (1e-4 сек) */

/* Преобразование координат */
#define TAU951M_COORD_SCALE     10000000 /* 1e-7 градусов */

/* Признаки валидности */
#define TAU951M_GNSS_VALID      0x0001 /* GNSS данные валидны */
#define TAU951M_TIME_VALID      0x0002 /* Время валидно */
#define TAU951M_POSITION_VALID  0x0004 /* Позиция валидна */
#define TAU951M_VELOCITY_VALID  0x0008 /* Скорость валидна */
#define TAU951M_ATTITUDE_VALID  0x0010 /* Аттитюд валиден */

/* DOP значения */
#define TAU951M_DOP_SCALE       100 /* Масштабирование DOP (0.01) */

/* Преобразование скорости */
#define TAU951M_SPEED_SCALE     100 /* Масштабирование скорости (см/с) */

/* Преобразование курса */
#define TAU951M_HEADING_SCALE   10000 /* Масштабирование курса (1e-4 градусов) */

/* Определения констант для GNSS модуля */
#define MAX_SATS                32 /* Максимальное количество спутников для GSA/GSV */
#pragma pack(push, 1)
typedef struct {
  uint8_t  fix_state;              /* Состояние фиксации */
  uint16_t year;                   /* Год */
  uint8_t  month;                  /* Месяц */
  uint8_t  day;                    /* День */
  uint8_t  hour;                   /* Часы */
  uint8_t  minute;                 /* Минуты */
  uint8_t  second;                 /* Секунды */
  int32_t  lon;                    /* Долгота */
  int32_t  lat;                    /* Широта */
  int32_t  alt;                    /* Высота */
  uint16_t speed;                  /* Скорость */
  int16_t  heading;                /* Heading in degrees, scaled by 1e-2 */
  uint16_t pdop;                   /* Position DOP, scaled by 0.01 */
  uint16_t hdop;                   /* Горизонтальный DOP, scaled by 0.01 */
  uint16_t vdop;                   /* Вертикальный DOP, scaled by 0.01 */
  uint8_t  sat_in_use;             /* Количество используемых спутников */
  uint8_t  sat_in_view;            /* Количество видимых спутников */
} gnss_data_t;
#pragma pack(pop)

/* Callback функция для передачи данных */
typedef void (*tau951m_data_callback_t)(gnss_data_t* data, void* user_data);

/* Конфигурация драйвера */
typedef struct {
  uint8_t                 uart_port;     /* Номер UART порта */
  uint32_t                baud_rate;     /* Скорость передачи */
  tau951m_data_callback_t data_callback; /* Callback для данных */
  void*                   user_data;     /* Пользовательские данные */
} tau951m_driver_config_t;

/* Статистика драйвера */
typedef struct {
  uint32_t total_messages;  /* Всего сообщений */
  uint32_t nmea_messages;   /* NMEA сообщений */
  uint32_t binary_messages; /* Бинарных сообщений */
  uint32_t parse_errors;    /* Ошибок парсинга */
  uint32_t checksum_errors; /* Ошибок контрольной суммы */
} tau951m_driver_stats_t;

/* Статус драйвера */
typedef enum {
  TAU951M_STATUS_NOT_INIT = 0, /* Не инициализирован */
  TAU951M_STATUS_INIT     = 1, /* Инициализирован */
  TAU951M_STATUS_CONFIG   = 2, /* В процессе конфигурации */
  TAU951M_STATUS_READY    = 3, /* Готов к работе */
  TAU951M_STATUS_ERROR    = 4  /* Ошибка */
} tau951m_driver_status_t;

/* Результат операции */
typedef enum {
  TAU951M_OK             = 0,  /* Успешно */
  TAU951M_ERROR          = -1, /* Общая ошибка */
  TAU951M_ERROR_PARAM    = -2, /* Неверные параметры */
  TAU951M_ERROR_TIMEOUT  = -3, /* Таймаут */
  TAU951M_ERROR_CHECKSUM = -4, /* Ошибка контрольной суммы */
  TAU951M_ERROR_NOT_INIT = -5  /* Не инициализирован */
} tau951m_error_t;

/* Инициализация драйвера */
tau951m_error_t tau951m_driver_init(tau951m_driver_config_t* config);

/* Запуск обработки данных */
tau951m_error_t tau951m_driver_start(void);

/* Остановка обработки */
tau951m_error_t tau951m_driver_stop(void);

/* Обработка входящих данных */
tau951m_error_t tau951m_driver_process_data(const uint8_t* data, size_t length);

/* Конфигурация NMEA сообщений */
tau951m_error_t tau951m_driver_configure_nmea(uint8_t msg_id, uint8_t rate);

/* Настройка выходных портов */
tau951m_error_t tau951m_driver_configure_port(uint8_t port_id, uint32_t baud_rate, uint8_t proto_mask);

/* Запрос навигационных данных */
tau951m_error_t tau951m_driver_request_nav_data(void);

/* Сброс модуля */
tau951m_error_t tau951m_driver_reset(void);

/* Получение статистики */
tau951m_driver_stats_t* tau951m_driver_get_stats(void);

/* Получение статуса */
tau951m_driver_status_t tau951m_driver_get_status(void);

/* Отправка бинарной команды */
tau951m_error_t tau951m_driver_send_binary_command(uint8_t class_id, uint8_t msg_id, const uint8_t* payload, uint16_t payload_len);

/* Деинициализация */
void tau951m_driver_deinit(void);

#endif