/* components/utilities/json_mini/json_mini.c */


#include "json_mini.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "system_console.h"

/* Глубину вложенности массивов/объектов и длина циклических ссылок */
#define JSON_NESTING_LIMIT                    16
#define JSON_CIRCULAR_LIMIT                   100

/* Максимальный размер JSON и строки */
#define JSON_MAX_BUFFER_SIZE                  8192

/* Максимальное целое число, которое можно точно представить в double (2^53) */
#define MAX_SAFE_INTEGER                      ((1LL << 53) - 1) /* 9007199254740991 */
#define MIN_SAFE_INTEGER                      (-(1LL << 53))    /* -9007199254740992 */

/* Проверка, остались ли данные для чтения заданного размера в буфере */
#define can_read(buffer, size)                ((buffer != NULL) && (((buffer)->offset + size) <= (buffer)->length))

/* Проверка доступности буфера по заданному индексу */
#define can_access_at_index(buffer, index)    ((buffer != NULL) && (((buffer)->offset + index) < (buffer)->length))
#define cannot_access_at_index(buffer, index) (!can_access_at_index(buffer, index))

/* Получить указатель на буфер в указанной позиции */
#define buffer_at_offset(buffer)              ((buffer)->content + (buffer)->offset)

/* ********************************************************** */
/* Внутренний конструктор */
static inline JSON* JSON_New_Item(void) {
  JSON* node = (JSON*) malloc(sizeof(JSON));
  if(node) {
    memset(node, 0, sizeof(JSON));
    node->next      = NULL;
    node->prev      = NULL;
    node->child     = NULL;
    node->key_name  = NULL;
    node->value_str = NULL;
    node->value_num = 0.0;
  }
  return node;
}

/* ********************************************************** */
typedef struct {
  unsigned char* buffer;
  size_t         length;
  size_t         offset;
  size_t         depth;
  bool           noalloc;
} print_buffer;

typedef struct {
  const unsigned char* content;
  size_t               length;
  size_t               offset;
  size_t               depth;
} parse_buffer;

/* ********************************************************** */
static unsigned char* ensure(print_buffer* const p, size_t needed);
static unsigned       parse_hex4(const unsigned char* const input);
static unsigned char  utf16_literal_to_utf8(const unsigned char* const input_pointer, const unsigned char* const input_end,
                                            unsigned char** output_pointer);
static bool           print_string_ptr(const unsigned char* const input, print_buffer* const output_buffer);
static parse_buffer*  buffer_skip_whitespace(parse_buffer* const buffer);
static bool           parse_value(JSON* const item, parse_buffer* const input_buffer);
static bool           print_value(const JSON* const item, print_buffer* const output_buffer);
static bool           print_number(const JSON* const item, print_buffer* const output_buffer);
static bool           print_array(const JSON* const item, print_buffer* const output_buffer);
static bool           print_object(const JSON* const item, print_buffer* const output_buffer);

static unsigned char* ensure(print_buffer* const p, size_t needed) {
  unsigned char* newbuffer = NULL;
  size_t         newsize   = 0;
  if((p == NULL) || (p->buffer == NULL)) {
    SC_LOG_E("ensure", "Invalid Buffer");
    return NULL;
  }
  if((p->length > 0) && (p->offset >= p->length)) {
    SC_LOG_E("ensure", "Offset Beyond Length: Offset: %zu, Len: %zu", p->offset, p->length);
    return NULL;
  }
  if(needed > (SIZE_MAX - p->offset - 1)) {
    SC_LOG_E("ensure", "Integer Overflow");
    return NULL;
  }
  needed += p->offset + 1;
  if(needed <= p->length) return p->buffer + p->offset;
  if(p->noalloc) {
    SC_LOG_E("ensure", "Noalloc And Out Of Space");
    return NULL;
  }
  if(needed > (SIZE_MAX / 2)) {
    if(needed <= SIZE_MAX) newsize = needed;
    else {
      SC_LOG_E("ensure", "New Size Overflow");
      return NULL;
    }
  } else newsize = needed * 2;
  if(needed > JSON_MAX_BUFFER_SIZE) {
    SC_LOG_E("ensure", "Buffer Too Large: %zu > %d", needed, JSON_MAX_BUFFER_SIZE);
    return NULL;
  }
  newbuffer = (unsigned char*) malloc(newsize);
  if(!newbuffer) {
    SC_LOG_E("ensure", "Failed Allocate %zu Bytes", newsize);
    free(p->buffer);
    p->buffer = NULL;
    p->length = 0;
    p->offset = 0;
    return NULL;
  }
  if(p->offset > 0) memcpy(newbuffer, p->buffer, p->offset);
  newbuffer[p->offset] = '\0';
  free(p->buffer);
  p->buffer = newbuffer;
  p->length = newsize;
  return p->buffer + p->offset;
}

static unsigned parse_hex4(const unsigned char* const input) {
  unsigned int h = 0;
  size_t       i = 0;
  for(i = 0; i < 4; i++) {
    if((input[i] >= '0') && (input[i] <= '9')) h += (unsigned int) input[i] - '0';
    else if((input[i] >= 'A') && (input[i] <= 'F')) h += (unsigned int) 10 + input[i] - 'A';
    else if((input[i] >= 'a') && (input[i] <= 'f')) h += (unsigned int) 10 + input[i] - 'a';
    else return 0;
    if(i < 3) h = h << 4;
  }
  return h;
}

