/* components/utilities/cbor_mini/cbor_decoder.c | RFC 8949 */
#include <endian.h>
#include <esp_log.h>
#include <math.h>
#include <mbedtls/base64.h>
#include <string.h>

#include "cbor_mini.h"
#include "common.h"
#include "config_service.h"
#include "file_system.h"
#include "system_console.h"

/* ********************************************************** */
/* Работа с протоколом POE-CBOR */
/* Инициализация парсера */
void cbor_decoder_poe_init(cbor_t* parser, uint8_t* cbor_data, size_t size) {
  parser->data = cbor_data;
  parser->size = size;
  parser->pos  = 0;
}

/* Чтение заголовка и получение типа и значения */
static bool cbor_read_header(cbor_t* parser, CBOR_e* major, uint64_t* value) {
  if(parser->pos >= parser->size) return false;
  uint8_t first      = parser->data[parser->pos++];
  *major             = first >> 5;
  uint8_t additional = first & 0x1F;
  if(additional < CBOR_NUM_BYTE) {
    *value = additional;
    return true;
  }
  size_t bytes = 0;
  if(additional == CBOR_NUM_BYTE) bytes = 1;
  else if(additional == CBOR_FLOAT_HALF) bytes = 2;
  else if(additional == CBOR_FLOAT) bytes = 4;
  else if(additional == CBOR_DOUBLE) bytes = 8;
  else return false;
  if(parser->pos + bytes > parser->size) return false;
  *value = 0;
  for(size_t i = 0; i < bytes; i++) { *value = (*value << 8) | parser->data[parser->pos++]; }
  return true;
}

/* Пропуск одного значения (рекурсивно) */
bool cbor_skip_value(cbor_t* parser) {
  if(parser->pos >= parser->size) return false;
  CBOR_e   major;
  uint64_t value;
  if(!cbor_read_header(parser, &major, &value)) return false;
  switch(major) {
    /* ЦЕЛЫЕ ЧИСЛА */
    case CBOR_INT:
    case CBOR_NEG:
      /* Значение уже полностью содержится в заголовке */
      return true;

    /* СТРОКИ */
    case CBOR_BYTE:
    case CBOR_UTF8:
      if(value == 31) {
        /* Массив байт или строка неопределённой длины содержит элементы до break */
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == 0xFF) { /* Break код */
            parser->pos++;
            return true;
          }
          /* Каждый фрагмент - это полноценное CBOR значение (строка или что-то ещё) */
          if(!cbor_skip_value(parser)) return false;
        }
        return false; /* Достигнут конец данных без break */
      } else {
        /* Определённая длина: просто перематываем указатель на value байт */
        if(parser->pos + value > parser->size) return false;
        parser->pos += value;
        return true;
      }

    /* МАССИВЫ */
    case CBOR_ARRAY:
      if(value == 31) {
        /* Массив неопределённой длины содержит элементы до break */
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == 0xFF) {
            parser->pos++;
            return true;
          }
          if(!cbor_skip_value(parser)) return false;
        }
        return false;
      } else {
        /* Массив фиксированной длины: пропускаем ровно value элементов */
        for(uint64_t i = 0; i < value; i++) {
          if(!cbor_skip_value(parser)) return false;
        }
        return true;
      }

    /* СЛОВАРИ (MAP) */
    case CBOR_MAP:
      if(value == 31) {
        /* Словарь неопределённой длины содержит пары ключ-значение до break */
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == 0xFF) {
            parser->pos++;
            return true;
          }
          if(!cbor_skip_value(parser)) return false;
          if(!cbor_skip_value(parser)) return false;
        }
        return false;
      } else {
        /* Словарь фиксированной длины: пропускаем value пар ключ-значение */
        for(uint64_t i = 0; i < value; i++) {
          if(!cbor_skip_value(parser)) return false; /* Ключ */
          if(!cbor_skip_value(parser)) return false; /* Значение */
        }
        return true;
      }

    case CBOR_TAG: /* Major type 6: семантический тег */ return cbor_skip_value(parser);

    /* ПРОСТЫЕ ЗНАЧЕНИЯ И ЧИСЛА С ПЛАВАЮЩЕЙ ТОЧКОЙ */
    case CBOR_SIMPLE:
      if(value >= 24 && value <= 27) {
        /* Значения 24-27 соответствуют float16, float32, float64 (прочитаны в заголовке как value) */
        return true;
      }
      /* Остальные значения (false, true, null, undefined и др.) полностью содержатся в заголовке */
      return true;

    default: return false; /* Неизвестный major тип */
  }
}

