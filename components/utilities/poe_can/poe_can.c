/* components/utilities/poe_can/poe_can.c */
#include "poe_can.h"

#include <freertos/FreeRTOS.h>
#include <mbedtls/base64.h>
#include <string.h>
#include <time.h>

#include "MCP2518FD.h"
#include "common.h"
#include "system_console.h"


#define MAX_CANFD_DEVICE 10
#define MAX_VALUE_LENGTH 1024

/* ********************************************************** */
/* Инициализация массива и счетчика количества записей */
typedef struct {
  uint8_t  is_full_packet; /* Признак полноты пакета */
  uint8_t  h_code;         /* Код заголовка */
  uint16_t a_code;         /* Код аргумента */
  uint8_t* data;           /* Бинарные данные */
  size_t   data_len;       /* Длина данных в байтах */
  size_t   data_capacity;  /* Выделенная память */
  uint8_t  TrgBusID;       /* ID целевого модуля */
  uint8_t  RetBusID;       /* ID модуля куда вернуть данные */
  uint32_t created_at;     /* Время создания сообщения */
  uint32_t timestamp;      /* Время получения последнего сообщения */
} accumulated_data_t;
accumulated_data_t accumulated_data[MAX_CANFD_DEVICE] = {0};
size_t             current_entries                    = 0;

/* ********************************************************** */
/* Универсальная функция очистки accumulated_data */
size_t CANFD_CleanupEntries(uint8_t mode, uint8_t h_code, uint16_t a_code, uint8_t TrgBusID) {
  size_t   removed_count = 0;
  uint32_t now           = clock();
  for(size_t i = 0; i < MAX_CANFD_DEVICE; i++) {
    if(accumulated_data[i].created_at == 0) continue;
    bool should_remove = false;
    if(mode == 0) {
      if(accumulated_data[i].timestamp != 0 && (now - accumulated_data[i].timestamp) > 1000) should_remove = true;
    } else if(mode == 1) {
      if(accumulated_data[i].h_code == h_code && accumulated_data[i].a_code == a_code && accumulated_data[i].TrgBusID == TrgBusID) {
        should_remove = true;
      }
    }
    if(should_remove) {
      if(accumulated_data[i].data) {
        free(accumulated_data[i].data);
        accumulated_data[i].data = NULL;
      }
      memset(&accumulated_data[i], 0, sizeof(accumulated_data_t));
      removed_count++;
      if(current_entries > 0) current_entries--;
      else current_entries = 0;
    }
  }
  return removed_count;
}

