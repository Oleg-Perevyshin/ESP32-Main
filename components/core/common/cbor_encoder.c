/* components/utilities/cbor_mini/cbor_encoder.c | RFC 8949 */
#include <endian.h>
#include <math.h>
#include <mbedtls/base64.h>

#include "cbor_mini.h"
#include "common.h"
#include "system_console.h"

/* ********************************************************** */
/* Прототипы статических функций */
static uint8_t CBOR_Write(uint8_t* out, CBOR_e type, uint64_t number);

/* ********************************************************** */
/* Интерфейс для сборки командных пакетов */
void cbor_encoder_init(cbor_t* enc, uint8_t* buffer, size_t size) {
  enc->data = buffer;
  enc->size = size;
  enc->pos  = 0;
}

static bool ensure_space(cbor_t* enc, size_t needed) {
  if(enc->pos + needed > enc->size) {
    SC_LOG_E("cbor_encoder", "Buffer Overflow: Need %d, Have %d", needed, enc->size - enc->pos);
    return false;
  }
  return true;
}

bool cbor_encode_map_start(cbor_t* enc, size_t count) {
  uint8_t header[9];
  uint8_t len = CBOR_Write(header, CBOR_MAP, count);
  if(!ensure_space(enc, len)) return false;
  memcpy(enc->data + enc->pos, header, len);
  enc->pos += len;
  return true;
}

bool cbor_encode_array_start(cbor_t* enc, size_t count) {
  uint8_t header[9];
  uint8_t len = CBOR_Write(header, CBOR_ARRAY, count);
  if(!ensure_space(enc, len)) return false;
  memcpy(enc->data + enc->pos, header, len);
  enc->pos += len;
  return true;
}

bool cbor_encode_null(cbor_t* enc) {
  uint8_t header[9];
  uint8_t len = CBOR_Write(header, CBOR_NULL, 0);
  if(!ensure_space(enc, len)) return false;
  memcpy(enc->data + enc->pos, header, len);
  enc->pos += len;
  return true;
}

bool cbor_encode_bool(cbor_t* enc, bool value) {
  uint8_t header[9];
  uint8_t len = CBOR_Write(header, value ? CBOR_TRUE : CBOR_FALSE, 0);
  if(!ensure_space(enc, len)) return false;
  memcpy(enc->data + enc->pos, header, len);
  enc->pos += len;
  return true;
}

bool cbor_encode_uint(cbor_t* enc, uint64_t value) {
  uint8_t header[9];
  uint8_t len = CBOR_Write(header, CBOR_INT, value);
  if(!ensure_space(enc, len)) return false;
  memcpy(enc->data + enc->pos, header, len);
  enc->pos += len;
  return true;
}

bool cbor_encode_int(cbor_t* enc, int64_t value) {
  if(value >= 0) {
    return cbor_encode_uint(enc, (uint64_t) value);
  } else {
    uint8_t header[9];
    uint8_t len = CBOR_Write(header, CBOR_NEG, (uint64_t) (-value - 1));
    if(!ensure_space(enc, len)) return false;
    memcpy(enc->data + enc->pos, header, len);
    enc->pos += len;
    return true;
  }
}

bool cbor_encode_float(cbor_t* enc, float value) {
  if(!ensure_space(enc, 5)) return false;
  uint8_t* buf = enc->data + enc->pos;
  buf[0]       = (CBOR_SIMPLE << 5) | 26;
  uint32_t f_bits;
  memcpy(&f_bits, &value, 4);
  uint32_t be_val = htobe32(f_bits);
  memcpy(buf + 1, &be_val, 4);
  enc->pos += 5;
  return true;
}

bool cbor_encode_double(cbor_t* enc, double value) {
  if(!ensure_space(enc, 9)) return false;
  uint8_t* buf = enc->data + enc->pos;
  buf[0]       = (CBOR_SIMPLE << 5) | 27;
  uint64_t d_bits;
  memcpy(&d_bits, &value, 8);
  uint64_t be_val = htobe64(d_bits);
  memcpy(buf + 1, &be_val, 8);
  enc->pos += 9;
  return true;
}

bool cbor_encode_string(cbor_t* enc, const char* str) {
  if(!str) return false;
  size_t  len = strlen(str);
  uint8_t header[9];
  uint8_t hlen = CBOR_Write(header, CBOR_UTF8, len);
  if(!ensure_space(enc, hlen + len)) return false;
  memcpy(enc->data + enc->pos, header, hlen);
  enc->pos += hlen;
  memcpy(enc->data + enc->pos, str, len);
  enc->pos += len;
  return true;
}