/* Получение текущей позиции в CBOR потоке */
uint8_t* cbor_get_current_position(cbor_t* parser) { return parser->data + parser->pos; }

/* Парсинг Null */
bool cbor_decode_null(cbor_t* parser) {
  size_t   saved = parser->pos;
  CBOR_e   major;
  uint64_t value;
  if(!cbor_read_header(parser, &major, &value)) return false;
  if(major == CBOR_SIMPLE && value == CBOR_NULL) return true;
  parser->pos = saved;
  return false;
}

/* Парсинг Bool */
bool cbor_decode_bool(cbor_t* parser, bool* value) {
  if(!parser || !value) return false;
  size_t   saved = parser->pos;
  CBOR_e   major;
  uint64_t simple_val;
  if(cbor_read_header(parser, &major, &simple_val) && major == CBOR_SIMPLE) {
    if(simple_val == CBOR_FALSE) {
      *value = false;
      return true;
    }
    if(simple_val == CBOR_TRUE) {
      *value = true;
      return true;
    }
  }
  parser->pos = saved;
  return false;
}

/* Парсинг UInt */
bool cbor_decode_uint(cbor_t* parser, uint32_t* out) {
  CBOR_e   major;
  uint64_t value;
  size_t   saved = parser->pos;
  if(!cbor_read_header(parser, &major, &value)) return false;
  if(major != CBOR_INT) {
    parser->pos = saved;
    return false;
  }
  if(value > UINT32_MAX) {
    parser->pos = saved;
    return false;
  }
  *out = (uint32_t) value;
  return true;
}

/* Парсинг Int */
bool cbor_decode_int(cbor_t* parser, int32_t* out) {
  CBOR_e   major;
  uint64_t value;
  size_t   saved = parser->pos;
  if(!cbor_read_header(parser, &major, &value)) return false;
  if(major == CBOR_INT) {
    if(value > INT32_MAX) {
      parser->pos = saved;
      return false;
    }
    *out = (int32_t) value;
    return true;
  } else if(major == CBOR_NEG) {
    if(value > INT32_MAX) {
      parser->pos = saved;
      return false;
    }
    *out = -1 - (int32_t) value;
    return true;
  }
  parser->pos = saved;
  return false;
}

/* Парсинг Float */
bool cbor_decode_float(cbor_t* parser, float* out) {
  if(!parser || !out || parser->pos >= parser->size) return false;
  size_t  saved      = parser->pos;
  uint8_t first      = parser->data[parser->pos];
  uint8_t major      = first >> 5;
  uint8_t additional = first & 0x1F;
  if(major != CBOR_SIMPLE) return false;
  if(additional != CBOR_FLOAT) return false;
  parser->pos++;
  if(parser->pos + 4 > parser->size) {
    parser->pos = saved;
    return false;
  }
  uint32_t bits;
  memcpy(&bits, parser->data + parser->pos, 4);
  bits = be32toh(bits);
  parser->pos += 4;
  memcpy(out, &bits, 4);
  return true;
}

/* Парсинг Double */
bool cbor_decode_double(cbor_t* parser, double* out) {
  if(!parser || !out || parser->pos >= parser->size) return false;
  size_t  saved      = parser->pos;
  uint8_t first      = parser->data[parser->pos];
  uint8_t major      = first >> 5;
  uint8_t additional = first & 0x1F;
  if(major != CBOR_SIMPLE) return false;
  if(additional != CBOR_DOUBLE) return false;
  parser->pos++;
  if(parser->pos + 8 > parser->size) {
    parser->pos = saved;
    return false;
  }
  uint64_t bits;
  memcpy(&bits, parser->data + parser->pos, 8);
  bits = be64toh(bits);
  parser->pos += 8;
  memcpy(out, &bits, 8);
  return true;
}

/* Парсинг строки */
bool cbor_decode_string(cbor_t* parser, const char** out, size_t* len) {
  size_t   saved = parser->pos;
  CBOR_e   major;
  uint64_t value;
  if(!cbor_read_header(parser, &major, &value)) return false;
  if(major != CBOR_UTF8) {
    parser->pos = saved;
    return false;
  }
  if(value == 31) {
    parser->pos = saved;
    return false;
  }
  if(parser->pos + value > parser->size) {
    parser->pos = saved;
    return false;
  }
  *out = (const char*) (parser->data + parser->pos);
  *len = (size_t) value;
  parser->pos += value;
  return true;
}

