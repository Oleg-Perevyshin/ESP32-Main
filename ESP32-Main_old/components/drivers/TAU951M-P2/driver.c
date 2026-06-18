/* components/drivers/TAU951M-P2/driver.c */
#include "driver.h"

#if defined(CONFIG_USE_TAU951M_P2)

#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <math.h>
#include <string.h>

#include "../../core/system_console/system_console.h"

/* Внутренние структуры драйвера */
typedef struct {
  uint8_t                 uart_port;                       /* UART порт */
  tau951m_data_callback_t data_callback;                   /* Callback функция */
  void*                   user_data;                       /* Пользовательские данные */
  tau951m_driver_status_t status;                          /* Текущий статус */
  tau951m_driver_stats_t  stats;                           /* Статистика */
  gnss_data_t             current_data;                    /* Текущие данные */
  uint8_t                 rx_buffer[TAU951M_BUFFER_SIZE];  /* Буфер приема */
  uint16_t                rx_buffer_pos;                   /* Позиция в буфере */
  uint8_t                 nmea_line[TAU951M_NMEA_SIZE];    /* Текущая NMEA строка */
  uint16_t                nmea_line_pos;                   /* Позиция в NMEA строке */
  uint8_t                 binary_msg[TAU951M_MAX_PAYLOAD]; /* Бинарное сообщение */
  uint16_t                binary_msg_pos;                  /* Позиция в бинарном сообщении */
  bool                    binary_header_received;          /* Получен заголовок бинарного сообщения */
  uint16_t                binary_payload_len;              /* Ожидаемая длина payload */
  uint8_t                 checksum_a, checksum_b;          /* Контрольная сумма Fletcher-8 */
} tau951m_driver_context_t;

/* Глобальный контекст драйвера */
static tau951m_driver_context_t g_driver_ctx         = {0};
static bool                     g_driver_initialized = false;

/* Вычисление контрольной суммы Fletcher-8 */
static void tau951m_calculate_checksum(const uint8_t* data, size_t len, uint8_t* ck_a, uint8_t* ck_b) {
  *ck_a = 0;
  *ck_b = 0;
  for(size_t i = 0; i < len; i++) {
    *ck_a += data[i];
    *ck_b += *ck_a;
  }
}

/* Отправка бинарной команды с ожиданием ответа */
static tau951m_error_t tau951m_send_command_with_response(uint8_t class_id, uint8_t msg_id, const uint8_t* payload, uint16_t payload_len, uint8_t* response,
                                                          uint16_t* response_len, uint32_t timeout_ms) {
  if(!g_driver_initialized) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Driver not initialized");
    return TAU951M_ERROR_NOT_INIT;
  }

  DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Command 0x%02X/0x%02X, len=%d", class_id, msg_id, payload_len);

  /* Пока упрощенная версия - просто отправляем без ожидания ответа */
  if(payload && payload_len > 0 && payload_len < 64) {
    uint8_t message[2 + 4 + 64 + 2]; /* max buffer */
    message[0] = (TAU951M_START_SEQ >> 8) & 0xFF;
    message[1] = TAU951M_START_SEQ & 0xFF;
    message[2] = class_id;
    message[3] = msg_id;
    message[4] = payload_len & 0xFF;
    message[5] = (payload_len >> 8) & 0xFF;

    memcpy(&message[6], payload, payload_len);

    /* Вычисление контрольной суммы */
    tau951m_calculate_checksum(&message[2], 4 + payload_len, &message[6 + payload_len], &message[7 + payload_len]);

    int sent = uart_write_bytes(g_driver_ctx.uart_port, (const char*) message, 6 + payload_len + 2);
    if(sent < 0) {
      DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Failed to send command");
      return TAU951M_ERROR;
    }
  }

  return TAU951M_OK;
}