static unsigned char utf16_literal_to_utf8(const unsigned char* const input_pointer, const unsigned char* const input_end,
                                           unsigned char** output_pointer) {
  long unsigned int    codepoint       = 0;
  unsigned int         first_code      = 0;
  const unsigned char* first_sequence  = input_pointer;
  unsigned char        utf8_length     = 0;
  unsigned char        utf8_position   = 0;
  unsigned char        sequence_length = 0;
  unsigned char        first_byte_mark = 0;
  if((input_end - first_sequence) < 6) goto fail;
  first_code = parse_hex4(first_sequence + 2);
  if(((first_code >= 0xDC00) && (first_code <= 0xDFFF))) goto fail;
  if((first_code >= 0xD800) && (first_code <= 0xDBFF)) {
    const unsigned char* second_sequence = first_sequence + 6;
    unsigned int         second_code     = 0;
    sequence_length                      = 12;
    if((input_end - second_sequence) < 6) goto fail;
    if((second_sequence[0] != '\\') || (second_sequence[1] != 'u')) goto fail;
    second_code = parse_hex4(second_sequence + 2);
    if((second_code < 0xDC00) || (second_code > 0xDFFF)) goto fail;
    codepoint = 0x10000 + (((first_code & 0x3FF) << 10) | (second_code & 0x3FF));
  } else {
    sequence_length = 6; /* \uXXXX */
    codepoint       = first_code;
  }
  if(codepoint < 0x80) utf8_length = 1;
  else if(codepoint < 0x800) {
    utf8_length     = 2;
    first_byte_mark = 0xC0;
  } else if(codepoint < 0x10000) {
    utf8_length     = 3;
    first_byte_mark = 0xE0;
  } else if(codepoint <= 0x10FFFF) {
    utf8_length     = 4;
    first_byte_mark = 0xF0;
  } else goto fail;
  for(utf8_position = (unsigned char) (utf8_length - 1); utf8_position > 0; utf8_position--) {
    (*output_pointer)[utf8_position] = (unsigned char) ((codepoint | 0x80) & 0xBF);
    codepoint >>= 6;
  }
  if(utf8_length > 1) (*output_pointer)[0] = (unsigned char) ((codepoint | first_byte_mark) & 0xFF);
  else (*output_pointer)[0] = (unsigned char) (codepoint & 0x7F);
  *output_pointer += utf8_length;
  return sequence_length;
fail:
  return 0;
}

static bool parse_string(JSON* const item, parse_buffer* const buffer) {
  const size_t   start_offset = buffer->offset;
  unsigned char* output       = NULL;
  if(buffer_at_offset(buffer)[0] != '\"') goto string_fail;
  const unsigned char* input_pointer = buffer_at_offset(buffer) + 1;
  const unsigned char* input_end     = input_pointer;
  size_t               skipped_bytes = 0;
  while(((size_t) (input_end - buffer->content) < buffer->length) && (*input_end != '\"')) {
    if(*input_end == '\\') {
      if((size_t) (input_end + 1 - buffer->content) >= buffer->length) goto string_fail;
      skipped_bytes++;
      input_end++;
    }
    input_end++;
  }
  if(((size_t) (input_end - buffer->content) >= buffer->length) || (*input_end != '\"')) { goto string_fail; }
  size_t allocation_length = (size_t) (input_end - buffer_at_offset(buffer)) - skipped_bytes;
  if(allocation_length > JSON_MAX_BUFFER_SIZE) goto string_fail;
  output = (unsigned char*) malloc(allocation_length + 1);
  if(!output) goto string_fail;
  unsigned char* output_pointer = output;
  input_pointer                 = buffer_at_offset(buffer) + 1;
  while(input_pointer < input_end) {
    if(*input_pointer != '\\') *output_pointer++ = *input_pointer++;
    else {
      unsigned char sequence_length = 2;
      if((input_end - input_pointer) < 1) { goto string_fail; }
      switch(input_pointer[1]) {
        case 'b': *output_pointer++ = '\b'; break;
        case 'f': *output_pointer++ = '\f'; break;
        case 'n': *output_pointer++ = '\n'; break;
        case 'r': *output_pointer++ = '\r'; break;
        case 't': *output_pointer++ = '\t'; break;
        case '\"':
        case '\\':
        case '/': *output_pointer++ = input_pointer[1]; break;
        case 'u':
          sequence_length = utf16_literal_to_utf8(input_pointer, input_end, &output_pointer);
          if(sequence_length == 0) { goto string_fail; }
          break;
        default: goto string_fail;
      }
      input_pointer += sequence_length;
    }
  }
  *output_pointer = '\0';
  item->type      = JSON_String;
  item->value_str = (char*) output;
  buffer->offset  = (size_t) (input_end - buffer->content) + 1;
  return true;
string_fail:
  buffer->offset = start_offset;
  if(output) { free(output); }
  return false;
}

static bool print_string_ptr(const unsigned char* const input, print_buffer* const output_buffer) {
  if(!output_buffer || !output_buffer->buffer) {
    SC_LOG_E("print_string_ptr", "Invalid Output Buffer");
    return false;
  }
  if(!input || !*input) {
    unsigned char* output = ensure(output_buffer, 3);
    if(!output) {
      SC_LOG_E("print_string_ptr", "Failed Allocate For Empty String");
      return false;
    }
    output[0] = '"';
    output[1] = '"';
    output[2] = '\0';
    output_buffer->offset += 2;
    return true;
  }
  size_t               needed = 2;
  const unsigned char* p      = input;
  while(*p) {
    unsigned char c = *p;
    if(c == '\"' || c == '\\' || c == '/') needed += 2;
    else if(c == '\b' || c == '\f' || c == '\n' || c == '\r' || c == '\t') needed += 2;
    else if(c < 32) needed += 6;
    else if(c < 0x80) needed += 1;
    else {
      int utf8_len = 1;
      if((c & 0xE0) == 0xC0) utf8_len = 2;
      else if((c & 0xF0) == 0xE0) utf8_len = 3;
      else if((c & 0xF8) == 0xF0) utf8_len = 4;
      needed += utf8_len;
      p += utf8_len - 1;
    }
    p++;
  }
  unsigned char* output = ensure(output_buffer, needed);
  if(!output) {
    SC_LOG_E("print_string_ptr", "Failed Allocate %zu Bytes", needed);
    return false;
  }
  unsigned char* out = output;
  *out++             = '"';
  p                  = input;
  while(*p) {
    if((size_t) (out - output_buffer->buffer) >= output_buffer->length) {
      SC_LOG_E("print_string_ptr", "Buffer Overflow Detected");
      return false;
    }
    unsigned char c = *p;
    switch(c) {
      case '\"':
        *out++ = '\\';
        *out++ = '\"';
        break;
      case '\\':
        *out++ = '\\';
        *out++ = '\\';
        break;
      case '/':
        *out++ = '\\';
        *out++ = '/';
        break;
      case '\b':
        *out++ = '\\';
        *out++ = 'b';
        break;
      case '\f':
        *out++ = '\\';
        *out++ = 'f';
        break;
      case '\n':
        *out++ = '\\';
        *out++ = 'n';
        break;
      case '\r':
        *out++ = '\\';
        *out++ = 'r';
        break;
      case '\t':
        *out++ = '\\';
        *out++ = 't';
        break;
      default:
        if(c < 32) {
          int written = snprintf((char*) out, 7, "\\u%04x", c);
          out += written;
        } else if(c < 0x80) *out++ = c;
        else {
          int utf8_len = 1;
          if((c & 0xE0) == 0xC0) utf8_len = 2;
          else if((c & 0xF0) == 0xE0) utf8_len = 3;
          else if((c & 0xF8) == 0xF0) utf8_len = 4;
          for(int i = 0; i < utf8_len; i++) { *out++ = p[i]; }
          p += utf8_len - 1;
        }
        break;
    }
    p++;
  }
  *out++         = '"';
  *out           = '\0';
  size_t written = out - output;
  output_buffer->offset += written;
  return true;
}