/* Парсинг Bytes */
bool cbor_decode_bytes(cbor_t* parser, const uint8_t** out, size_t* len) {
  size_t   saved = parser->pos;
  CBOR_e   major;
  uint64_t value;
  if(!cbor_read_header(parser, &major, &value)) return false;
  if(major != CBOR_BYTE) {
    parser->pos = saved;
    return false;
  }
  if(value == 31) {
    parser->pos = saved;
    return false;
  }
  if(parser->pos + value > parser->size) {
    parser->pos = saved;
    return false;
  }
  *out = parser->data + parser->pos;
  *len = (size_t) value;
  parser->pos += value;
  return true;
}

/* Парсинг начала массива */
bool cbor_decode_array_start(cbor_t* parser, size_t* count) {
  CBOR_e   major;
  uint64_t value;
  if(!cbor_read_header(parser, &major, &value)) return false;
  if(major != CBOR_ARRAY) return false;
  if(value == 31) {
    *count = 0;
    return true;
  }
  *count = (size_t) value;
  return true;
}

/* Парсинг начала map */
bool cbor_decode_map_start(cbor_t* parser, size_t* count) {
  CBOR_e   major;
  uint64_t value;
  if(!cbor_read_header(parser, &major, &value)) return false;
  if(major != CBOR_MAP) return false;
  if(value == 31) {
    *count = 0;
    return true;
  }
  *count = (size_t) value;
  return true;
}


/* ********************************************************** */
/* ********************************************************** */
/* Работа с JSON */
static JSON* parse_value(cbor_t* parser);

/* ********************************************************** */
/* Вспомогательная функция для декодирования массива байн в Base64 (если CBOR поддерживает байтовый массив для Base64) */
static JSON* bytes_to_json(const uint8_t* data, size_t len) {
  if(len == 0) return JSON_CreateString("");
  size_t b64_len = ((len + 2) / 3) * 4 + 1;
  char*  b64     = malloc(b64_len);
  if(!b64) return NULL;
  size_t out_len;
  if(mbedtls_base64_encode((uint8_t*) b64, b64_len, &out_len, data, len) != 0) {
    free(b64);
    return NULL;
  }
  JSON* result = JSON_CreateString(b64);
  free(b64);
  return result;
}

