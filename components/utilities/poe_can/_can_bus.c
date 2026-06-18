/* components/modules/can_bus.c */

#if defined(CONFIG_USE_CAN_BUS)

#include <driver/twai.h>
#include <esp_err.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../../main/main.h"
#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/system_console/system_console.h"
#include "interfaces.h"

/* ********************************************************** */
// #define TX_GPIO_NUM 2
// #define RX_GPIO_NUM 3
#define TX_GPIO_NUM      21
#define RX_GPIO_NUM      22

#define TIMEOUT_MS       2500
#define MAX_VALUE_LENGTH 1024

/* ********************************************************** */
/* ID модуля, к которому происходит обращение (0xFF - обращение ко всем модулям на шине) */
uint8_t TargetID = 0xFF;

/* Семофор для задачи обработки ошибок шины */
static SemaphoreHandle_t error_semaphore;

/* Структура хранения полученных пакетов */
typedef struct {
  uint8_t  is_full_packet; /* Признак полноты пакета */
  uint8_t  HeaderCode;     /* Код заголовка */
  uint16_t ArgumentCode;   /* Код аргумента */
  char*    value;          /* Указатель на значение */
  uint8_t  TargetID;       /* ID целевого модуля */
  uint8_t  ReturnID;       /* ID модуля куда вернуть данные */
  uint32_t timestamp;      /* Время получения последнего сообщения */
} accumulated_data_t;

/* Инициализация массива и счетчика количества записей */
accumulated_data_t accumulated_data[MAX_EXT_MODULES] = {0};
size_t             current_entries                   = 0;

/* ********************************************************** */
/* Подготавливаем идентификатор перед отправкой в CAN */
void prepare_can_identifier(const char* header, const char* argument, uint8_t TargetID, uint8_t ReturnID) {
  /* Добавляем данных в существующую записи или создаем новую */
  uint8_t free_entry_index = MAX_EXT_MODULES;
  bool    is_entry_exist   = false;

  /* Определяем индекс свободного места в массиве */
  for(size_t i = 0; i < MAX_EXT_MODULES; i++) {
    if(accumulated_data[i].timestamp == 0) { free_entry_index = i; }
  }

  if(is_entry_exist) {
    /* Создаем новую запись */
    uint8_t  HeaderCode                             = get_code_by_string(header, header_map, HEADER_MAP_SIZE);
    uint16_t ArgumentCode                           = get_code_by_string(argument, argument_map, ARGUMENT_MAP_SIZE);
    accumulated_data[free_entry_index].HeaderCode   = HeaderCode;
    accumulated_data[free_entry_index].ArgumentCode = ArgumentCode;
    accumulated_data[free_entry_index].value        = "";
    accumulated_data[free_entry_index].TargetID     = TargetID;
    accumulated_data[free_entry_index].ReturnID     = ReturnID;
    accumulated_data[free_entry_index].timestamp    = clock();
    current_entries++;
  }
}