static parse_buffer* buffer_skip_whitespace(parse_buffer* const buffer) {
  if((buffer == NULL) || (buffer->content == NULL)) return NULL;
  if(cannot_access_at_index(buffer, 0)) return buffer;
  while(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] <= 32)) buffer->offset++;
  if(buffer->offset == buffer->length) buffer->offset--;
  return buffer;
}

static bool parse_value(JSON* const item, parse_buffer* const buffer) {
  if((buffer == NULL) || (buffer->content == NULL)) return false;
  if(can_read(buffer, 4) && (strncmp((const char*) buffer_at_offset(buffer), "null", 4) == 0)) {
    item->type = JSON_NULL;
    buffer->offset += 4;
    return true;
  }
  if(can_read(buffer, 5) && (strncmp((const char*) buffer_at_offset(buffer), "false", 5) == 0)) {
    item->type = JSON_False;
    buffer->offset += 5;
    return true;
  }
  if(can_read(buffer, 4) && (strncmp((const char*) buffer_at_offset(buffer), "true", 4) == 0)) {
    item->type      = JSON_True;
    item->value_num = 1;
    buffer->offset += 4;
    return true;
  }
  if(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] == '\"')) return parse_string(item, buffer);
  if(can_access_at_index(buffer, 0) &&
     ((buffer_at_offset(buffer)[0] == '-') || ((buffer_at_offset(buffer)[0] >= '0') && (buffer_at_offset(buffer)[0] <= '9')))) {
    char   number_buffer[64]; /* Увеличил буфер */
    size_t max_len = sizeof(number_buffer) - 1;
    size_t i       = 0;
    for(i = 0; i < max_len && can_access_at_index(buffer, i); i++) {
      char c = buffer_at_offset(buffer)[i];
      if((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') number_buffer[i] = c;
      else break;
    }
    if(i == 0) return false;
    if(i >= max_len && can_access_at_index(buffer, i)) return false;
    number_buffer[i] = '\0';
    char*  after_end = NULL;
    double number    = strtod(number_buffer, &after_end);
    if(after_end == number_buffer) return false;
    item->type      = JSON_Number;
    item->value_num = number;
    buffer->offset += i;
    return true;
  }
  if(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] == '[')) {
    JSON* head         = NULL;
    JSON* current_item = NULL;
    if(buffer->depth >= JSON_NESTING_LIMIT) return false;
    buffer->depth++;
    if(buffer_at_offset(buffer)[0] != '[') goto array_fail;
    buffer->offset++;
    buffer_skip_whitespace(buffer);
    if(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] == ']')) goto array_success;
    if(cannot_access_at_index(buffer, 0)) {
      buffer->offset--;
      goto array_fail;
    }
    buffer->offset--;
    do {
      JSON* new_item = JSON_New_Item();
      if(new_item == NULL) goto array_fail;
      if(head == NULL) current_item = head = new_item;
      else {
        current_item->next = new_item;
        new_item->prev     = current_item;
        current_item       = new_item;
      }
      buffer->offset++;
      buffer_skip_whitespace(buffer);
      if(!parse_value(current_item, buffer)) goto array_fail;
      buffer_skip_whitespace(buffer);
    } while(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] == ','));
    if(cannot_access_at_index(buffer, 0) || buffer_at_offset(buffer)[0] != ']') goto array_fail;
  array_success:
    buffer->depth--;
    if(head != NULL) head->prev = current_item;
    item->type  = JSON_Array;
    item->child = head;
    buffer->offset++;
    return true;
  array_fail:
    if(head != NULL) JSON_Delete(head);
    return false;
  }
  if(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] == '{')) {
    JSON* head         = NULL;
    JSON* current_item = NULL;
    if(buffer->depth >= JSON_NESTING_LIMIT) return false;
    buffer->depth++;
    if(cannot_access_at_index(buffer, 0) || (buffer_at_offset(buffer)[0] != '{')) goto object_fail;
    buffer->offset++;
    buffer_skip_whitespace(buffer);
    if(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] == '}')) goto object_success;
    if(cannot_access_at_index(buffer, 0)) {
      buffer->offset--;
      goto object_fail;
    }
    buffer->offset--;
    do {
      JSON* new_item = JSON_New_Item();
      if(new_item == NULL) goto object_fail;
      if(head == NULL) current_item = head = new_item;
      else {
        current_item->next = new_item;
        new_item->prev     = current_item;
        current_item       = new_item;
      }
      if(cannot_access_at_index(buffer, 1)) goto object_fail;
      buffer->offset++;
      buffer_skip_whitespace(buffer);
      if(!parse_string(current_item, buffer)) goto object_fail;
      buffer_skip_whitespace(buffer);
      current_item->key_name  = current_item->value_str;
      current_item->value_str = NULL;
      if(cannot_access_at_index(buffer, 0) || (buffer_at_offset(buffer)[0] != ':')) goto object_fail;
      buffer->offset++;
      buffer_skip_whitespace(buffer);
      if(!parse_value(current_item, buffer)) { goto object_fail; /* failed to parse value */ }
      buffer_skip_whitespace(buffer);
    } while(can_access_at_index(buffer, 0) && (buffer_at_offset(buffer)[0] == ','));
    if(cannot_access_at_index(buffer, 0) || (buffer_at_offset(buffer)[0] != '}')) goto object_fail;
  object_success:
    buffer->depth--;
    if(head != NULL) head->prev = current_item;
    item->type  = JSON_Object;
    item->child = head;
    buffer->offset++;
    return true;
  object_fail:
    if(head != NULL) JSON_Delete(head);
    return false;
  }
  return false;
}