static JSON* parse_value(cbor_t* parser) {
  if(parser->depth > CBOR_MAX_DEPTH) return NULL;
  if(parser->pos >= parser->size) return NULL;
  size_t  saved_offset = parser->pos;
  uint8_t first        = parser->data[parser->pos];
  CBOR_e  type         = (CBOR_e) (first >> 5);
  uint8_t additional   = first & CBOR_ADDITIONAL_MASK;
  parser->depth++;
  JSON* result = NULL;
  switch(type) {
    case CBOR_INT: {
      parser->pos++;
      uint64_t val = additional;
      if(additional >= CBOR_NUM_BYTE && additional <= CBOR_DOUBLE) {
        size_t bytes = 1 << (additional - CBOR_NUM_BYTE);
        val          = 0;
        for(size_t i = 0; i < bytes; i++) { val = (val << 8) | parser->data[parser->pos++]; }
      } else if(additional > CBOR_DOUBLE) {
        parser->depth--;
        return NULL;
      }
      result = JSON_CreateNumber((double) val);
      break;
    }
    case CBOR_NEG: {
      parser->pos++;
      uint64_t val = additional;
      if(additional >= CBOR_NUM_BYTE && additional <= CBOR_DOUBLE) {
        size_t bytes = 1 << (additional - CBOR_NUM_BYTE);
        val          = 0;
        for(size_t i = 0; i < bytes; i++) { val = (val << 8) | parser->data[parser->pos++]; }
      } else if(additional > CBOR_DOUBLE) {
        parser->depth--;
        return NULL;
      }
      result = JSON_CreateNumber(-(double) val - 1.0);
      break;
    }
    case CBOR_BYTE: {
      parser->pos++;
      if(additional == 31) {
        size_t total_len = 0;
        size_t start_pos = parser->pos;

        /* Первый проход - вычисление длины */
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == CBOR_BREAK) {
            parser->pos++;
            break;
          }
          uint8_t chunk_first = parser->data[parser->pos];
          if(((chunk_first >> 5) & 0x07) != CBOR_BYTE) {
            parser->depth--;
            parser->pos = saved_offset;
            return NULL;
          }
          uint8_t chunk_add = chunk_first & CBOR_ADDITIONAL_MASK;
          parser->pos++;
          size_t chunk_len = 0;
          if(chunk_add <= CBOR_UNDEF) chunk_len = chunk_add;
          else if(chunk_add >= CBOR_NUM_BYTE && chunk_add <= CBOR_DOUBLE) {
            size_t bytes = 1 << (chunk_add - CBOR_NUM_BYTE);
            for(size_t i = 0; i < bytes; i++) { chunk_len = (chunk_len << 8) | parser->data[parser->pos++]; }
          }
          total_len += chunk_len;
          parser->pos += chunk_len;
        }

        /* Второй проход - копирование данных */
        uint8_t* data = malloc(total_len);
        if(!data) {
          parser->depth--;
          parser->pos = saved_offset;
          return NULL;
        }
        parser->pos = start_pos;
        size_t pos  = 0;
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == CBOR_BREAK) {
            parser->pos++;
            break;
          }
          uint8_t chunk_first = parser->data[parser->pos];
          uint8_t chunk_add   = chunk_first & CBOR_ADDITIONAL_MASK;
          parser->pos++;
          size_t chunk_len = 0;
          if(chunk_add <= CBOR_UNDEF) chunk_len = chunk_add;
          else if(chunk_add >= CBOR_NUM_BYTE && chunk_add <= CBOR_DOUBLE) {
            size_t bytes = 1 << (chunk_add - CBOR_NUM_BYTE);
            for(size_t i = 0; i < bytes; i++) { chunk_len = (chunk_len << 8) | parser->data[parser->pos++]; }
          }
          memcpy(data + pos, parser->data + parser->pos, chunk_len);
          pos += chunk_len;
          parser->pos += chunk_len;
        }
        result = bytes_to_json(data, total_len);
        free(data);
      } else {
        size_t len = additional;
        if(additional >= CBOR_NUM_BYTE && additional <= CBOR_DOUBLE) {
          size_t bytes = 1 << (additional - CBOR_NUM_BYTE);
          len          = 0;
          for(size_t i = 0; i < bytes; i++) { len = (len << 8) | parser->data[parser->pos++]; }
        }
        if(parser->pos + len > parser->size) {
          parser->depth--;
          parser->pos = saved_offset;
          return NULL;
        }
        result = bytes_to_json(parser->data + parser->pos, len);
        parser->pos += len;
      }
      break;
    }
    case CBOR_UTF8: {
      parser->pos++;
      if(additional == 31) {
        size_t total_len = 0;
        size_t start_pos = parser->pos;

        /* Первый проход - вычисление длины */
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == CBOR_BREAK) {
            parser->pos++;
            break;
          }
          uint8_t chunk_first = parser->data[parser->pos];
          if(((chunk_first >> 5) & 0x07) != CBOR_UTF8) {
            parser->depth--;
            parser->pos = saved_offset;
            return NULL;
          }
          uint8_t chunk_add = chunk_first & CBOR_ADDITIONAL_MASK;
          parser->pos++;
          size_t chunk_len = 0;
          if(chunk_add <= CBOR_UNDEF) chunk_len = chunk_add;
          else if(chunk_add >= CBOR_UNDEF && chunk_add <= CBOR_DOUBLE) {
            size_t bytes = 1 << (chunk_add - 24);
            for(size_t i = 0; i < bytes; i++) { chunk_len = (chunk_len << 8) | parser->data[parser->pos++]; }
          }
          total_len += chunk_len;
          parser->pos += chunk_len;
        }

        /* Второй проход - копирование данных */
        char* str = malloc(total_len + 1);
        if(!str) {
          parser->depth--;
          parser->pos = saved_offset;
          return NULL;
        }
        parser->pos = start_pos;
        size_t pos  = 0;
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == CBOR_BREAK) {
            parser->pos++;
            break;
          }
          uint8_t chunk_first = parser->data[parser->pos];
          uint8_t chunk_add   = chunk_first & CBOR_ADDITIONAL_MASK;
          parser->pos++;
          size_t chunk_len = 0;
          if(chunk_add <= CBOR_UNDEF) chunk_len = chunk_add;
          else if(chunk_add >= CBOR_NUM_BYTE && chunk_add <= CBOR_DOUBLE) {
            size_t bytes = 1 << (chunk_add - CBOR_NUM_BYTE);
            for(size_t i = 0; i < bytes; i++) { chunk_len = (chunk_len << 8) | parser->data[parser->pos++]; }
          }
          memcpy(str + pos, parser->data + parser->pos, chunk_len);
          pos += chunk_len;
          parser->pos += chunk_len;
        }
        str[total_len] = '\0';
        result         = JSON_CreateString(str);
        free(str);
      } else {
        size_t len = additional;
        if(additional >= CBOR_NUM_BYTE && additional <= CBOR_DOUBLE) {
          size_t bytes = 1 << (additional - CBOR_NUM_BYTE);
          len          = 0;
          for(size_t i = 0; i < bytes; i++) { len = (len << 8) | parser->data[parser->pos++]; }
        }
        if(parser->pos + len > parser->size) {
          parser->depth--;
          parser->pos = saved_offset;
          return NULL;
        }
        char* str = malloc(len + 1);
        if(!str) {
          parser->depth--;
          parser->pos = saved_offset;
          return NULL;
        }
        memcpy(str, parser->data + parser->pos, len);
        str[len] = '\0';
        result   = JSON_CreateString(str);
        free(str);
        parser->pos += len;
      }
      break;
    }
    case CBOR_ARRAY: {
      parser->pos++;
      uint64_t count = additional;
      if(additional >= CBOR_NUM_BYTE && additional <= CBOR_DOUBLE) {
        size_t bytes = 1 << (additional - CBOR_NUM_BYTE);
        count        = 0;
        for(size_t i = 0; i < bytes; i++) { count = (count << 8) | parser->data[parser->pos++]; }
      }
      result = JSON_CreateArray();
      if(!result) {
        parser->pos = saved_offset;
        parser->depth--;
        return NULL;
      }
      if(additional == 31) {
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == CBOR_BREAK) {
            parser->pos++;
            break;
          }
          JSON* elem = parse_value(parser);
          if(!elem) {
            JSON_Delete(result);
            parser->pos = saved_offset;
            parser->depth--;
            return NULL;
          }
          JSON_AddItemToArray(result, elem);
        }
      } else {
        for(uint64_t i = 0; i < count; i++) {
          JSON* elem = parse_value(parser);
          if(!elem) {
            JSON_Delete(result);
            parser->pos = saved_offset;
            parser->depth--;
            return NULL;
          }
          JSON_AddItemToArray(result, elem);
        }
      }
      break;
    }
    case CBOR_MAP: {
      parser->pos++;
      uint64_t count = additional;
      if(additional >= CBOR_NUM_BYTE && additional <= CBOR_DOUBLE) {
        size_t bytes = 1 << (additional - CBOR_NUM_BYTE);
        count        = 0;
        for(size_t i = 0; i < bytes; i++) { count = (count << 8) | parser->data[parser->pos++]; }
      }
      result = JSON_CreateObject();
      if(!result) {
        parser->pos = saved_offset;
        parser->depth--;
        return NULL;
      }
      if(additional == 31) {
        while(parser->pos < parser->size) {
          if(parser->data[parser->pos] == CBOR_BREAK) {
            parser->pos++;
            break;
          }
          JSON* key = parse_value(parser);
          if(!key || !JSON_IsType(key, JSON_CHECK_STRING)) {
            if(key) JSON_Delete(key);
            JSON_Delete(result);
            parser->pos = saved_offset;
            parser->depth--;
            return NULL;
          }
          JSON* value = parse_value(parser);
          if(value) { JSON_AddItemToObject(result, key->value_str, value); }
          JSON_Delete(key);
        }
      } else {
        for(uint64_t i = 0; i < count; i++) {
          JSON* key = parse_value(parser);
          if(!key || !JSON_IsType(key, JSON_CHECK_STRING)) {
            if(key) JSON_Delete(key);
            JSON_Delete(result);
            parser->pos = saved_offset;
            parser->depth--;
            return NULL;
          }
          JSON* value = parse_value(parser);
          if(value) { JSON_AddItemToObject(result, key->value_str, value); }
          JSON_Delete(key);
        }
      }
      break;
    }
    case CBOR_TAG: {
      parser->pos++;
      uint64_t tag = additional;
      if(additional >= CBOR_NUM_BYTE && additional <= CBOR_DOUBLE) {
        size_t bytes = 1 << (additional - CBOR_NUM_BYTE);
        tag          = 0;
        for(size_t i = 0; i < bytes; i++) { tag = (tag << 8) | parser->data[parser->pos++]; }
      }
      /* Игнорируем тег, парсим следующее значение */
      result = parse_value(parser);
      if(!result) { parser->pos = saved_offset; }
      break;
    }
    case CBOR_SIMPLE: {
      parser->pos++;
      result = NULL;
      if(additional <= CBOR_UNDEF) {
        if(additional == CBOR_FALSE) result = JSON_CreateBool(false);
        else if(additional == CBOR_TRUE) result = JSON_CreateBool(true);
        else if(additional == CBOR_NULL) result = JSON_CreateNull();
        else result = JSON_CreateNull();
      } else if(additional == CBOR_FLOAT_HALF) {
        if(parser->pos + 2 > parser->size) {
          parser->pos = saved_offset;
          parser->depth--;
          return NULL;
        }
        uint16_t bits;
        memcpy(&bits, parser->data + parser->pos, 2);
        bits = be16toh(bits);
        parser->pos += 2;
        uint16_t sign = (bits >> 15) & 0x1;
        uint16_t exp  = (bits >> 10) & 0x1F;
        uint16_t mant = bits & 0x3FF;
        if(exp == 0) result = JSON_CreateNumber(ldexp((double) mant, -24) * (sign ? -1.0 : 1.0));
        else if(exp == 31) result = JSON_CreateNumber(mant ? NAN : (sign ? -INFINITY : INFINITY));
        else result = JSON_CreateNumber(ldexp((double) (mant | 0x400), exp - 25) * (sign ? -1.0 : 1.0));

      } else if(additional == 26) {
        if(parser->pos + 4 > parser->size) {
          parser->pos = saved_offset;
          parser->depth--;
          return NULL;
        }
        uint32_t bits;
        memcpy(&bits, parser->data + parser->pos, 4);
        bits = be32toh(bits);
        parser->pos += 4;
        float f;
        memcpy(&f, &bits, sizeof(f));
        result = JSON_CreateNumber((double) f);
      } else if(additional == 27) {
        if(parser->pos + 8 > parser->size) {
          parser->pos = saved_offset;
          parser->depth--;
          return NULL;
        }
        uint64_t bits;
        memcpy(&bits, parser->data + parser->pos, 8);
        bits = be64toh(bits);
        parser->pos += 8;

        double d;
        memcpy(&d, &bits, sizeof(d));
        result = JSON_CreateNumber(d);
      } else {
        parser->depth--;
        parser->pos = saved_offset;
        return NULL;
      }
      break;
    }
    default:
      parser->depth--;
      parser->pos = saved_offset;
      return NULL;
  }
  parser->depth--;
  return result;
}