bool cbor_encode_bytes(cbor_t* enc, const uint8_t* data, size_t len) {
  if(!data && len > 0) return false;
  uint8_t header[9];
  uint8_t hlen = CBOR_Write(header, CBOR_BYTE, len);
  if(!ensure_space(enc, hlen + len)) return false;
  memcpy(enc->data + enc->pos, header, hlen);
  enc->pos += hlen;
  if(len > 0) {
    memcpy(enc->data + enc->pos, data, len);
    enc->pos += len;
  }
  return true;
}

size_t cbor_encoder_get_size(cbor_t* enc) { return enc->pos; }

/* ********************************************************** */
/* Прототипы статических функций */
static bool     append_to_buffer(uint8_t** pptr, uint8_t* buffer_end, const uint8_t* data, size_t len);
static bool     calculate_cbor_size(const JSON* json, size_t* size);
static bool     write_cbor_to_buffer(const JSON* json, uint8_t** pptr, uint8_t* buffer_end);
static uint8_t* base64_decode_buffer(const char* src, size_t src_len, size_t* out_len);
/* ********************************************************** */
/* Запись заголовка CBOR */
static uint8_t CBOR_Write(uint8_t* out, CBOR_e type, uint64_t number) {
  if(type >= CBOR_ERR) return 0;
  static const struct {
    uint8_t major;
    uint8_t simple;
  } type_map[] = {
      [CBOR_INT] = {0, 0},    [CBOR_NEG] = {1, 0},      [CBOR_BYTE] = {2, 0},        [CBOR_UTF8] = {3, 0},      [CBOR_ARRAY] = {4, 0},
      [CBOR_MAP] = {5, 0},    [CBOR_TAG] = {6, 0},      [CBOR_DATETIME] = {6, 0},    [CBOR_EPOCH] = {6, 0},     [CBOR_BIGNUM] = {6, 0},
      [CBOR_BIGNEG] = {6, 0}, [CBOR_FRACTION] = {6, 0}, [CBOR_BIGFLOAT] = {6, 0},    [CBOR_BASE64URL] = {6, 0}, [CBOR_BASE64] = {6, 0},
      [CBOR_HEX] = {6, 0},    [CBOR_DATA] = {6, 0},     [CBOR_SIMPLE] = {7, 0},      [CBOR_FALSE] = {7, 20},    [CBOR_TRUE] = {7, 21},
      [CBOR_NULL] = {7, 22},  [CBOR_UNDEF] = {7, 23},   [CBOR_FLOAT_HALF] = {7, 25}, [CBOR_FLOAT] = {7, 26},    [CBOR_DOUBLE] = {7, 27},
  };
  if(type >= sizeof(type_map) / sizeof(type_map[0])) return 0;
  uint8_t  major      = type_map[type].major;
  uint64_t value      = type_map[type].simple ? type_map[type].simple : number;
  uint8_t  size       = 1;
  uint8_t  additional = 0;
  if(value <= 23) additional = value;
  else if(value <= UINT8_MAX) {
    additional = 24;
    size       = 2;
  } else if(value <= UINT16_MAX) {
    additional = 25;
    size       = 3;
  } else if(value <= UINT32_MAX) {
    additional = 26;
    size       = 5;
  } else {
    additional = 27;
    size       = 9;
  }
  if(!out) return size;
  out[0] = (major << 5) | additional;
  if(size > 1) {
    if(size == 2) out[1] = (uint8_t) value;
    else if(size == 3) {
      uint16_t be_val = htobe16((uint16_t) value);
      memcpy(out + 1, &be_val, 2);
    } else if(size == 5) {
      uint32_t be_val = htobe32((uint32_t) value);
      memcpy(out + 1, &be_val, 4);
    } else {
      uint64_t be_val = htobe64(value);
      memcpy(out + 1, &be_val, 8);
    }
  }
  return size;
}

/* Вспомогательная функция для добавления данных в буфер */
static bool append_to_buffer(uint8_t** pptr, uint8_t* buffer_end, const uint8_t* data, size_t len) {
  if(*pptr + len > buffer_end) {
    SC_LOG_E("append_to_buffer", "Buffer Overflow, ptr: %p, end: %p, len: %d, remaining: %d", *pptr, buffer_end, len, buffer_end - *pptr);
    return false;
  }
  memcpy(*pptr, data, len);
  *pptr += len;
  return true;
}