static bool print_value(const JSON* const item, print_buffer* const output_buffer) {
  unsigned char* output = NULL;
  if((item == NULL) || (output_buffer == NULL)) return false;
  switch((item->type) & 0xFF) {
    case JSON_NULL:
      output = ensure(output_buffer, 5);
      if(!output) return false;
      memcpy(output, "null", 4);
      output_buffer->offset += 4;
      return true;
    case JSON_False:
      output = ensure(output_buffer, 6);
      if(!output) return false;
      memcpy(output, "false", 5);
      output_buffer->offset += 5;
      return true;
    case JSON_True:
      output = ensure(output_buffer, 5);
      if(!output) return false;
      memcpy(output, "true", 4);
      output_buffer->offset += 4;
      return true;
    case JSON_Number: return print_number(item, output_buffer);
    case JSON_Raw: {
      size_t raw_length = 0;
      if(item->value_str == NULL) return false;
      raw_length = strlen(item->value_str) + sizeof("");
      output     = ensure(output_buffer, raw_length);
      if(output == NULL) return false;
      memcpy(output, item->value_str, raw_length);
      return true;
    }
    case JSON_String: return print_string_ptr((const unsigned char*) item->value_str, output_buffer);
    case JSON_Array: return print_array(item, output_buffer);
    case JSON_Object: return print_object(item, output_buffer);
    default: return false;
  }
}

static bool print_number(const JSON* const item, print_buffer* const output_buffer) {
  /* Проверка на потерю точности при печати */
  unsigned char buffer[64];
  int           length;
  double        intpart;
  if(modf(item->value_num, &intpart) == 0.0 && (item->value_num > MAX_SAFE_INTEGER || item->value_num < MIN_SAFE_INTEGER)) {
    SC_LOG_W("print_number", "Large Integer %f, Lose Precision", item->value_num);
  }
  if(!isnan(item->value_num) && !isinf(item->value_num) && (modf(item->value_num, &intpart) == 0.0)) {
    if(item->value_num >= 0) length = snprintf((char*) buffer, sizeof(buffer), "%llu", (unsigned long long) item->value_num);
    else length = snprintf((char*) buffer, sizeof(buffer), "%lld", (long long) item->value_num);
  } else {
    length    = snprintf((char*) buffer, sizeof(buffer), "%.15g", item->value_num);
    char* dot = strchr((char*) buffer, '.');
    if(dot) {
      char* end = dot + 1;
      while(*end == '0') end++;
      if(*end == '\0') *dot = '\0';
    }
  }
  if(length <= 0 || length >= (int) sizeof(buffer)) {
    SC_LOG_E("print_number", "Failed Number Conversion");
    return false;
  }
  unsigned char* output_pointer = ensure(output_buffer, (size_t) length);
  if(!output_pointer) return false;
  memcpy(output_pointer, buffer, (size_t) length);
  output_buffer->offset += (size_t) length;
  return true;
}

static bool print_array(const JSON* const item, print_buffer* const output_buffer) {
  unsigned char* output_pointer  = NULL;
  JSON*          current_element = item->child;
  if(output_buffer == NULL) return false;
  output_pointer = ensure(output_buffer, 1);
  if(output_pointer == NULL) return false;
  *output_pointer = '[';
  output_buffer->offset++;
  output_buffer->depth++;
  bool first = true;
  while(current_element != NULL) {
    if(!first) {
      output_pointer = ensure(output_buffer, 1);
      if(output_pointer == NULL) return false;
      *output_pointer = ',';
      output_buffer->offset++;
    }
    first = false;
    if(!print_value(current_element, output_buffer)) return false;
    current_element = current_element->next;
  }
  output_pointer = ensure(output_buffer, 1);
  if(output_pointer == NULL) return false;
  *output_pointer = ']';
  output_buffer->offset++;
  output_buffer->depth--;
  return true;
}

static bool print_object(const JSON* const item, print_buffer* const output_buffer) {
  unsigned char* output_pointer = NULL;
  JSON*          current_item   = item->child;
  if(output_buffer == NULL) return false;
  output_pointer = ensure(output_buffer, 1);
  if(output_pointer == NULL) return false;
  *output_pointer = '{';
  output_buffer->offset++;
  output_buffer->depth++;
  bool first = true;
  while(current_item) {
    if(!first) {
      output_pointer = ensure(output_buffer, 1);
      if(output_pointer == NULL) return false;
      *output_pointer = ',';
      output_buffer->offset++;
    }
    first = false;
    if(!print_string_ptr((unsigned char*) current_item->key_name, output_buffer)) return false;
    output_pointer = ensure(output_buffer, 1);
    if(output_pointer == NULL) return false;
    *output_pointer = ':';
    output_buffer->offset++;
    if(!print_value(current_item, output_buffer)) return false;
    current_item = current_item->next;
  }
  output_pointer = ensure(output_buffer, 1);
  if(output_pointer == NULL) return false;
  *output_pointer = '}';
  output_buffer->offset++;
  output_buffer->depth--;
  return true;
}

/* Парсинг строки в виде JSON */
JSON* JSON_Parse(const char* value) {
  if(value == NULL) {
    SC_LOG_W("JSON_Parse", "Input Value NULL");
    return NULL;
  }
  parse_buffer buffer = {0, 0, 0, 0};
  buffer.content      = (const unsigned char*) value;
  buffer.length       = strlen(value) + 1;
  buffer.offset       = 0;
  if(buffer.length <= 1) {
    SC_LOG_W("JSON_Parse", "Empty JSON String");
    return NULL;
  }
  if(can_access_at_index(&buffer, 4) && strncmp((const char*) buffer_at_offset(&buffer), "\xEF\xBB\xBF", 3) == 0) buffer.offset += 3;
  JSON* item = JSON_New_Item();
  if(!item) {
    SC_LOG_E("JSON_Parse", "Failed Allocate JSON Item");
    return NULL;
  }
  if(!parse_value(item, buffer_skip_whitespace(&buffer))) {
    SC_LOG_W("JSON_Parse", "Failed Parse JSON Value");
    goto pars_fail;
  }
  buffer_skip_whitespace(&buffer);
  if(buffer.offset < buffer.length && buffer_at_offset(&buffer)[0] != '\0') {
    SC_LOG_W("JSON_Parse", "Unexpected Trailing Characters");
    goto pars_fail;
  }
  return item;
pars_fail:
  if(item != NULL) JSON_Delete(item);
  return NULL;
}