/* ********************************************************** */
JSON* CBOR_to_JSON(uint8_t* cbore_data, size_t len) {
  if(!cbore_data || len == 0 || len > 8192) {
    SC_LOG_W("CBOR_to_JSON", "Invalid arguments");
    return NULL;
  }
  cbor_t parser = {
      .data  = cbore_data,
      .size  = len,
      .pos   = 0,
      .depth = 0,
  };
  JSON* result = parse_value(&parser);
  if(!result) {
    SC_LOG_E("CBOR_to_JSON", "CBOR Parsing Failed");
    return NULL;
  }
  if(parser.pos != len) {
    JSON_Delete(result);
    SC_LOG_E("CBOR_to_JSON", "Incomplete CBOR Parsing");
    return NULL;
  }

  return result;
}



/* ********************************************************** */
/* Декодируем CBOR в JSON */
void test_cbor2json(uint8_t* cbor_data, size_t cbor_len) {
  if(!cbor_data || cbor_len == 0) return SC_LOG_W("CBOR => JSON", "Invalid Input Data");
  SC_LOG_I("CBOR => JSON", "CBOR => JSON");
  SC_LOG_I("CBOR => JSON", "CBOR Len: %zu", cbor_len);
  JSON* root = CBOR_to_JSON(cbor_data, cbor_len);
  if(!root) return SC_LOG_W("CBOR => JSON", "Failed Rebuild JSON");
  char* root_str = JSON_Print(root);
  if(root_str) {
    SC_LOG_I("CBOR => JSON", "%s", root_str);
    free(root_str);
  } else SC_LOG_W("CBOR => JSON", "Failed Print JSON");
  JSON_Delete(root);
}