/* Конфигурация модуля в бинарный режим */
static tau951m_error_t tau951m_configure_binary_mode(void) {
  DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Driver ready for NMEA parsing...");

  /* Упрощенная конфигурация - просто успешное завершение */
  /* В будущем здесь можно добавить настройку через команды */
  DEBUG_PRINT(LOG_INFO, "TAU951M Driver", "Driver initialized for NMEA parsing");
  return TAU951M_OK;
}

/* Парсинг NMEA строки GGA */
static void tau951m_parse_gga(const char* sentence, size_t len) {
  char fields[15][32] = {0};
  int  field_count    = 0;
  int  field_pos      = 0;

  /* Разбиение строки на поля - пропускаем $ + тип сообщения (6 символов) */
  for(size_t i = 6; i < len && field_count < 15; i++) {
    if(sentence[i] == ',' || sentence[i] == '*') {
      fields[field_count][field_pos] = '\0';
      field_count++;
      field_pos = 0;
      if(sentence[i] == '*') break;
    } else {
      if(field_pos < 31) { fields[field_count][field_pos++] = sentence[i]; }
    }
  }

  /* Время (UTC) */
  if(field_count > 1 && fields[1][0]) {
    int time_val                     = atoi(fields[1]);
    g_driver_ctx.current_data.hour   = (time_val / 10000) % 24;
    g_driver_ctx.current_data.minute = (time_val / 100) % 60;
    g_driver_ctx.current_data.second = time_val % 100;
    g_driver_ctx.current_data.year += 2000; /* Добавляем век */
  }

  /* Координаты */
  if(field_count > 3 && fields[2][0] && fields[4][0]) {
    double lat_deg = atof(fields[2]);
    double lat_min = fmod(lat_deg, 100.0) / 60.0;
    lat_deg        = (int) (lat_deg / 100) + lat_min;
    if(fields[3][0] == 'S') lat_deg = -lat_deg;
    g_driver_ctx.current_data.lat = (int32_t) (lat_deg * TAU951M_COORD_SCALE);

    double lon_deg                = atof(fields[4]);
    double lon_min                = fmod(lon_deg, 100.0) / 60.0;
    lon_deg                       = (int) (lon_deg / 100) + lon_min;
    if(fields[5][0] == 'W') lon_deg = -lon_deg;
    g_driver_ctx.current_data.lon = (int32_t) (lon_deg * TAU951M_COORD_SCALE);
  }

  /* Качество фиксации */
  if(field_count > 6 && fields[6][0]) {
    uint8_t quality = atoi(fields[6]);
    switch(quality) {
      case 1: g_driver_ctx.current_data.fix_state = TAU951M_STATUS_3D_FIX; break;
      case 2: g_driver_ctx.current_data.fix_state = TAU951M_STATUS_DGPS_FIX; break;
      case 4: g_driver_ctx.current_data.fix_state = TAU951M_STATUS_RTK_FIX; break;
      default: g_driver_ctx.current_data.fix_state = TAU951M_STATUS_NO_FIX; break;
    }
  }

  /* Высота */
  if(field_count > 9 && fields[9][0]) { g_driver_ctx.current_data.alt = (int32_t) (atof(fields[9]) * 100); /* Метры в сантиметры */ }

  g_driver_ctx.stats.nmea_messages++;
}