/* Вывод JSON в виде строки */
char* JSON_Print(const JSON* item) {
  if(!item) {
    SC_LOG_E("JSON_Print", "Item NULL");
    return NULL;
  }
  static const size_t default_buffer_size = 256;
  print_buffer        buffer              = {0};
  unsigned char*      printed             = NULL;
  size_t              final_size;
  buffer.buffer = (unsigned char*) malloc(default_buffer_size);
  if(!buffer.buffer) {
    SC_LOG_E("JSON_Print", "Failed Allocate Buffer");
    return NULL;
  }
  buffer.length  = default_buffer_size;
  buffer.offset  = 0;
  buffer.depth   = 0;
  buffer.noalloc = false;
  if(!print_value(item, &buffer)) {
    SC_LOG_E("JSON_Print", "Failed Print Value");
    free(buffer.buffer);
    return NULL;
  }
  unsigned char* null_terminator = ensure(&buffer, 1);
  if(!null_terminator) {
    SC_LOG_E("JSON_Print", "Failed Add Null Terminator");
    free(buffer.buffer);
    return NULL;
  }
  *null_terminator = '\0';
  buffer.offset++;
  if(buffer.offset > JSON_MAX_BUFFER_SIZE) {
    SC_LOG_E("JSON_Print", "Generated JSON Too Large: %zu", buffer.offset);
    free(buffer.buffer);
    return NULL;
  }
  final_size = buffer.offset;
  printed    = (unsigned char*) malloc(final_size);
  if(!printed) {
    SC_LOG_E("JSON_Print", "Failed Allocate Final Buffer");
    free(buffer.buffer);
    return NULL;
  }
  memcpy(printed, buffer.buffer, final_size - 1);
  printed[final_size - 1] = '\0';
  free(buffer.buffer);
  return (char*) printed;
}

/* ********************************************************** */
/* Удаление сущности JSON и всех подсущности */
void JSON_Delete(JSON* item) {
  JSON* next = NULL;
  while(item != NULL) {
    next = item->next;
    if(item->child != NULL) {
      JSON_Delete(item->child);
      item->child = NULL;
    }
    int type = item->type & 0xFF;
    if((type == JSON_String || type == JSON_Raw) && item->value_str != NULL) {
      free(item->value_str);
      item->value_str = NULL;
    }
    if(item->key_name) {
      free(item->key_name);
      item->key_name = NULL;
    }
    item->prev = NULL;
    item->next = NULL;
    free(item);
    item = next;
  }
}

/* ********************************************************** */
/* Получить размер массива */
int JSON_GetArraySize(const JSON* array) {
  JSON*  child = NULL;
  size_t size  = 0;
  if(array == NULL) return 0;
  child = array->child;
  while(child != NULL) {
    size++;
    child = child->next;
  }
  return (int) size;
}

/* Получить элемент массива */
JSON* JSON_GetArrayItem(const JSON* array, int index) {
  JSON* current_child = NULL;
  if((array == NULL) || (index < 0)) return NULL;
  current_child = array->child;
  while((current_child != NULL) && (index > 0)) {
    index--;
    current_child = current_child->next;
  }
  return current_child;
}

/* Прлучить элемент объекта по ключу */
JSON* JSON_GetObjectItem(const JSON* const object, const char* const string) {
  JSON* current_element = NULL;
  if((object == NULL) || (string == NULL)) return NULL;
  current_element = object->child;
  while(current_element != NULL) {
    if(current_element->key_name != NULL && strcmp(string, current_element->key_name) == 0) return current_element;
    else current_element = current_element->next;
  }
  return NULL;
}

/* Проверить типа элемента */
bool JSON_IsType(const JSON* const item, JSON_check_type check) {
  if(item == NULL) return false;
  int type_mask = item->type & 0xFF;
  switch(check) {
    case JSON_CHECK_INVALID: return type_mask == JSON_Invalid;
    case JSON_CHECK_NULL: return type_mask == JSON_NULL;
    case JSON_CHECK_NUMBER: return type_mask == JSON_Number;
    case JSON_CHECK_STRING: return type_mask == JSON_String;
    case JSON_CHECK_ARRAY: return type_mask == JSON_Array;
    case JSON_CHECK_OBJECT: return type_mask == JSON_Object;
    case JSON_CHECK_RAW: return type_mask == JSON_Raw;
    case JSON_CHECK_BOOL: return (type_mask & (JSON_True | JSON_False)) != 0;
    default: return false;
  }
}

/* ********************************************************** */
/* Создать элемент JSON соответствующего типа */
JSON* JSON_CreateNull(void) {
  JSON* item = JSON_New_Item();
  if(item) item->type = JSON_NULL;
  return item;
}

JSON* JSON_CreateBool(bool boolean) {
  JSON* item = JSON_New_Item();
  if(item) item->type = boolean ? JSON_True : JSON_False;
  return item;
}

JSON* JSON_CreateNumber(double num) {
  if(isnan(num) || isinf(num)) return JSON_CreateNull();
  double intpart;
  if(modf(num, &intpart) == 0.0 && (num > MAX_SAFE_INTEGER || num < MIN_SAFE_INTEGER)) {
    SC_LOG_W("JSON_CreateNumber", "Number %f Outside Safe Integer Range", num);
  }
  JSON* item = JSON_New_Item();
  if(!item) return NULL;
  item->type      = JSON_Number;
  item->value_num = num;
  return item;
}