/* Вспомогательная функция для декодирования Base64 */
static uint8_t* base64_decode_buffer(const char* src, size_t src_len, size_t* out_len) {
  if(!src || !src_len || !out_len) return NULL;
  size_t   max_len = src_len;
  uint8_t* buffer  = malloc(max_len);
  if(!buffer) return NULL;
  int ret = mbedtls_base64_decode(buffer, max_len, out_len, (const unsigned char*) src, src_len);
  if(ret != 0) {
    free(buffer);
    return NULL;
  }
  return buffer;
}

/* Рекурсивное вычисление размера CBOR */
static bool calculate_cbor_size(const JSON* json, size_t* size) {
  if(!json || !size) return false;
  switch(json->type) {
    case JSON_False: *size += CBOR_Write(NULL, CBOR_FALSE, 0); break;
    case JSON_True: *size += CBOR_Write(NULL, CBOR_TRUE, 0); break;
    case JSON_NULL: *size += CBOR_Write(NULL, CBOR_NULL, 0); break;
    case JSON_Number: {
      const double num = json->value_num;
      if(isnan(num) || isinf(num)) {
        *size += CBOR_Write(NULL, CBOR_NULL, 0);
        break;
      }
      double intpart;
      if(modf(num, &intpart) == 0.0 && num <= MAX_SAFE_INTEGER && num >= MIN_SAFE_INTEGER) {
        if(num >= 0) *size += CBOR_Write(NULL, CBOR_INT, (uint64_t) num);
        else *size += CBOR_Write(NULL, CBOR_NEG, (uint64_t) (-num - 1));
      } else {
        float f = (float) num;
        if((double) f == num) *size += 5; /* Float */
        else *size += 9;                  /* Double */
      }
      break;
    }
    case JSON_String: {
      if(!json->value_str) return false;
      size_t str_len   = strlen(json->value_str);
      bool   is_binary = false;
      if(json->key_name) {
        const char* key = json->key_name;
        if(strstr(key, "BIN") || strstr(key, "bin")) is_binary = true;
      }
      if(is_binary) {
        size_t   bin_len;
        uint8_t* bin_data = base64_decode_buffer(json->value_str, str_len, &bin_len);
        if(bin_data) {
          *size += CBOR_Write(NULL, CBOR_BYTE, bin_len);
          *size += bin_len;
          free(bin_data);
        } else {
          *size += CBOR_Write(NULL, CBOR_UTF8, str_len);
          *size += str_len;
        }
      } else {
        *size += CBOR_Write(NULL, CBOR_UTF8, str_len);
        *size += str_len;
      }
      break;
    }
    case JSON_Array: {
      int         count = 0;
      const JSON* item  = json->child;
      while(item) {
        count++;
        item = item->next;
      }
      *size += CBOR_Write(NULL, CBOR_ARRAY, count);
      item = json->child;
      while(item) {
        if(!calculate_cbor_size(item, size)) return false;
        item = item->next;
      }
      break;
    }
    case JSON_Object: {
      int         count = 0;
      const JSON* item  = json->child;
      while(item) {
        count++;
        item = item->next;
      }
      *size += CBOR_Write(NULL, CBOR_MAP, count);
      item = json->child;
      while(item) {
        if(item->key_name) {
          size_t key_len = strlen(item->key_name);
          *size += CBOR_Write(NULL, CBOR_UTF8, key_len);
          *size += key_len;
        }
        if(!calculate_cbor_size(item, size)) return false;
        item = item->next;
      }
      break;
    }
    default: SC_LOG_W("calculate_cbor_size", "Unknown JSON type: %d", json->type); return false;
  }
  return true;
}