/* Парсинг NMEA строки RMC */
static void tau951m_parse_rmc(const char* sentence, size_t len) {
  char fields[13][32] = {0};
  int  field_count    = 0;
  int  field_pos      = 0;

  // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  for(size_t i = 6; i < len && field_count < 13; i++) {
    if(sentence[i] == ',' || sentence[i] == '*') {
      fields[field_count][field_pos] = '\0';
      field_count++;
      field_pos = 0;
      if(sentence[i] == '*') break;
    } else {
      if(field_pos < 31) { fields[field_count][field_pos++] = sentence[i]; }
    }
  }

  /* Дата */
  if(field_count > 9 && fields[9][0]) {
    int date_val                    = atoi(fields[9]);
    g_driver_ctx.current_data.day   = (date_val / 10000) % 100;
    g_driver_ctx.current_data.month = (date_val / 100) % 100;
    g_driver_ctx.current_data.year  = 2000 + (date_val % 100);
  }

  /* Скорость в узлах */
  if(field_count > 7 && fields[7][0]) {
    double speed_knots              = atof(fields[7]);
    g_driver_ctx.current_data.speed = (uint16_t) (speed_knots * 51.444); /* Узлы в см/с */
  }

  /* Курс */
  if(field_count > 8 && fields[8][0]) {
    double heading                    = atof(fields[8]);
    g_driver_ctx.current_data.heading = (int16_t) (heading * TAU951M_HEADING_SCALE);
  }

  g_driver_ctx.stats.nmea_messages++;
}

/* Парсинг NMEA строки GSA */
static void tau951m_parse_gsa(const char* sentence, size_t len) {
  char fields[19][16] = {0};
  int  field_count    = 0;
  int  field_pos      = 0;

  // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  for(size_t i = 6; i < len && field_count < 19; i++) {
    if(sentence[i] == ',' || sentence[i] == '*') {
      fields[field_count][field_pos] = '\0';
      field_count++;
      field_pos = 0;
      if(sentence[i] == '*') break;
    } else {
      if(field_pos < 15) { fields[field_count][field_pos++] = sentence[i]; }
    }
  }

  /* Режим и используемые спутники */
  if(field_count > 3) {
    g_driver_ctx.current_data.sat_in_use = 0;
    for(int i = 3; i < 15 && fields[i][0] && i < field_count; i++) {
      if(fields[i][0] != '0') g_driver_ctx.current_data.sat_in_use++;
    }
  }

  /* DOP значения */
  if(field_count > 17 && fields[15][0]) { g_driver_ctx.current_data.pdop = (uint16_t) (atof(fields[15]) * TAU951M_DOP_SCALE); }
  if(field_count > 18 && fields[16][0]) { g_driver_ctx.current_data.hdop = (uint16_t) (atof(fields[16]) * TAU951M_DOP_SCALE); }
  if(field_count > 19 && fields[17][0]) { g_driver_ctx.current_data.vdop = (uint16_t) (atof(fields[17]) * TAU951M_DOP_SCALE); }

  g_driver_ctx.stats.nmea_messages++;
}

/* Парсинг NMEA строки GSV (только подсчет видимых спутников) */
static void tau951m_parse_gsv(const char* sentence, size_t len) {
  char fields[20][16] = {0};
  int  field_count    = 0;
  int  field_pos      = 0;

  // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  for(size_t i = 6; i < len && field_count < 20; i++) {
    if(sentence[i] == ',' || sentence[i] == '*') {
      fields[field_count][field_pos] = '\0';
      field_count++;
      field_pos = 0;
      if(sentence[i] == '*') break;
    } else {
      if(field_pos < 15) { fields[field_count][field_pos++] = sentence[i]; }
    }
  }

  /* Общее количество спутников (из первого GSV сообщения) */
  if(field_count > 3 && fields[2][0] && fields[3][0]) {
    /* fields[2] - номер сообщения в серии, fields[3] - общее количество спутников */
    if(atoi(fields[2]) == 1) { /* Первое сообщение в серии */
      g_driver_ctx.current_data.sat_in_view = atoi(fields[3]);
    }
  }

  g_driver_ctx.stats.nmea_messages++;
}