JSON* JSON_CreateString(const char* string) {
  if(!string) return NULL;
  JSON* item = JSON_New_Item();
  if(!item) return NULL;
  size_t len  = strlen(string) + 1;
  char*  copy = (char*) malloc(len);
  if(!copy) {
    JSON_Delete(item);
    return NULL;
  }
  memcpy(copy, string, len);
  item->type      = JSON_String;
  item->value_str = copy;
  return item;
}

JSON* JSON_CreateRaw(const char* raw) {
  if(!raw) return NULL;
  JSON* item = JSON_New_Item();
  if(!item) return NULL;
  size_t len  = strlen(raw) + 1;
  char*  copy = (char*) malloc(len);
  if(!copy) {
    JSON_Delete(item);
    return NULL;
  }
  memcpy(copy, raw, len);
  item->type      = JSON_Raw;
  item->value_str = copy;
  return item;
}

JSON* JSON_CreateArray(void) {
  JSON* item = JSON_New_Item();
  if(item) item->type = JSON_Array;
  return item;
}

JSON* JSON_CreateObject(void) {
  JSON* item = JSON_New_Item();
  if(item) item->type = JSON_Object;
  return item;
}

/* ********************************************************** */
/* Добавить элемент в массив */
bool JSON_AddItemToArray(JSON* array, JSON* item) {
  if(!array || !item || (array == item) || (array->type != JSON_Array)) {
    SC_LOG_E("JSON_AddItemToArray", "Invalid Params: Array: %p, Item: %p", array, item);
    return false;
  }
  int item_type = item->type & 0xFF;
  if(item_type != JSON_Array && item_type != JSON_Object && (item->next != NULL || item->child != NULL)) {
    SC_LOG_E("JSON_AddItemToArray", "Simple Item Already In Use! next: %p, child: %p", item->next, item->child);
    return false;
  }
  if(item->prev != NULL && item->prev != item) {
    SC_LOG_E("JSON_AddItemToArray", "Item Already In Another Array! prev: %p", item->prev);
    return false;
  }
  item->next  = NULL;
  JSON* child = array->child;
  if(!child) {
    array->child = item;
    item->prev   = item;
    return true;
  }
  JSON* last  = child->prev;
  last->next  = item;
  item->prev  = last;
  item->next  = NULL;
  child->prev = item;
  return true;
}

/* Добавить элемент в объект */
bool JSON_AddItemToObject(JSON* const object, const char* const string, JSON* const item) {
  if(!object || !string || !item || (object == item)) {
    SC_LOG_E("JSON_AddItemToObject", "Invalid Params For Object Add");
    return false;
  }
  if(object->type != JSON_Object) {
    SC_LOG_E("JSON_AddItemToObject", "Target Is Not Object, type: %d, String '%s'", object->type, string);
    return false;
  }
  size_t len     = strlen(string) + 1;
  char*  new_key = (char*) malloc(len);
  if(!new_key) {
    SC_LOG_E("JSON_AddItemToObject", "Failed Allocate Key");
    return false;
  }
  memcpy(new_key, string, len);
  if(item->key_name) free(item->key_name);
  item->key_name = new_key;
  int item_type  = item->type & 0xFF;
  if(item_type != JSON_Array && item_type != JSON_Object && (item->next != NULL || item->child != NULL)) {
    SC_LOG_E("JSON_AddItemToObject", "Simple Item Already In Use, next: %p, child: %p", item->next, item->child);
    return false;
  }
  if(item->prev != NULL && item->prev != item) {
    SC_LOG_E("JSON_AddItemToObject", "Item Already In Another Object, prev: %p", item->prev);
    return false;
  }
  item->next  = NULL;
  JSON* child = object->child;
  if(!child) {
    object->child = item;
    item->prev    = item;
    return true;
  }
  JSON* last  = child->prev;
  last->next  = item;
  item->prev  = last;
  item->next  = NULL;
  child->prev = item;
  return true;
}

/* ********************************************************** */
/* Добавить в объект ключ name со значением NULL */
JSON* JSON_AddNullToObject(JSON* const object, const char* const name) {
  if(!object || !name) return NULL;
  JSON* null = JSON_CreateNull();
  if(!null) return NULL;
  if(JSON_AddItemToObject(object, name, null)) return null;
  JSON_Delete(null);
  return NULL;
}

/* Добавить в объект ключ name с булевым значением */
JSON* JSON_AddBoolToObject(JSON* const object, const char* const name, const bool boolean) {
  if(!object || !name) return NULL;
  JSON* bool_item = JSON_CreateBool(boolean);
  if(!bool_item) return NULL;
  if(JSON_AddItemToObject(object, name, bool_item)) return bool_item;
  JSON_Delete(bool_item);
  return NULL;
}

/* Добавить в объект ключ name с числовым занчением */
JSON* JSON_AddNumberToObject(JSON* const object, const char* const name, const double number) {
  if(!object || !name) return NULL;
  JSON* item = JSON_CreateNumber(number);
  if(!item) return NULL;
  if(JSON_AddItemToObject(object, name, item)) return item;
  JSON_Delete(item);
  return NULL;
}

/* Добавить в объект ключ name со строкой в качестве значения */
JSON* JSON_AddStringToObject(JSON* const object, const char* const name, const char* const string) {
  if(!object || !name || !string) return NULL;
  JSON* string_item = JSON_CreateString(string);
  if(!string_item) return NULL;
  if(JSON_AddItemToObject(object, name, string_item)) return string_item;
  JSON_Delete(string_item);
  return NULL;
}

JSON* JSON_AddRawToObject(JSON* const object, const char* const name, const char* const raw) {
  JSON* raw_item = JSON_CreateRaw(raw);
  if(JSON_AddItemToObject(object, name, raw_item)) return raw_item;
  JSON_Delete(raw_item);
  return NULL;
}

/* Добавить в объект ключ name с объектом в качестве значения */
JSON* JSON_AddObjectToObject(JSON* const object, const char* const name) {
  JSON* object_item = JSON_CreateObject();
  if(JSON_AddItemToObject(object, name, object_item)) return object_item;
  JSON_Delete(object_item);
  return NULL;
}

/* Добавить в объект ключ name с массивом в качестве значения */
JSON* JSON_AddArrayToObject(JSON* const object, const char* const name) {
  JSON* array = JSON_CreateArray();
  if(JSON_AddItemToObject(object, name, array)) return array;
  JSON_Delete(array);
  return NULL;
}