/* Рекурсивная запись CBOR в буфер */
static bool write_cbor_to_buffer(const JSON* json, uint8_t** pptr, uint8_t* buffer_end) {
  if(!json || !pptr || !buffer_end) return false;
  uint8_t header[9];
  uint8_t header_len;
  switch(json->type) {
    case JSON_Object:
    case JSON_Array: {
      const JSON* item  = json->child;
      int         count = 0;
      while(item) {
        count++;
        item = item->next;
      }
      header_len = CBOR_Write(header, json->type == JSON_Object ? CBOR_MAP : CBOR_ARRAY, count);
      if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
      item = json->child;
      while(item) {
        if(json->type == JSON_Object && item->key_name) {
          size_t key_len = strlen(item->key_name);
          header_len     = CBOR_Write(header, CBOR_UTF8, key_len);
          if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
          if(!append_to_buffer(pptr, buffer_end, (const uint8_t*) item->key_name, key_len)) return false;
        }
        if(!write_cbor_to_buffer(item, pptr, buffer_end)) return false;
        if(*pptr > buffer_end) {
          SC_LOG_E("write", "Buffer Overflow After Value For '%s'", item->key_name ? item->key_name : "array item");
          return false;
        }
        item = item->next;
      }
      break;
    }
    case JSON_String: {
      if(!json->value_str) return false;
      size_t str_len   = strlen(json->value_str);
      bool   is_binary = false;
      if(json->key_name) {
        const char* key = json->key_name;
        if(strstr(key, "BIN") || strstr(key, "bin")) is_binary = true;
      }
      if(is_binary) {
        size_t   bin_len;
        uint8_t* bin_data = base64_decode_buffer(json->value_str, str_len, &bin_len);
        if(bin_data) {
          header_len = CBOR_Write(header, CBOR_BYTE, bin_len);
          if(!append_to_buffer(pptr, buffer_end, header, header_len)) {
            free(bin_data);
            return false;
          }
          if(!append_to_buffer(pptr, buffer_end, bin_data, bin_len)) {
            free(bin_data);
            return false;
          }
          free(bin_data);
        } else {
          header_len = CBOR_Write(header, CBOR_UTF8, str_len);
          if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
          if(!append_to_buffer(pptr, buffer_end, (const uint8_t*) json->value_str, str_len)) return false;
        }
      } else {
        header_len = CBOR_Write(header, CBOR_UTF8, str_len);
        if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
        if(!append_to_buffer(pptr, buffer_end, (const uint8_t*) json->value_str, str_len)) return false;
      }
      break;
    }
    case JSON_Number: {
      double num = json->value_num;
      double intpart;
      if(!isnan(num) && !isinf(num) && modf(num, &intpart) == 0.0) {
        if(num >= 0) header_len = CBOR_Write(header, CBOR_INT, (uint64_t) num);
        else header_len = CBOR_Write(header, CBOR_NEG, (uint64_t) (-num - 1));
      } else {
        float f = (float) num;
        if((double) f == num) {
          header[0] = (CBOR_SIMPLE << 5) | 26;
          uint32_t f_bits;
          memcpy(&f_bits, &f, 4);
          uint32_t be_val = htobe32(f_bits);
          memcpy(header + 1, &be_val, 4);
          header_len = 5;
        } else {
          union {
            double   d;
            uint64_t u;
          } conv;
          conv.d          = num;
          header[0]       = (CBOR_SIMPLE << 5) | 27;
          uint64_t be_val = htobe64(conv.u);
          memcpy(header + 1, &be_val, 8);
          header_len = 9;
        }
      }
      if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
      break;
    }
    case JSON_True: {
      header_len = CBOR_Write(header, CBOR_TRUE, 0);
      if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
      break;
    }
    case JSON_False: {
      header_len = CBOR_Write(header, CBOR_FALSE, 0);
      if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
      break;
    }
    case JSON_NULL: {
      header_len = CBOR_Write(header, CBOR_NULL, 0);
      if(!append_to_buffer(pptr, buffer_end, header, header_len)) return false;
      break;
    }
    default: SC_LOG_W("write_cbor_to_buffer", "Unknown JSON type: %d", json->type); return false;
  }
  return true;
}

/* ********************************************************** */
/* Преобразование JSON в CBOR */
uint8_t* JSON_to_CBOR(JSON* json, size_t* cbor_len) {
  /* Проверка входн */
  if(!json || !cbor_len) {
    SC_LOG_W("JSON_to_CBOR", "Invalid Args");
    return NULL;
  }

  /* Вычисляем необходимый размер */
  size_t needed_size = 0;
  if(!calculate_cbor_size(json, &needed_size)) {
    SC_LOG_W("JSON_to_CBOR", "Failed Calculate Size");
    return NULL;
  }

  /* Выделяем память */
  uint8_t* buffer = malloc(needed_size);
  if(!buffer) {
    SC_LOG_W("JSON_to_CBOR", "Failed Allocate Buffer");
    return NULL;
  }

  /* Записываем данные */
  uint8_t* ptr        = buffer;
  uint8_t* buffer_end = buffer + needed_size;
  if(!write_cbor_to_buffer(json, &ptr, buffer_end)) {
    SC_LOG_W("JSON_to_CBOR", "Failed Write Buffer");
    free(buffer);
    return NULL;
  }

  *cbor_len = ptr - buffer;
  if(*cbor_len != needed_size) {
    SC_LOG_W("JSON_to_CBOR", "Wrote %d Bytes, But Expected %d", *cbor_len, needed_size);
    free(buffer);
    return NULL;
  }

  return buffer;
}