/* Парсинг NMEA строки VTG */
static void tau951m_parse_vtg(const char* sentence, size_t len) {
  char fields[10][32] = {0};
  int  field_count    = 0;
  int  field_pos      = 0;

  // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  for(size_t i = 6; i < len && field_count < 10; i++) {
    if(sentence[i] == ',' || sentence[i] == '*') {
      fields[field_count][field_pos] = '\0';
      field_count++;
      field_pos = 0;
      if(sentence[i] == '*') break;
    } else {
      if(field_pos < 31) { fields[field_count][field_pos++] = sentence[i]; }
    }
  }

  /* Скорость в км/ч */
  if(field_count > 7 && fields[7][0]) {
    double speed_kmh                = atof(fields[7]);
    g_driver_ctx.current_data.speed = (uint16_t) (speed_kmh * 27.7778); /* км/ч в см/с */
  }

  /* Курс */
  if(field_count > 1 && fields[1][0]) {
    double heading                    = atof(fields[1]);
    g_driver_ctx.current_data.heading = (int16_t) (heading * TAU951M_HEADING_SCALE);
  }

  g_driver_ctx.stats.nmea_messages++;
}

/* Парсер GLL сообщения (Geographic Position - Latitude/Longitude) */
static void tau951m_parse_gll(const char* sentence, size_t len) {
  char fields[8][32] = {0};
  int  field_count   = 0;
  int  field_pos     = 0;

  // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  for(size_t i = 6; i < len && field_count < 8; i++) {
    if(sentence[i] == ',' || sentence[i] == '*') {
      fields[field_count][field_pos] = '\0';
      field_count++;
      field_pos = 0;
      if(sentence[i] == '*') break;
    } else {
      if(field_pos < 31) { fields[field_count][field_pos++] = sentence[i]; }
    }
  }

  /* Координаты */
  if(field_count >= 4 && fields[0][0] && fields[1][0] && fields[2][0] && fields[3][0]) {
    /* Широта: формат llll.llllll */
    double lat_ddmm    = atof(fields[0]);
    int    lat_deg     = (int) (lat_ddmm / 100);
    double lat_min     = lat_ddmm - (lat_deg * 100);
    double lat_decimal = lat_deg + (lat_min / 60.0);
    if(fields[1][0] == 'S') lat_decimal = -lat_decimal;
    g_driver_ctx.current_data.lat = (int32_t) (lat_decimal * TAU951M_COORD_SCALE); /* миллиградусы */

    /* Долгота: формат yyyyy.yyyyyy */
    double lon_dddmm              = atof(fields[2]);
    int    lon_deg                = (int) (lon_dddmm / 100);
    double lon_min                = lon_dddmm - (lon_deg * 100);
    double lon_decimal            = lon_deg + (lon_min / 60.0);
    if(fields[3][0] == 'W') lon_decimal = -lon_decimal;
    g_driver_ctx.current_data.lon = (int32_t) (lon_decimal * TAU951M_COORD_SCALE); /* миллиградусы */
  }

  /* Время UTC - парсинг hhmmss.fff */
  if(field_count >= 5 && fields[4][0]) {
    /* Используем sscanf для корректного парсинга времени */
    int hour = 0, minute = 0, second = 0;
    if(sscanf(fields[4], "%2d%2d%2d", &hour, &minute, &second) >= 3) {
      g_driver_ctx.current_data.hour   = (uint8_t) hour;
      g_driver_ctx.current_data.minute = (uint8_t) minute;
      g_driver_ctx.current_data.second = (uint8_t) second;
    }
  }

  /* Статус валидности данных */
  if(field_count >= 6 && fields[5][0]) {
    if(fields[5][0] == 'A') {
      /* Данные валидны - устанавливаем статус фиксации */
      g_driver_ctx.current_data.fix_state = (g_driver_ctx.current_data.fix_state < TAU951M_STATUS_2D_FIX) ? TAU951M_STATUS_2D_FIX
                                                                                                          : g_driver_ctx.current_data.fix_state;
    } else {
      g_driver_ctx.current_data.fix_state = TAU951M_STATUS_NO_FIX;
    }
  }

  g_driver_ctx.stats.nmea_messages++;
}