/* ********************************************************** */
/* Создает глубокую копию (duplicate) JSON структуры */
JSON* JSON_Duplicate_rec(const JSON* item, size_t depth) {
  JSON* newitem  = NULL;
  JSON* child    = NULL;
  JSON* next     = NULL;
  JSON* newchild = NULL;
  if(depth >= JSON_CIRCULAR_LIMIT) return NULL;
  if(!item) goto fail;
  newitem = JSON_New_Item();
  if(!newitem) goto fail;
  newitem->type = item->type;
  int type      = item->type & 0xFF;
  switch(type) {
    case JSON_Number: newitem->value_num = item->value_num; break;
    case JSON_String:
    case JSON_Raw:
      if(item->value_str) {
        size_t len         = strlen(item->value_str) + 1;
        newitem->value_str = (char*) malloc(len);
        if(!newitem->value_str) goto fail;
        memcpy(newitem->value_str, item->value_str, len);
      }
      break;
    case JSON_True:
    case JSON_False:
    case JSON_NULL:
    case JSON_Array:
    case JSON_Object: break;
    default: break;
  }
  if(item->key_name) {
    size_t len        = strlen(item->key_name) + 1;
    newitem->key_name = (char*) malloc(len);
    if(!newitem->key_name) goto fail;
    memcpy(newitem->key_name, item->key_name, len);
  }
  child = item->child;
  while(child != NULL) {
    newchild = JSON_Duplicate_rec(child, depth + 1);
    if(!newchild) goto fail;
    if(next != NULL) {
      next->next     = newchild;
      newchild->prev = next;
      next           = newchild;
    } else {
      newitem->child = newchild;
      next           = newchild;
    }
    child = child->next;
  }
  if(newitem->child) newitem->child->prev = newchild;
  return newitem;

fail:
  if(newitem) JSON_Delete(newitem);
  return NULL;
}

JSON* JSON_Duplicate(const JSON* item) {
  if(!item) return NULL;
  return JSON_Duplicate_rec(item, 0);
}

/* ********************************************************** */
/* Сортировка JSON по алфовиту */
static JSON* merge_lists(JSON* a, JSON* b) {
  if(!a) return b;
  if(!b) return a;
  if(strcmp(a->key_name, b->key_name) <= 0) {
    a->next = merge_lists(a->next, b);
    if(a->next) a->next->prev = a;
    a->prev = NULL;
    return a;
  } else {
    b->next = merge_lists(a, b->next);
    if(b->next) b->next->prev = b;
    b->prev = NULL;
    return b;
  }
}

static JSON* sort_list(JSON* head) {
  if(!head || !head->next) return head;
  JSON* slow = head;
  JSON* fast = head->next;
  while(fast && fast->next) {
    slow = slow->next;
    fast = fast->next->next;
  }
  JSON* second = slow->next;
  slow->next   = NULL;
  if(second) second->prev = NULL;
  return merge_lists(sort_list(head), sort_list(second));
}

/* Сортировка содержимого JSON */
void JSON_SortObject(JSON* const object) {
  if(object == NULL) return;
  object->child = sort_list(object->child);
}