/* ********************************************************** */
/* Передача пакета в CAN порт */
void can_print(const char* header, const char* argument, const char* value) {
  /* Проверяем входные параметры */
  if(header == NULL || argument == NULL) {
    DEBUG_PRINT(LOG_ERROR, "CAN Tx", "Invalid Input Data");
    return;
  }
  size_t value_length = value ? strlen(value) : 0;
  if(value_length > MAX_VALUE_LENGTH) {
    DEBUG_PRINT(LOG_ERROR, "CAN Tx", "Long Value");
    return;
  }

  /* Подготовка базового ID (без бита полноты пакета) */
  uint8_t  HeaderCode   = get_code_by_string(header, header_map, HEADER_MAP_SIZE);
  uint16_t ArgumentCode = get_code_by_string(argument, argument_map, ARGUMENT_MAP_SIZE);
  uint8_t  TargetID     = 0xFF; /* По умолчанию широковещательная рассылка */
  uint8_t  ReturnID     = 0xFF; /* По умолчанию ответ всем */

  /* Перебираем сохраненные пакеты для установки ID модуля получателя, ID цели для ответа */
  for(size_t i = 0; i < MAX_EXT_MODULES; i++) {
    if((accumulated_data[i].TargetID == TargetID || accumulated_data[i].TargetID == 0xFF) && accumulated_data[i].HeaderCode == HeaderCode &&
       accumulated_data[i].ArgumentCode == ArgumentCode) {
      TargetID = accumulated_data[i].TargetID;
      ReturnID = config.DevModuleID;
      break;
    }
  }

  /* Собираем базовый ID (29 Бит) (без бита полноты пакета) */
  uint32_t base_id = 0;
  base_id |= (HeaderCode & 0x03) << 26;    /* 0b____xx__________________________ Заголовок (2 Бита) */
  base_id |= (ArgumentCode & 0x3FF) << 16; /* 0b______xxxxxxxxxx________________ Аргумент (10 Бит) */
  base_id |= (TargetID & 0xFF) << 8;       /* 0b________________xxxxxxxx________ ID модуля назначения (8 Бит) */
  base_id |= (ReturnID & 0xFF) << 0;       /* 0b________________________xxxxxxxx ID модуля, к которому должны прийти ответы */

  /* Отправляем данные */
  size_t         bytes_sent = 0;
  twai_message_t tx_packet;
  while(bytes_sent < value_length) {
    /* Настройка Can ID  и фрейма */
    memset(&tx_packet, 0, sizeof(twai_message_t));
    bool   is_last_frame       = (value_length - bytes_sent) <= 8;
    size_t chunk_size          = is_last_frame ? (value_length - bytes_sent) : 8;
    tx_packet.identifier       = base_id | (is_last_frame << 28);
    tx_packet.data_length_code = chunk_size;
    tx_packet.extd             = 1;                           /* Флаг расширенного идентификатора */
    tx_packet.rtr              = (value_length == 0) ? 1 : 0; /* 0 - сообщение с данными, 1 - сообщение является запросом */
    tx_packet.ss               = 0;                           /* Не используется для передачи */
    tx_packet.self             = 0;                           /* Не используется для передачи */
    tx_packet.dlc_non_comp     = !is_last_frame;
    memcpy(tx_packet.data, value + bytes_sent, chunk_size);

    /* Попытки отправки */
    esp_err_t err = ESP_FAIL;
    for(int attempt = 0; attempt < 3 && err != ESP_OK; attempt++) {
      if(xSemaphoreTake(error_semaphore, pdMS_TO_TICKS(0)) == pdTRUE) {
        xSemaphoreGive(error_semaphore);
        DEBUG_PRINT(LOG_ERROR, "CAN Tx", "Transmission Halted");
        return;
      }
      err = twai_transmit(&tx_packet, pdMS_TO_TICKS(10));
      if(!is_last_frame) vTaskDelay(pdMS_TO_TICKS(5));
      if(err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(25));
    }

    if(err != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "CAN Tx", "Failed to send after 3 attempts (error: %d)", err);
      return;
    }

    bytes_sent += chunk_size;
  }

  /* Удаляем данные после отправки из массива сообщений */
  for(size_t i = 0; i < MAX_EXT_MODULES; i++) {
    if(accumulated_data[i].HeaderCode == HeaderCode && accumulated_data[i].ArgumentCode == ArgumentCode) {
      free(accumulated_data[i].value);
      memset(&accumulated_data[i], 0, sizeof(accumulated_data_t));
      current_entries--;
    }
  }
  DEBUG_PRINT(LOG_INFO, "CAN Tx", "ID %08X, H: %s, A: %s, Len: %d", base_id, header, argument, value_length);
}