/* Парсер GRS сообщения (GNSS Range Residuals) */
/* GRS содержит информацию об остатках дальности, но не добавляет новых данных в gnss_data_t */
/* Это сообщение используется для диагностики качества сигнала и не требует заполнения основных полей */
static void tau951m_parse_grs(const char* sentence, size_t len) {
  // char fields[20][32] = {0};
  // int  field_count    = 0;
  // int  field_pos      = 0;

  // // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  // for(size_t i = 6; i < len && field_count < 20; i++) {
  //   if(sentence[i] == ',' || sentence[i] == '*') {
  //     fields[field_count][field_pos] = '\0';
  //     field_count++;
  //     field_pos = 0;
  //     if(sentence[i] == '*') break;
  //   } else {
  //     if(field_pos < 31) { fields[field_count][field_pos++] = sentence[i]; }
  //   }
  // }

  // g_driver_ctx.stats.nmea_messages++;
}

/* Парсер ZDA сообщения (UTC Time and Date) */
static void tau951m_parse_zda(const char* sentence, size_t len) {
  char fields[8][32] = {0};
  int  field_count   = 0;
  int  field_pos     = 0;

  // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  // Для ZDA: $GNZDA, время, день, месяц, год, зона_часы, зона_минуты
  for(size_t i = 6; i < len && field_count < 8; i++) {
    if(sentence[i] == ',' || sentence[i] == '*') {
      fields[field_count][field_pos] = '\0';
      field_count++;
      field_pos = 0;
      if(sentence[i] == '*') break;
    } else {
      if(field_pos < 31) { fields[field_count][field_pos++] = sentence[i]; }
    }
  }

  /* Время UTC - парсинг hhmmss.fff (поле[1]) */
  if(field_count >= 2 && fields[1][0]) {
    /* Используем sscanf для корректного парсинга времени */
    int hour = 0, minute = 0, second = 0;
    if(sscanf(fields[1], "%2d%2d%2d", &hour, &minute, &second) >= 3) {
      g_driver_ctx.current_data.hour   = (uint8_t) hour;
      g_driver_ctx.current_data.minute = (uint8_t) minute;
      g_driver_ctx.current_data.second = (uint8_t) second;
    }
  }

  /* Дата (поля[2], [3], [4]) */
  if(field_count >= 5 && fields[2][0] && fields[3][0] && fields[4][0]) {
    g_driver_ctx.current_data.day   = (uint8_t) atoi(fields[2]);
    g_driver_ctx.current_data.month = (uint8_t) atoi(fields[3]);
    g_driver_ctx.current_data.year  = (uint16_t) atoi(fields[4]);
  }

  g_driver_ctx.stats.nmea_messages++;
}

/* Парсер GST сообщения (GPS Pseudorange Noise Statistics) */
/* GST содержит статистику точности измерений, но не добавляет основные данные в gnss_data_t */
/* Это сообщение используется для диагностики качества сигнала */
static void tau951m_parse_gst(const char* sentence, size_t len) {
  // char fields[9][32] = {0};
  // int  field_count   = 0;
  // int  field_pos     = 0;

  // // Парсим поля после $ + тип сообщения (6 символов: $ + 2-симв префикс + 3-симв тип)
  // for(size_t i = 6; i < len && field_count < 9; i++) {
  //   if(sentence[i] == ',' || sentence[i] == '*') {
  //     fields[field_count][field_pos] = '\0';
  //     field_count++;
  //     field_pos = 0;
  //     if(sentence[i] == '*') break;
  //   } else {
  //     if(field_pos < 31) { fields[field_count][field_pos++] = sentence[i]; }
  //   }
  // }

  // g_driver_ctx.stats.nmea_messages++;
}