/* ********************************************************** */
/* Генерация тестового JSON объекта */
JSON* test_gen_json(void) {
  JSON* root = JSON_CreateObject();
  if(!root) {
    SC_LOG_W("Data => JSON", "Failed Create root Object");
    return NULL;
  }

  /* 1. Простые типы */
  JSON_AddNullToObject(root, "null_value");
  JSON_AddBoolToObject(root, "bool_true", true);
  JSON_AddBoolToObject(root, "bool_false", false);

  /* 2. Положительные числа */
  JSON_AddNumberToObject(root, "int_0", 0);
  JSON_AddNumberToObject(root, "int_small", 42);
  JSON_AddNumberToObject(root, "int_uint8", 255);
  JSON_AddNumberToObject(root, "int_uint16", 1000);
  JSON_AddNumberToObject(root, "int_uint32", 100000);
  JSON_AddNumberToObject(root, "int_safe_max", 9007199254740991);

  /* 3. Отрицательные числа */
  JSON_AddNumberToObject(root, "neg_small", -1);
  JSON_AddNumberToObject(root, "neg_medium", -100);
  JSON_AddNumberToObject(root, "neg_large", -1000000);
  JSON_AddNumberToObject(root, "neg_safe_min", -9007199254740991);

  /* 4. Числа с плавающей точкой */
  JSON_AddNumberToObject(root, "float_small", M_PI);
  JSON_AddNumberToObject(root, "float_whole", 42.0);
  JSON_AddNumberToObject(root, "float_negative", -273.15);
  JSON_AddNumberToObject(root, "float_precise", 0.1 + 0.2);
  JSON_AddNumberToObject(root, "float_large", 1.5e10);
  JSON_AddNumberToObject(root, "float_tiny", 1.23e-10);

  /* 5. Специальные значения FLOAT */
  JSON_AddNumberToObject(root, "float_inf", INFINITY);
  JSON_AddNumberToObject(root, "float_ninf", -INFINITY);
  JSON_AddNumberToObject(root, "float_nan", NAN);

  /* 6. Строки разных размеров и содержания */
  JSON_AddStringToObject(root, "str_empty", "");
  JSON_AddStringToObject(root, "str_simple", "Hello From Simple String");
  JSON_AddStringToObject(root, "str_special", "!@#$%^&*()_+-=[]{}|;:,.<>?/~`");
  JSON_AddStringToObject(root, "str_unicode", "👍 ❤️🌍");
  JSON_AddStringToObject(root, "str_numbers", "0123456789");
  JSON_AddStringToObject(root, "str_quotes", "String with \"quotes\" and \\ backslash");

  /* 7. Бинарные данные (массив байт и Base64) */
  uint8_t data_array[] = {0x00, 0x01, 0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0x36, 0x25};
  JSON*   bin_array    = JSON_CreateArray();
  if(bin_array) {
    for(size_t i = 0; i < sizeof(data_array); i++) { JSON_AddItemToArray(bin_array, JSON_CreateNumber(data_array[i])); }
    JSON_AddItemToObject(root, "bin", bin_array);
  }
  char* b64 = encode_to_base64_string(data_array, sizeof(data_array));
  if(b64) {
    JSON_AddStringToObject(root, "b64", b64);
    free(b64);
  }

  /* 8. Массив простых типов */
  JSON* array_simple = JSON_AddArrayToObject(root, "array_simple");
  if(array_simple) {
    JSON_AddItemToArray(array_simple, JSON_CreateBool(true));
    JSON_AddItemToArray(array_simple, JSON_CreateNumber(42));
    JSON_AddItemToArray(array_simple, JSON_CreateString("string in array"));
    JSON_AddItemToArray(array_simple, JSON_CreateNull());
    JSON_AddItemToArray(array_simple, JSON_CreateNumber(3.14159));
  }

  /* 9. Массив смешанных типов */
  JSON* array_mixed = JSON_AddArrayToObject(root, "array_mixed");
  if(array_mixed) {
    JSON_AddItemToArray(array_mixed, JSON_CreateNumber(1));
    JSON_AddItemToArray(array_mixed, JSON_CreateNumber(2));
    JSON_AddItemToArray(array_mixed, JSON_CreateNumber(3));

    /* Вложенный массив */
    JSON* nested_array = JSON_CreateArray();
    if(nested_array) {
      JSON_AddItemToArray(nested_array, JSON_CreateString("nested"));
      JSON_AddItemToArray(nested_array, JSON_CreateNumber(999));
      JSON_AddItemToArray(nested_array, JSON_CreateBool(false));
      JSON_AddItemToArray(array_mixed, nested_array);
    }

    /* Вложенный объект */
    JSON* nested_obj = JSON_CreateObject();
    if(nested_obj) {
      JSON_AddStringToObject(nested_obj, "key1", "value1");
      JSON_AddNumberToObject(nested_obj, "key2", 123);
      JSON_AddBoolToObject(nested_obj, "key3", true);
      JSON_AddItemToArray(array_mixed, nested_obj);
    }
  }

  /* 10. Пустой массив */
  JSON_AddArrayToObject(root, "array_empty");

  /* 11. Объект с разными типами */
  JSON* obj_complex = JSON_AddObjectToObject(root, "object_complex");
  if(obj_complex) {
    JSON_AddStringToObject(obj_complex, "name", "test object");
    JSON_AddNumberToObject(obj_complex, "version", 1);
    JSON_AddBoolToObject(obj_complex, "enabled", true);

    /* Массив внутри объекта */
    JSON* obj_array = JSON_AddArrayToObject(obj_complex, "tags");
    if(obj_array) {
      JSON_AddItemToArray(obj_array, JSON_CreateString("tag1"));
      JSON_AddItemToArray(obj_array, JSON_CreateString("tag2"));
      JSON_AddItemToArray(obj_array, JSON_CreateString("tag3"));
    }

    /* Объект внутри объекта */
    JSON* obj_inner = JSON_AddObjectToObject(obj_complex, "metadata");
    if(obj_inner) {
      JSON_AddNumberToObject(obj_inner, "created", M_E);
      JSON_AddStringToObject(obj_inner, "author", "tester");
      JSON_AddNullToObject(obj_inner, "deleted");
    }
  }

  /* 12. Пустой объект */
  JSON_AddObjectToObject(root, "object_empty");

  /* 13. МАССИВ МАССИВОВ (2D матрица) */
  JSON* array_2d = JSON_AddArrayToObject(root, "array_2d");
  if(array_2d) {
    for(int row = 0; row < 2; row++) {
      JSON* row_array = JSON_CreateArray();
      if(row_array) {
        for(int col = 0; col < 3; col++) { JSON_AddItemToArray(row_array, JSON_CreateNumber(row * 3 + col)); }
        JSON_AddItemToArray(array_2d, row_array);
      }
    }
  }

  /* 14. Массив объектов (список) */
  JSON* array_objects = JSON_AddArrayToObject(root, "users");
  if(array_objects) {
    const char* names[] = {"Alice", "Bob", "Charlie"};
    for(int i = 0; i < 3; i++) {
      JSON* user = JSON_CreateObject();
      if(user) {
        JSON_AddStringToObject(user, "name", names[i]);
        JSON_AddNumberToObject(user, "id", i + 100);
        JSON_AddBoolToObject(user, "active", (i % 2 == 0));
        JSON* roles = JSON_AddArrayToObject(user, "roles");
        if(roles) {
          JSON_AddItemToArray(roles, JSON_CreateString("user"));
          if(i == 0) JSON_AddItemToArray(roles, JSON_CreateString("admin"));
        }
        JSON_AddItemToArray(array_objects, user);
      }
    }
  }

  /* 15. Глубокая вложенность (5 уровней) */
  JSON* deep = root;
  for(int level = 1; level <= 5; level++) {
    char key[32];
    snprintf(key, sizeof(key), "level_%d", level);
    JSON* next = JSON_AddObjectToObject(deep, key);
    if(!next) break;
    JSON_AddNumberToObject(next, "value", level);
    deep = next;
  }

  /* 16. Массив */
  JSON* array = JSON_AddArrayToObject(root, "array");
  if(array) {
    for(int i = 0; i < 5; i++) { JSON_AddItemToArray(array, JSON_CreateNumber(i)); }
  }

  /* 17. Тегорованные значения (через специальные ключи) */
  JSON_AddNumberToObject(root, "tag_datetime", 1640995200); /* 2022-01-01 */
  JSON_AddStringToObject(root, "tag_uuid", "123e4567-e89b-12d3-a456-426614174000");

  /* 18. Ключи разной длины */
  JSON_AddStringToObject(root, "a", "short key");
  JSON_AddStringToObject(root, "long_key_name_should_be_encoded_as_string", "long key");
  JSON_AddStringToObject(root, "ключ_на_русском", "Значение на Русском");

  /* Сортируем и выводим результат */
  JSON_SortObject(root);
  char* test_json_str = JSON_Print(root);
  if(test_json_str) {
    SC_LOG_I("Data => JSON", "JSON Len: %d", strlen(test_json_str));
    SC_LOG_I("Data => JSON", "%s", test_json_str);
    free(test_json_str);
  } else SC_LOG_W("Data => JSON", "Failed Display JSON");

  return root;
}