/* Задача автоочистки аккумулятора пакетов */
static void canfd_cleanup_task(void* arg) {
  while(1) {
    size_t removed = CANFD_CleanupEntries(0, 0, 0, 0);
    if(removed > 0) SC_LOG_W("CANFD Cleanup", "Removed %zu stale entries (30s timeout)", removed);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

/* ********************************************************** */
/* Передача пакета в CAN FD */
void CAN_Send(const char* header, const char* argument, const uint8_t* value, size_t value_length, uint8_t TrgBusID, uint8_t RetBusID) {
  /* Валидация входных данных */
  if(!header || !argument || value_length > MAX_VALUE_LENGTH) return SC_LOG_W("CANFD Send", "Invalid Input Data");

  /* Получаем коды заголовка и аргумента, и ищем существующую запись */
  const uint8_t  h_code = dict_find_code(header, header_map);
  const uint16_t a_code = dict_find_code(argument, argument_map);
  if(a_code == 0) return SC_LOG_W("CAN Send", "Unknown Argument");

  size_t              entry_idx   = MAX_CANFD_DEVICE;
  accumulated_data_t* found_entry = NULL;
  for(size_t i = 0; i < MAX_CANFD_DEVICE; i++) {
    if(accumulated_data[i].created_at != 0 && accumulated_data[i].h_code == h_code && accumulated_data[i].a_code == a_code) {
      entry_idx   = i;
      found_entry = &accumulated_data[i];
      break;
    }
  }
  /* Если не нашли - ищем свободную ячейку */
  if(entry_idx == MAX_CANFD_DEVICE) {
    for(size_t i = 0; i < MAX_CANFD_DEVICE; i++) {
      if(accumulated_data[i].created_at == 0) {
        entry_idx = i;
        break;
      }
    }
  }
  if(entry_idx == MAX_CANFD_DEVICE) return SC_LOG_W("CANFD Send", "No Free Slots For Create Entry");

  /* Создаем/обновляем запись */
  accumulated_data_t* entry = &accumulated_data[entry_idx];
  if(entry->created_at == 0) {
    /* Освобождаем старые данные, если были */
    if(entry->data) free(entry->data);
    entry->h_code         = h_code;
    entry->a_code         = a_code;
    entry->TrgBusID       = TrgBusID;
    entry->RetBusID       = RetBusID;
    entry->created_at     = clock();
    entry->timestamp      = clock();
    entry->is_full_packet = 0;
    entry->data_len       = 0;
    entry->data_capacity  = 0;
    entry->data           = NULL;
    current_entries++;
  } else {
    entry->TrgBusID  = TrgBusID;
    entry->RetBusID  = RetBusID;
    entry->timestamp = clock();
  }

  /* Определяем ID получателя и отправителя */
  uint16_t TargetID = 0xFFFF; /* По умолчанию широковещательный */
  uint16_t ReturnID = 0xFFFF; /* По умолчанию без ответа */

  /* Используем найденную запись для ответов */
  if(found_entry) {
    TargetID = found_entry->TrgBusID;
    ReturnID = mcfg.DevBusID; /* Указываем свой ID для возврата ответа */

    /* Если это мы отвечаем на запрос, используем RetBusID из аккумулятора как получателя */
    if(strcmp(header, "OK!") == 0 || strcmp(header, "ER!") == 0) {
      TargetID = found_entry->RetBusID;
      CANFD_CleanupEntries(1, h_code, a_code, found_entry->TrgBusID);
    }
  } else {
    /* Для новой записи используем переданные параметры */
    TargetID = TrgBusID;
    ReturnID = mcfg.DevBusID;
  }

  /* Собираем базовый ID (29 Бит) */
  uint32_t base_id = 0;
  base_id |= (h_code & 0x03) << 26;  /* 0b____xx__________________________ Заголовок (2 Бита) */
  base_id |= (a_code & 0x3FF) << 16; /* 0b______xxxxxxxxxx________________ Аргумент (10 Бит) */
  base_id |= (TargetID & 0xFF) << 8; /* 0b________________xxxxxxxx________ ID модуля назначения (8 Бит) */
  base_id |= (ReturnID & 0xFF) << 0; /* 0b________________________xxxxxxxx ID модуля, к которому должны прийти ответы */

  esp_err_t ret = CANFD_Transmit(base_id, value, value_length);
  if(ret != ESP_OK) SC_LOG_E("CANFD Send", "Err: %s", esp_err_to_name(ret));
  CANFD_CleanupEntries(1, h_code, a_code, TrgBusID);
}


/* ********************************************************** */
/* Генерация и отправка случайных данных */
static void Task_CAN_TX(void* arg) {
  /* Структура сообщения */
  typedef struct {
    char header[6];               /* Заголовок */
    char argument[33];            /* Аргумент */
    char value[MAX_VALUE_LENGTH]; /* Значение */
  } can_message_t;
  can_message_t tx_packet = {0};
  while(1) {
    memset(&tx_packet, 0, sizeof(can_message_t));
    int index_header = generate_random_int(0, 3);
    snprintf(tx_packet.header, sizeof(tx_packet.header), "%s", header_map[index_header].arg_str);

    int index_argument = generate_random_int(0, 4);
    snprintf(tx_packet.argument, sizeof(tx_packet.argument), "%s", argument_map[index_argument].arg_str);

    /* Генерация случайной строки различной длины */
    const char charset[]     = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    size_t     charset_size  = sizeof(charset) - 1;
    int        random_length = generate_random_int(0, 100);
    char*      random_str    = malloc(random_length + 1);
    if(random_str) {
      for(int i = 0; i < random_length; i++) { random_str[i] = charset[generate_random_int(0, charset_size)]; }
      random_str[random_length] = '\0';
      char*  base64_str         = NULL;
      size_t base64_len         = ((random_length + 2) / 3) * 4 + 1;
      base64_str                = malloc(base64_len);
      if(base64_str) {
        size_t output_len = 0;
        int    ret = mbedtls_base64_encode((unsigned char*) base64_str, base64_len, &output_len, (const unsigned char*) random_str, random_length);
        if(ret == 0) base64_str[output_len] = '\0';
        else {
          free(base64_str);
          base64_str = strdup("{}");
        }
      }
      free(random_str);

      CAN_FD_Send(tx_packet.header, tx_packet.argument, (const uint8_t*) base64_str, base64_len ? strlen(base64_str) : 2, 0xFF, mcfg.DevBusID);
      if(base64_str) free(base64_str);
    } else SC_LOG_E("CANFD Tx", "Failed Allocate Memory For Random String");

    /* Случайная задержка */
    vTaskDelay(pdMS_TO_TICKS(generate_random_int(10, 100)));
    // vTaskDelay(pdMS_TO_TICKS(5000));
  }


  SC_LOG_E("CANFD Tx", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Инициализация протокола POE-CANFD */
void Init_POE_CANFD(void) {
  /* Создаем задачу автоочистки аккумулятора пакетов */
  if(xTaskCreate(canfd_cleanup_task, "CANFD  Cleanup Task", 2048, NULL, 2, NULL) != pdPASS) Fatal_Error("Init CAN FD", "Task Tx Not Created");

  /* Создаем задачу отправки CAN FD сообщений (для теста) */
  if(xTaskCreate(Task_CAN_TX, "CAN_TX", 4096, NULL, 5, NULL) != pdPASS) Fatal_Error("Init CAN FD", "Task Tx Not Created");
}