/* Обработка входящих данных */
static tau951m_error_t tau951m_process_incoming_data(const uint8_t* data, size_t length) {
  if(!data || length == 0) return TAU951M_ERROR_PARAM;

  g_driver_ctx.stats.total_messages++;

  for(size_t i = 0; i < length; i++) {
    uint8_t byte = data[i];

    /* Детекция бинарного сообщения */
    if(byte == TAU951M_BIN_PREFIX1) {
      /* Проверяем следующий байт */
      if(i + 1 < length && data[i + 1] == TAU951M_BIN_PREFIX2) {
        g_driver_ctx.binary_msg_pos                            = 0;
        g_driver_ctx.binary_header_received                    = false;
        g_driver_ctx.checksum_a                                = 0;
        g_driver_ctx.checksum_b                                = 0;
        g_driver_ctx.binary_msg[g_driver_ctx.binary_msg_pos++] = byte;
      }
    }

    /* Обработка бинарного сообщения */
    if(g_driver_ctx.binary_msg_pos > 0 && g_driver_ctx.binary_msg_pos < TAU951M_MAX_PAYLOAD) {
      g_driver_ctx.binary_msg[g_driver_ctx.binary_msg_pos++] = byte;

      if(g_driver_ctx.binary_msg_pos >= 8 && !g_driver_ctx.binary_header_received) {
        /* Получен заголовок, определяем длину payload */
        uint16_t payload_len                = g_driver_ctx.binary_msg[4] | (g_driver_ctx.binary_msg[5] << 8);
        g_driver_ctx.binary_payload_len     = payload_len;
        g_driver_ctx.binary_header_received = true;
      }

      if(g_driver_ctx.binary_header_received && g_driver_ctx.binary_msg_pos >= 8 + g_driver_ctx.binary_payload_len + 2) {
        /* Сообщение полностью получено */
        g_driver_ctx.stats.binary_messages++;

        /* Проверка контрольной суммы */
        uint8_t calc_ck_a = 0, calc_ck_b = 0;
        tau951m_calculate_checksum(&g_driver_ctx.binary_msg[2], 4 + g_driver_ctx.binary_payload_len, &calc_ck_a, &calc_ck_b);

        uint8_t msg_ck_a = g_driver_ctx.binary_msg[8 + g_driver_ctx.binary_payload_len];
        uint8_t msg_ck_b = g_driver_ctx.binary_msg[9 + g_driver_ctx.binary_payload_len];

        if(calc_ck_a == msg_ck_a && calc_ck_b == msg_ck_b) {
          /* Контрольная сумма корректна */
          uint8_t class_id = g_driver_ctx.binary_msg[2];
          uint8_t msg_id   = g_driver_ctx.binary_msg[3];

          DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Binary msg: 0x%02X/0x%02X, len=%d", class_id, msg_id, g_driver_ctx.binary_payload_len);
        } else {
          g_driver_ctx.stats.checksum_errors++;
          DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Binary checksum error");
        }

        /* Сброс состояния */
        g_driver_ctx.binary_msg_pos         = 0;
        g_driver_ctx.binary_header_received = false;
      }
    }

    /* Обработка NMEA данных */
    if(byte == TAU951M_NMEA_PREFIX) { g_driver_ctx.nmea_line_pos = 0; }

    if(g_driver_ctx.nmea_line_pos < TAU951M_NMEA_SIZE - 1) { g_driver_ctx.nmea_line[g_driver_ctx.nmea_line_pos++] = byte; }

    /* Завершение NMEA строки */
    if(byte == '\n' && g_driver_ctx.nmea_line_pos > 5) {
      g_driver_ctx.nmea_line[g_driver_ctx.nmea_line_pos] = '\0';

      /* Парсинг по типу сообщения - игнорируем префикс спутниковой системы */
      /* Поддерживаемые типы: GGA, GLL, GSA, GRS, GSV, RMC, VTG, ZDA, GST, TXT */
      if(g_driver_ctx.nmea_line[0] == TAU951M_NMEA_PREFIX && g_driver_ctx.nmea_line_pos >= 6) {
        /* Извлекаем тип сообщения (позиции 3-5) */
        char msg_type[4] = {0};
        memcpy(msg_type, (char*) &g_driver_ctx.nmea_line[3], 3);

        /* Сопоставляем с поддерживаемыми типами */
        if(strcmp(msg_type, "GGA") == 0) {
          tau951m_parse_gga((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "RMC") == 0) {
          tau951m_parse_rmc((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "GSA") == 0) {
          tau951m_parse_gsa((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "GSV") == 0) {
          tau951m_parse_gsv((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "VTG") == 0) {
          tau951m_parse_vtg((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "GLL") == 0) {
          tau951m_parse_gll((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "GRS") == 0) {
          tau951m_parse_grs((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "ZDA") == 0) {
          tau951m_parse_zda((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "GST") == 0) {
          tau951m_parse_gst((char*) g_driver_ctx.nmea_line, g_driver_ctx.nmea_line_pos);
        } else if(strcmp(msg_type, "TXT") == 0) {
          /* Сообщения TXT игнорируем (статус антенны) */
        } else {
          // DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Unknown NMEA Type: %.6s | Data: %s", g_driver_ctx.nmea_line, g_driver_ctx.nmea_line);
        }
      }

      g_driver_ctx.nmea_line_pos = 0;

      /* Вызов callback с обновленными данными */
      if(g_driver_ctx.data_callback) { g_driver_ctx.data_callback(&g_driver_ctx.current_data, g_driver_ctx.user_data); }
    }
  }

  return TAU951M_OK;
}

/* Публичные функции API */

/* Инициализация драйвера */
tau951m_error_t tau951m_driver_init(tau951m_driver_config_t* config) {
  if(!config || !config->data_callback || config->uart_port > UART_NUM_2) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Invalid initialization parameters");
    return TAU951M_ERROR_PARAM;
  }

  if(g_driver_initialized) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Driver already initialized");
    return TAU951M_ERROR;
  }

  /* Инициализация контекста */
  memset(&g_driver_ctx, 0, sizeof(g_driver_ctx));
  g_driver_ctx.uart_port     = config->uart_port;
  g_driver_ctx.data_callback = config->data_callback;
  g_driver_ctx.user_data     = config->user_data;
  g_driver_ctx.status        = TAU951M_STATUS_INIT;

  /* Конфигурация UART */
  uart_config_t uart_config  = {.baud_rate  = config->baud_rate,
                                .data_bits  = UART_DATA_8_BITS,
                                .parity     = UART_PARITY_DISABLE,
                                .stop_bits  = UART_STOP_BITS_1,
                                .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
                                .source_clk = UART_SCLK_DEFAULT};

  if(uart_param_config(config->uart_port, &uart_config) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Failed to configure UART");
    return TAU951M_ERROR;
  }

/* Настройка пинов - используем константы из gnss.h */
#if defined(CONFIG_USE_TAU951M_P2)
  if(uart_set_pin(config->uart_port, 17, 18, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Failed to set UART pins");
    return TAU951M_ERROR;
  }
#endif

  if(uart_driver_install(config->uart_port, TAU951M_BUFFER_SIZE, 0, 0, NULL, 0) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Failed to install UART driver");
    return TAU951M_ERROR;
  }

  if(uart_flush_input(config->uart_port) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Failed to flush input buffer");
    uart_driver_delete(config->uart_port);
    return TAU951M_ERROR;
  }

  g_driver_initialized = true;
  DEBUG_PRINT(LOG_INFO, "TAU951M Driver", "Initialized successfully on UART%d @ %d baud", config->uart_port, config->baud_rate);

  return TAU951M_OK;
}

/* Запуск обработки данных */
tau951m_error_t tau951m_driver_start(void) {
  if(!g_driver_initialized) { return TAU951M_ERROR_NOT_INIT; }

  if(g_driver_ctx.status != TAU951M_STATUS_INIT) {
    DEBUG_PRINT(LOG_ERROR, "TAU951M Driver", "Invalid status for start: %d", g_driver_ctx.status);
    return TAU951M_ERROR;
  }

  g_driver_ctx.status = TAU951M_STATUS_CONFIG;
  DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Starting configuration...");

  /* Конфигурация модуля в бинарный режим */
  tau951m_error_t result = tau951m_configure_binary_mode();
  if(result != TAU951M_OK) {
    g_driver_ctx.status = TAU951M_STATUS_ERROR;
    return result;
  }

  g_driver_ctx.status = TAU951M_STATUS_READY;
  DEBUG_PRINT(LOG_INFO, "TAU951M Driver", "Started successfully");

  return TAU951M_OK;
}

/* Остановка обработки */
tau951m_error_t tau951m_driver_stop(void) {
  if(!g_driver_initialized) { return TAU951M_ERROR_NOT_INIT; }

  g_driver_ctx.status = TAU951M_STATUS_NOT_INIT;
  DEBUG_PRINT(LOG_INFO, "TAU951M Driver", "Stopped");

  return TAU951M_OK;
}

/* Обработка входящих данных */
tau951m_error_t tau951m_driver_process_data(const uint8_t* data, size_t length) {
  if(!g_driver_initialized || g_driver_ctx.status != TAU951M_STATUS_READY) { return TAU951M_ERROR_NOT_INIT; }

  return tau951m_process_incoming_data(data, length);
}

/* Конфигурация NMEA сообщений */
tau951m_error_t tau951m_driver_configure_nmea(uint8_t msg_id, uint8_t rate) {
  if(!g_driver_initialized) { return TAU951M_ERROR_NOT_INIT; }

  DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Configure NMEA msg 0x%02X, rate %d", msg_id, rate);
  return TAU951M_OK; /* Упрощенная версия */
}

/* Настройка выходных портов */
tau951m_error_t tau951m_driver_configure_port(uint8_t port_id, uint32_t baud_rate, uint8_t proto_mask) {
  if(!g_driver_initialized) { return TAU951M_ERROR_NOT_INIT; }

  DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Configure port %d, baud %d", port_id, baud_rate);
  return TAU951M_OK; /* Упрощенная версия */
}

/* Запрос навигационных данных */
tau951m_error_t tau951m_driver_request_nav_data(void) {
  if(!g_driver_initialized) { return TAU951M_ERROR_NOT_INIT; }

  DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Request nav data");
  return TAU951M_OK; /* Упрощенная версия */
}

/* Сброс модуля */
tau951m_error_t tau951m_driver_reset(void) {
  if(!g_driver_initialized) { return TAU951M_ERROR_NOT_INIT; }

  DEBUG_PRINT(LOG_DEBUG, "TAU951M Driver", "Module reset");
  g_driver_ctx.status = TAU951M_STATUS_INIT;
  return TAU951M_OK; /* Упрощенная версия */
}

/* Получение статистики */
tau951m_driver_stats_t* tau951m_driver_get_stats(void) { return &g_driver_ctx.stats; }

/* Получение статуса */
tau951m_driver_status_t tau951m_driver_get_status(void) { return g_driver_ctx.status; }

/* Отправка бинарной команды */
tau951m_error_t tau951m_driver_send_binary_command(uint8_t class_id, uint8_t msg_id, const uint8_t* payload, uint16_t payload_len) {
  return tau951m_send_command_with_response(class_id, msg_id, payload, payload_len, NULL, NULL, 1000);
}

/* Деинициализация */
void tau951m_driver_deinit(void) {
  if(g_driver_initialized) {
    tau951m_driver_stop();
    uart_driver_delete(g_driver_ctx.uart_port);
    g_driver_initialized = false;
    DEBUG_PRINT(LOG_INFO, "TAU951M Driver", "Deinitialized");
  }
}

#endif