/* ********************************************************** */
/* Задача работы CAN на прием */
static void Task_CAN_RX(void* arg) {
  while(1) {
    twai_message_t rx_packet = {0};
    esp_err_t      status    = twai_receive(&rx_packet, pdMS_TO_TICKS(100));
    if(status == ESP_OK) {
      /* Разбираем идентификатор (29 Бит) */
      uint32_t identifier     = rx_packet.identifier;
      uint8_t  is_full_packet = (identifier >> 28) & 0x01;  /* 0bx____________________________ Полный пакета - 1 (1 Бита) */
      uint8_t  HeaderCode     = (identifier >> 26) & 0x03;  /* 0b_xx__________________________ Заголовок (2 Бита) */
      uint16_t ArgumentCode   = (identifier >> 16) & 0x3FF; /* 0b___xxxxxxxxxx________________ Аргумент (10 Бит) */
      uint8_t  TargetID       = (identifier >> 8) & 0xFF;   /* 0b_____________xxxxxxxx________ ID целевого модуля (8 Бит) */
      uint8_t  ReturnID       = identifier & 0xFF;          /* 0b_____________________xxxxxxxx ID модуля, которому нужно ответить (8 Бит)
                                                             */

      /* Проверка адресации */
      if(TargetID != config.DevModuleID && TargetID != 0xFF) continue;

      /* Обработка данных пакета */
      char packet_data[9] = {0};
      if(rx_packet.data_length_code > 0 && rx_packet.data_length_code <= 8) {
        memcpy(packet_data, rx_packet.data, rx_packet.data_length_code);
        packet_data[rx_packet.data_length_code] = '\0';
      }

      /* Поиск и обработка записи */
      size_t entry_idx = MAX_EXT_MODULES;
      bool   found     = false;
      for(size_t i = 0; i < MAX_EXT_MODULES; i++) {
        if(accumulated_data[i].HeaderCode == HeaderCode && accumulated_data[i].ArgumentCode == ArgumentCode &&
           accumulated_data[i].TargetID == TargetID) {
          entry_idx = i;
          found     = true;
          break;
        }
        if(entry_idx == MAX_EXT_MODULES && accumulated_data[i].timestamp == 0) { entry_idx = i; }
      }

      /* Обновляем или создание записи */
      if(found) {
        /* Обновление существующей записи */
        if(accumulated_data[entry_idx].value) {
          size_t new_len = strlen(accumulated_data[entry_idx].value) + strlen(packet_data);
          if(new_len < MAX_VALUE_LENGTH) {
            char* new_val = realloc(accumulated_data[entry_idx].value, new_len + 1);
            if(new_val) {
              accumulated_data[entry_idx].value = new_val;
              strcat(accumulated_data[entry_idx].value, packet_data);
            }
          }
        }
      } else if(entry_idx < MAX_EXT_MODULES) {
        /* Создание новой записи */
        accumulated_data[entry_idx] = (accumulated_data_t) {.HeaderCode     = HeaderCode,
                                                            .ArgumentCode   = ArgumentCode,
                                                            .TargetID       = TargetID,
                                                            .ReturnID       = ReturnID,
                                                            .value          = strdup(packet_data),
                                                            .timestamp      = clock(),
                                                            .is_full_packet = 0};
        current_entries++;
      }

      /* Обновляем состояния записи */
      if(entry_idx < MAX_EXT_MODULES) {
        accumulated_data[entry_idx].is_full_packet = is_full_packet;
        accumulated_data[entry_idx].timestamp      = clock();
      }

      /* Обрабатываем полный пакет */
      if(is_full_packet && entry_idx < MAX_EXT_MODULES) {
        const char* header   = get_string_by_code(accumulated_data[entry_idx].HeaderCode, header_map, HEADER_MAP_SIZE);
        const char* argument = get_string_by_code(accumulated_data[entry_idx].ArgumentCode, argument_map, ARGUMENT_MAP_SIZE);
        const char* value    = accumulated_data[entry_idx].value ? accumulated_data[entry_idx].value : "{}";

        if(!header || !argument) {
          DEBUG_PRINT(LOG_ERROR, "CAN Rx", "Invalid Header/Argument Code");
        } else {
          DEBUG_PRINT(LOG_DEBUG, "CAN Rx", "%s | %s | %s", header, argument, value);

          /* Маршрутизация сообщений */
          // if(strcmp(header, "GET") == 0) {
          //   ParserGET(IFACE_CAN_PORT, argument, value);
          // } else if(strcmp(header, "SET") == 0) {
          //   ParserSET(IFACE_CAN_PORT, argument, value);
          // } else if(strcmp(header, "OK!") == 0) {
          //   ParserOK(IFACE_CAN_PORT, argument, value);
          // } else if(strcmp(header, "ER!") == 0) {
          //   ParserER(IFACE_CAN_PORT, argument, value);
          // } else {
          //   debug_print(LOG_ERROR, "Header", "Don't Exist");
          // }
        }

        /* Очистка обработанной записи */
        if(accumulated_data[entry_idx].value) { free(accumulated_data[entry_idx].value); }
        memset(&accumulated_data[entry_idx], 0, sizeof(accumulated_data_t));
        current_entries--;
      }
    } else if(status != ESP_ERR_TIMEOUT) {
      DEBUG_PRINT(LOG_ERROR, "CAN Rx", "Receive Error: %d", status);
    }

    /* Очищаем устаревшие записи */
    uint32_t now = clock();
    for(size_t i = 0; i < MAX_EXT_MODULES; i++) {
      if(accumulated_data[i].timestamp != 0 && (now - accumulated_data[i].timestamp) > TIMEOUT_MS) {
        if(accumulated_data[i].value) { free(accumulated_data[i].value); }
        memset(&accumulated_data[i], 0, sizeof(accumulated_data_t));
        current_entries--;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  DEBUG_PRINT(LOG_ERROR, "CAN", "Task Stopped");
  vTaskDelete(NULL);
}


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
    /* Генерируем случайное сообщение и отправляем в порт */
    memset(&tx_packet, 0, sizeof(can_message_t));
    int index_header = generate_random_int(0, HEADER_MAP_SIZE - 1);
    snprintf(tx_packet.header, sizeof(tx_packet.header), "%s", header_map[index_header].arg_str);
    int index_argument = generate_random_int(0, ARGUMENT_MAP_SIZE - 1);
    snprintf(tx_packet.argument, sizeof(tx_packet.argument), "%s", argument_map[index_argument].arg_str);
    // int value_size = generate_random_int(0, 16);
    int value_size = 16;
    esp_fill_random(tx_packet.value, value_size);
    can_print(tx_packet.header, tx_packet.argument, tx_packet.value);

    /* Задержка перед следующей отправкой */
    vTaskDelay(pdMS_TO_TICKS(5000));
  }

  DEBUG_PRINT(LOG_ERROR, "CAN Tx", "Task Stopped");
  vTaskDelete(NULL);
}


/* Задача контроля CAN шины */
static void Task_CAN_Error_Handler(void* arg) {
  while(1) {
    uint32_t alerts;
    if(twai_read_alerts(&alerts, portMAX_DELAY) == ESP_OK) {
      if(alerts & TWAI_ALERT_ABOVE_ERR_WARN) { DEBUG_PRINT(LOG_ERROR, "Task CAN Error", "Surpassed Error Warning Limit"); }

      if(alerts & TWAI_ALERT_ERR_PASS) { DEBUG_PRINT(LOG_ERROR, "Task CAN Error", "Entered Error Passive State"); }

      if(alerts & TWAI_ALERT_BUS_OFF) {
        DEBUG_PRINT(LOG_ERROR, "Task CAN Error", "Bus Off State Detected");
        twai_initiate_recovery(); /* Необходимо 128 появлений сигнала шина свободна */
        xSemaphoreGive(error_semaphore);
      }

      if(alerts & TWAI_ALERT_BUS_RECOVERED) { DEBUG_PRINT(LOG_INFO, "Task CAN Error", "Bus Recovered"); }
    } else {
      DEBUG_PRINT(LOG_ERROR, "Task CAN Error", "Read Alerts");
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}


/* ********************************************************** */
/* Инициализация порта CAN */
void Init_CAN_Port(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size < 2048) { fatal_error("Init CAN", "Invalid Input Data"); }

  /* Устанавливаем конфигурацию драйвера и запускаем порт TWAI_MODE_NO_ACK TWAI_MODE_NORMAL */
  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(TX_GPIO_NUM, RX_GPIO_NUM, TWAI_MODE_NORMAL);
  twai_timing_config_t  t_config = TWAI_TIMING_CONFIG_1MBITS();
  twai_filter_config_t  f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  twai_handle_t         twai_bus_0;
  g_config.controller_id = 0;
  if(twai_driver_install_v2(&g_config, &t_config, &f_config, &twai_bus_0) != ESP_OK) { fatal_error("Init CAN", "Driver Not Installed"); }
  if(twai_start_v2(twai_bus_0) != ESP_OK) { fatal_error("Init CAN", "Driver Not Started"); }

  /* Создаем задачу обработки ошибок */
  error_semaphore = xSemaphoreCreateBinary();
  if(xTaskCreate(Task_CAN_Error_Handler, "CAN Error Handler", task_size, NULL, priority, NULL) != pdPASS) {
    fatal_error("Init CAN", "Error Handler Task Not Created");
  }

  /* Создаем задачи для приема и передачи */
  if(xTaskCreate(Task_CAN_RX, "Task CAN Rx", task_size, NULL, priority, NULL) != pdPASS) { fatal_error("Init CAN", "Task Rx Not Created"); }

  if(xTaskCreate(Task_CAN_TX, "Task CAN Tx", task_size, NULL, priority, NULL) != pdPASS) { fatal_error("Init CAN", "Task Tx Not Created"); }

  /* Отправляем запрос на получение всех модулей на шине CAN */
  can_print("GET", "ModInfo", "");

  DEBUG_PRINT(LOG_INFO, "Init CAN", "");
}

#endif