/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
/* Раздел тестов */
/* { 32:[23, 123], 76:[56, 123, -123], 43:[14, 0.1, -0.04, 0.01]} */
size_t test_encode_poe_cbor(uint8_t* buffer, size_t buffer_size) {
  if(!buffer || buffer_size == 0) return 0;
  cbor_t enc;
  cbor_encoder_init(&enc, buffer, buffer_size);
  if(!cbor_encode_map_start(&enc, 6)) return 0;

  /* Первый элемент */
  if(!cbor_encode_uint(&enc, generate_random_int(1, 254))) return 0;
  if(!cbor_encode_array_start(&enc, 1)) return 0;
  if(!cbor_encode_int(&enc, generate_random_int(1, 4095))) return 0;

  /* Второй элемент */
  if(!cbor_encode_uint(&enc, generate_random_int(1, 254))) return 0;
  if(!cbor_encode_array_start(&enc, 2)) return 0;
  if(!cbor_encode_int(&enc, generate_random_int(1, 4095))) return 0;
  if(!cbor_encode_bool(&enc, generate_random_int(0, 1))) return 0;

  /* Третий элемент */
  if(!cbor_encode_uint(&enc, generate_random_int(1, 254))) return 0;
  if(!cbor_encode_array_start(&enc, 3)) return 0;
  if(!cbor_encode_int(&enc, generate_random_int(1, 4095))) return 0;
  if(!cbor_encode_bool(&enc, generate_random_int(0, 1))) return 0;
  if(!cbor_encode_float(&enc, generate_random_float(-0.999, 0.999))) return 0;

  /* Четвертый элемент */
  if(!cbor_encode_uint(&enc, generate_random_int(1, 254))) return 0;
  if(!cbor_encode_array_start(&enc, 4)) return 0;
  if(!cbor_encode_int(&enc, generate_random_int(1, 4095))) return 0;
  if(!cbor_encode_bool(&enc, generate_random_int(0, 1))) return 0;
  if(!cbor_encode_float(&enc, generate_random_float(-0.999, 0.999))) return 0;
  if(!cbor_encode_string(&enc, "Смешанная String ❤️")) return 0;

  /* Пятый элемент */
  if(!cbor_encode_uint(&enc, generate_random_int(1, 254))) return 0;
  if(!cbor_encode_array_start(&enc, 5)) return 0;
  if(!cbor_encode_int(&enc, generate_random_int(1, 4095))) return 0;
  if(!cbor_encode_bool(&enc, generate_random_int(0, 1))) return 0;
  if(!cbor_encode_float(&enc, generate_random_float(-0.999, 0.999))) return 0;
  if(!cbor_encode_string(&enc, "Hello CBOR 👍")) return 0;
  uint8_t bytes_1[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xCA, 0xFE};
  if(!cbor_encode_bytes(&enc, bytes_1, sizeof(bytes_1))) return 0;

  /* Шестой элемент */
  if(!cbor_encode_uint(&enc, generate_random_int(1, 254))) return 0;
  if(!cbor_encode_array_start(&enc, 6)) return 0;
  if(!cbor_encode_int(&enc, generate_random_int(1, 4095))) return 0;
  if(!cbor_encode_bool(&enc, generate_random_int(0, 1))) return 0;
  if(!cbor_encode_float(&enc, generate_random_float(-0.999, 0.999))) return 0;
  if(!cbor_encode_string(&enc, "Строка с цифрами 12345 🔥")) return 0;
  uint8_t bytes_2[] = {0x00, 0x01, 0x23, 0xFF, 0xCA, 0x00};
  if(!cbor_encode_bytes(&enc, bytes_2, sizeof(bytes_2))) return 0;
  if(!cbor_encode_null(&enc)) return 0;

  size_t encoded_len = cbor_encoder_get_size(&enc);
  if(encoded_len > 0) Print_HEX("test_encode_poe_cbor", buffer, encoded_len);
  return encoded_len;
}

/* Кодируем JSON в CBOR */
uint8_t* test_json2cbor(JSON* root, size_t* cbor_len) {
  size_t   len;
  uint8_t* cbor_data = JSON_to_CBOR(root, &len);
  if(!cbor_data) {
    SC_LOG_W("JSON => CBOR", "Failed Encode CBOR");
    return NULL;
  }
  *cbor_len = len;
  SC_LOG_I("JSON => CBOR", "CBOR Len: %d", *cbor_len);
  if(len > 0) Print_HEX("JSON => CBOR", cbor_data, len);
  return cbor_data;
}
