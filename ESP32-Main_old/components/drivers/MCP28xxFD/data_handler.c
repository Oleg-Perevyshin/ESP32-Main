/* components/can_bus/driver_mcp28xxfd/data_handler.h */
#include "driver.h"

#if defined(CONFIG_USE_MCP2518FD)

#include <driver/gpio.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>
#include <time.h>

#include "../../main/main.h"
#include "../common/common.h"
#include "../core/file_storage/file_storage.h"
#include "../core/system_console/system_console.h"
#include "../drivers/MCP28xxFD/driver.h"
#include "../drivers/MCP28xxFD/register.h"
#include "mbedtls/base64.h"

#define TIMEOUT_MS       1000
#define MAX_VALUE_LENGTH 1024

/* ********************************************************** */
/* ID модуля, к которому происходит обращение (0xFF - обращение ко всем модулям на шине) */
uint8_t TargetID = 0xFF;

/* ********************************************************** */
/* Инициализация массива и счетчика количества записей */
typedef struct {
  uint8_t  is_full_packet; /* Признак полноты пакета */
  uint8_t  HeaderCode;     /* Код заголовка */
  uint16_t ArgumentCode;   /* Код аргумента */
  uint8_t* data;           /* Бинарные данные */
  size_t   data_len;       /* Длина данных в байтах */
  size_t   data_capacity;  /* Выделенная память */
  uint8_t  TargetID;       /* ID целевого модуля */
  uint8_t  ReturnID;       /* ID модуля куда вернуть данные */
  uint32_t created_at;     /* Время создания сообщения */
  uint32_t timestamp;      /* Время получения последнего сообщения */
} accumulated_data_t;
accumulated_data_t accumulated_data[MAX_MODULES] = {0};
size_t             current_entries               = 0;

/* ********************************************************** */
/* Семафор для работы прерывания */
SemaphoreHandle_t CANFD_Int_Semaphore;

/* Глобальная переменная для хранения SPI дескриптора */
spi_device_handle_t CANFD_SPI_Handle = NULL;

/* Хэндлер семафора для MCP2518FD модуля */
SemaphoreHandle_t CANFD_SPI_SemaphoreHandler;

typedef struct {
  uint8_t            module_id;
  uint8_t            source_request;
  esp_timer_handle_t timer;
} upgrade_t;
upgrade_t upgrade;

/* Ответ на запрос о начале обновления прошивки (размер полезных данных в кадре) */
typedef struct {
  uint8_t PayloadSize;
} fdcan_module_upgrade_preparation_t;

/* Структура данных с текущим номером кадра во время обновления прошивки */
typedef struct {
  uint32_t FrameIndex; /* Номер текущего кадра */
} fdcan_module_current_frame_t;

/* Переменная для работы с обновлением прошивки */
static FILE*    firmware_file                     = NULL;
static size_t   firmware_payload                  = 0;
static size_t   firmware_offset                   = 0;
static size_t   firmware_total_len                = 0;
static uint8_t  firmware_progress_percent         = 0;
static uint32_t firmware_frame_index              = 0;
static uint32_t firmware_er_upgrade_retry_counter = 0;

// Создаем таймер один раз при инициализации
void init_upgrade_timer(void);
void start_upgrade_timer(uint32_t timeout_ms);
void reset_upgrade_timer(uint32_t timeout_ms);
void stop_upgrade_timer(void);
void delete_upgrade_timer(void);

/* Подготавливаем идентификатор перед отправкой в CAN FD */
void prepare_can_identifier(const char* header, const char* argument, uint8_t TargetID, uint8_t ReturnID) {
  /* Добавляем данных в существующую записи или создаем новую */
  uint8_t  HeaderCode   = get_code_by_string(header, header_map, HEADER_MAP_SIZE);
  uint16_t ArgumentCode = get_code_by_string(argument, argument_map, ARGUMENT_MAP_SIZE);

  /* Ищем существующую запись */
  size_t entry_idx      = MAX_MODULES;
  for(size_t i = 0; i < MAX_MODULES; i++) {
    if(accumulated_data[i].created_at != 0 && accumulated_data[i].HeaderCode == HeaderCode && accumulated_data[i].ArgumentCode == ArgumentCode) {
      entry_idx = i;
      break;
    }
  }

  /* Если не нашли - ищем свободную ячейку */
  if(entry_idx == MAX_MODULES) {
    for(size_t i = 0; i < MAX_MODULES; i++) {
      if(accumulated_data[i].created_at == 0) {
        entry_idx = i;
        break;
      }
    }
  }

  if(entry_idx == MAX_MODULES) {
    DEBUG_PRINT(LOG_ERROR, "CAN Create Entry", "No free slots");
    return;
  }

  /* Создаем/обновляем запись */
  accumulated_data_t* entry = &accumulated_data[entry_idx];


  /* Если это новая запись, инициализируем */
  if(entry->created_at == 0) {
    entry->HeaderCode     = HeaderCode;
    entry->ArgumentCode   = ArgumentCode;
    entry->TargetID       = TargetID;
    entry->ReturnID       = ReturnID;
    entry->created_at     = clock();
    entry->timestamp      = clock();
    entry->is_full_packet = 0;
    entry->data_len       = 0;
    entry->data_capacity  = 0;
    entry->data           = NULL;

    current_entries++;
    DEBUG_PRINT(LOG_DEBUG, "CAN Create Entry", "New entry %zu: H=%s, A=%s, TID=%d, RID=%d", entry_idx, header, argument, TargetID, ReturnID);
  } else {
    /* Обновляем существующую */
    entry->TargetID  = TargetID;
    entry->ReturnID  = ReturnID;
    entry->timestamp = clock();

    DEBUG_PRINT(LOG_DEBUG, "CAN Create Entry", "Updated entry %zu", entry_idx);
  }
}
/* ********************************************************** */
/* Передача пакета в CAN FD порт */
/* ********************************************************** */
/* Передача пакета в CAN FD порт */
void can_print(const char* header, const char* argument, const uint8_t* value, size_t value_length) {
  /* Валидация входных данных */
  if(!header || !argument) {
    DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Invalid Input Data");
    return;
  }

  /* Ограничение по размеру: MAX_MODULES * 128 байт (рассчитывается динамически) */
  if(value_length > (MAX_MODULES * 128)) {
    DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Value too long: %zu > %zu", value_length, MAX_MODULES * 128);
    return;
  }

  /* Получаем коды заголовка и аргумента */
  const uint8_t  HeaderCode   = get_code_by_string(header, header_map, HEADER_MAP_SIZE);
  const uint16_t ArgumentCode = get_code_by_string(argument, argument_map, ARGUMENT_MAP_SIZE);

  /* Ищем TargetID и ReturnID по заголовку и аргументу */
  uint8_t TargetID            = 0xFF; /* По умолчанию широковещательный */
  uint8_t ReturnID            = 0xFF; /* По умолчанию без ответа */

  /* Ищем активную запись с таким же HeaderCode и ArgumentCode */
  for(size_t i = 0; i < MAX_MODULES; i++) {
    if(accumulated_data[i].created_at != 0 && accumulated_data[i].HeaderCode == HeaderCode && accumulated_data[i].ArgumentCode == ArgumentCode) {
      TargetID = accumulated_data[i].TargetID;
      ReturnID = config.DevModuleID; /* Мы отвечаем от нашего ID */

      /* Если это ответ на запрос, используем ReturnID как получателя */
      if(strcmp(header, "OK!") == 0 || strcmp(header, "ER!") == 0) { TargetID = accumulated_data[i].ReturnID; }

      break;
    }
  }

  /* Собираем базовый ID (29 Бит) (без бита полноты пакета) */
  uint32_t base_id = 0;
  base_id |= (HeaderCode & 0x03) << 26;    /* 0b____xx__________________________ Заголовок (2 Бита) */
  base_id |= (ArgumentCode & 0x3FF) << 16; /* 0b______xxxxxxxxxx________________ Аргумент (10 Бит) */
  base_id |= (TargetID & 0xFF) << 8;       /* 0b________________xxxxxxxx________ ID модуля назначения (8 Бит) */
  base_id |= (ReturnID & 0xFF) << 0;       /* 0b________________________xxxxxxxx ID модуля, к которому должны прийти ответы */

  /* Remote frame (если length = 0) */
  if(value_length == 0) {
    CAN_TX_MSGOBJ txObj;
    memset(&txObj, 0, sizeof(txObj));

    txObj.bF.id.SID   = (base_id >> 18) & 0x7FF; /* Биты 18-28 (11 бит) */
    txObj.bF.id.EID   = base_id & 0x3FFFF;       /* Биты 0-17 (18 бит) */
    txObj.bF.id.SID11 = (base_id >> 11) & 0x1;   /* Бит 11 */

    txObj.bF.ctrl.IDE = 1;
    txObj.bF.ctrl.FDF = 0;
    txObj.bF.ctrl.BRS = 0;
    txObj.bF.ctrl.RTR = 1;
    txObj.bF.ctrl.DLC = 0;

    int8_t result     = MCP2518FD_TransmitChannelLoad(APP_TX_FIFO, &txObj, NULL, 0, true);
    if(result != 0) {
      DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Remote Load to FIFO (Result: %d)", result);
      return;
    }

    DEBUG_PRINT(LOG_DEBUG, "CAN FD Tx", "ID %08X, H: %s, A: %s, REMOTE", base_id, header, argument);
    return;
  }

  /* Data frame */
  typedef struct {
    uint32_t id;
    uint8_t  data[64];
    uint8_t  dlc;
  } CanFrame;

  CanFrame frames[16];
  uint8_t  frame_count     = 0;
  size_t   bytes_remaining = value_length;
  size_t   offset          = 0;

  /* Формируем пакет из фреймов */
  while(bytes_remaining > 0 && frame_count < 16) {
    const bool   is_last_frame = (bytes_remaining <= 64);
    const size_t chunk_size    = is_last_frame ? bytes_remaining : 64;

    /* ID фрейма с битом полноты в последнем фрейме */
    uint32_t frame_id          = base_id;
    if(is_last_frame) { frame_id |= (1 << 28); /* Устанавливаем бит полноты пакета */ }

    frames[frame_count] = (CanFrame) {
        .id  = frame_id,
        .dlc = MCP2518FD_DataBytesToDlc(chunk_size),
    };

    memcpy(frames[frame_count].data, value + offset, chunk_size);

    frame_count++;
    offset += chunk_size;
    bytes_remaining -= chunk_size;
  }

  /* Детальная диагностика состояния CAN FD */
  CAN_ERROR_STATE errorState;
  uint8_t         tec = 0, rec = 0;
  if(MCP2518FD_ErrorCountStateGet(&tec, &rec, &errorState) == 0) {
    if(errorState & CAN_TX_BUS_OFF_STATE) {
      DEBUG_PRINT(LOG_ERROR, "CAN FD Print", "Bus-Off DETECTED! TEC:%d REC:%d State:0x%02X", tec, rec, errorState);
      Init_Driver();
      return;
    }
    if(errorState & CAN_TX_BUS_PASSIVE_STATE) { DEBUG_PRINT(LOG_WARNING, "CAN FD Print", "Tx Passive State - TEC:%d", tec); }
    if(tec > 10) { DEBUG_PRINT(LOG_WARNING, "CAN FD Print", "High TEC:%d - checking bus quality", tec); }
  }

  /* Загружаем все кадры в FIFO */
  for(uint8_t i = 0; i < frame_count; i++) {
    uint32_t           timeout = 100;
    CAN_TX_FIFO_STATUS status;

    /* Ждем пока FIFO не освободится */
    do {
      if(MCP2518FD_TransmitChannelStatusGet(APP_TX_FIFO, &status) != 0) {
        DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Failed to get FIFO status");
        return;
      }

      if(!(status & CAN_TX_FIFO_FULL)) break;

      vTaskDelay(1);
    } while(timeout-- > 0);

    if(timeout == 0) {
      DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "FIFO Full Timeout");
      MCP2518FD_TransmitChannelReset(APP_TX_FIFO);
      vTaskDelay(pdMS_TO_TICKS(10));
      return;
    }

    CAN_TX_MSGOBJ txObj;
    memset(&txObj, 0, sizeof(txObj));

    /* Устанавливаем ID фрейма */
    txObj.bF.id.SID    = (frames[i].id >> 18) & 0x7FF;
    txObj.bF.id.EID    = frames[i].id & 0x3FFFF;
    txObj.bF.id.SID11  = (frames[i].id >> 11) & 0x1;

    /* Настраиваем CAN FD */
    txObj.bF.ctrl.IDE  = 1;
    txObj.bF.ctrl.FDF  = 1;
    txObj.bF.ctrl.BRS  = 1;
    txObj.bF.ctrl.DLC  = frames[i].dlc;

    uint8_t data_bytes = MCP2518FD_DlcToDataBytes(frames[i].dlc);
    int8_t  result     = MCP2518FD_TransmitChannelLoad(APP_TX_FIFO, &txObj, frames[i].data, data_bytes, false);

    if(result != 0) {
      DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Load to FIFO FAILED (Result: %d) - SPI Error?", result);

      /* Проверяем Bus-Off состояние после ошибки загрузки */
      CAN_ERROR_STATE err_state;
      uint8_t         tec_val, rec_val;
      if(MCP2518FD_ErrorCountStateGet(&tec_val, &rec_val, &err_state) == 0) {
        if(err_state & CAN_TX_BUS_OFF_STATE) {
          DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Bus-Off after load failure! Restarting...");
          Init_Driver();
        }
      }
      return;
    }

    DEBUG_PRINT(LOG_DEBUG, "CAN FD Tx", "Frame %d/%d loaded, ID: %08X, DLC: %d", i + 1, frame_count, frames[i].id, frames[i].dlc);
  }

  /* Запускаем передачу и ожидаем завершения */
  MCP2518FD_TransmitChannelFlush(APP_TX_FIFO);

  uint32_t start_time      = xTaskGetTickCount();
  bool     transmission_ok = false;

  while((xTaskGetTickCount() - start_time) < pdMS_TO_TICKS(250)) {
    CAN_TX_FIFO_STATUS status;

    if(MCP2518FD_TransmitChannelStatusGet(APP_TX_FIFO, &status) != 0) {
      DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Failed to read status");
      break;
    }

    if(status & CAN_TX_FIFO_EMPTY) {
      transmission_ok = true;
      DEBUG_PRINT(LOG_DEBUG, "CAN FD Tx", "ID %08X, H: %s, A: %s, L=%zu", base_id, header, argument, value_length);
      break;
    }

    if(status & CAN_TX_FIFO_ERROR) {
      DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "FIFO error detected");
      MCP2518FD_TransmitChannelReset(APP_TX_FIFO);
      break;
    }

    vTaskDelay(1);
  }

  /* Обработка ошибок передачи */
  if(!transmission_ok) {
    if(MCP2518FD_ErrorStateGet(&errorState) == 0) {
      const char* state_str = "Unknown";
      if(errorState == CAN_TX_BUS_OFF_STATE) state_str = "Bus-Off";
      else if(errorState == CAN_TX_BUS_PASSIVE_STATE) state_str = "Tx Passive";
      else if(errorState == CAN_RX_BUS_PASSIVE_STATE) state_str = "Rx Passive";

      DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Failed! State: 0x%02X (%s)", errorState, state_str);

      uint8_t tec, rec;
      if(MCP2518FD_ErrorCountStateGet(&tec, &rec, &errorState) == 0) { DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "TEC: %d, REC: %d", tec, rec); }
    }

    /* Автоматическое восстановление при Bus-Off */
    if(errorState == CAN_TX_BUS_OFF_STATE) {
      DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Bus-Off Detected! Restarting");
      Init_Driver();
    }
  }
}

CAN_BITTIME_SETUP selectedBitTime = CAN_1000K_4M;

/* Обработчик прерывания CAN FD */
static void IRAM_ATTR mcp2518fd_int_handler(void* arg) {
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;
  xSemaphoreGiveFromISR(CANFD_Int_Semaphore, &xHigherPriorityTaskWoken);
  if(xHigherPriorityTaskWoken) portYIELD_FROM_ISR();
}

/* Задача обработки событий */
static void Task_CAN_EventsHandle(void* arg) {
  CAN_MODULE_EVENT   canEvents;
  CAN_RX_MSGOBJ      rxObj;
  uint8_t            rxData[64];
  CAN_RX_FIFO_STATUS fifo_status;

  TickType_t       lastHealthCheck     = xTaskGetTickCount();
  const TickType_t healthCheckInterval = pdMS_TO_TICKS(1000);

  while(1) {
    if(xSemaphoreTake(CANFD_Int_Semaphore, portMAX_DELAY) == pdTRUE) {
      if(MCP2518FD_ModuleEventGet(&canEvents) != 0) continue;

      /* Прием сообщения */
      if(canEvents & CAN_RX_EVENT) {
        while(1) {
          if(MCP2518FD_ReceiveChannelStatusGet(APP_RX_FIFO, &fifo_status) != 0) break;
          if(!(fifo_status & CAN_RX_FIFO_NOT_EMPTY)) break;
          if(MCP2518FD_ReceiveMessageGet(APP_RX_FIFO, &rxObj, rxData, sizeof(rxData)) != 0) break;

          /* Разбираем идентификатор */
          uint32_t id  = rxObj.bF.ctrl.IDE ? ((uint32_t) rxObj.bF.id.SID << 18) | rxObj.bF.id.EID : (uint32_t) rxObj.bF.id.SID;
          uint8_t  dlc = MCP2518FD_DlcToDataBytes(rxObj.bF.ctrl.DLC);
          if(dlc > 64) dlc = 64;                        /* Защита от переполнения */
          DEBUG_PRINT(LOG_DEBUG, "CAN FD Rx", "ID: %08X, data length: %d, DLC: %d", id, dlc, rxObj.bF.ctrl.DLC);
          uint8_t  is_full_packet = (id >> 28) & 0x01;  /* 0bx____________________________ Полный пакета - 1 (1 Бита) */
          uint8_t  HeaderCode     = (id >> 26) & 0x03;  /* 0b_xx__________________________ Заголовок (2 Бита) */
          uint16_t ArgumentCode   = (id >> 16) & 0x3FF; /* 0b___xxxxxxxxxx________________ Аргумент (10 Бит) */
          uint8_t  TargetID       = (id >> 8) & 0xFF;   /* 0b_____________xxxxxxxx________ ID целевого модуля (8 Бит) */
          uint8_t  ReturnID       = id & 0xFF;          /* 0b_____________________xxxxxxxx ID модуля, которому нужно ответить (8 Бит) */

          /* Проверяем ID назначения, если не нам - пропускаем пакет */
          if(TargetID != config.DevModuleID && TargetID != 0xFF) continue;

          /* Получаем данные */
          uint8_t packet_data[65] = {0};
          size_t  copy_len        = (dlc < 64) ? dlc : 64;
          memcpy(packet_data, rxData, copy_len);
          // packet_data[copy_len]  = '\0';

          /* Ищем существующую запись и первую подходящую пустую ячейку */
          size_t entry_idx       = MAX_MODULES;
          size_t empty_entry_idx = MAX_MODULES;
          bool   found           = false;
          for(size_t i = 0; i < MAX_MODULES; i++) {
            if(accumulated_data[i].created_at != 0 && accumulated_data[i].HeaderCode == HeaderCode && accumulated_data[i].ArgumentCode == ArgumentCode) {
              entry_idx = i;
              found     = true;
              break;
            }
            if(accumulated_data[i].created_at == 0 && empty_entry_idx == MAX_MODULES) empty_entry_idx = i;
          }
          if(!found && empty_entry_idx != MAX_MODULES) { entry_idx = empty_entry_idx; }

          /* Обработка данных */
          if(entry_idx < MAX_MODULES) {
            if(found) {
              /* Дозапись в существующий буфер */
              accumulated_data_t* entry = &accumulated_data[entry_idx];

              /* Проверяем, достаточно ли места */
              size_t new_len            = entry->data_len + dlc;
              if(new_len > entry->data_capacity) {
                /* Перевыделяем память с запасом */
                size_t   new_capacity = new_len + 32; /* +32 байта запаса */
                uint8_t* new_data     = realloc(entry->data, new_capacity);
                if(!new_data) {
                  DEBUG_PRINT(LOG_ERROR, "CAN FD", "realloc failed");
                  continue;
                }
                entry->data          = new_data;
                entry->data_capacity = new_capacity;
              }

              /* Копируем новые данные */
              memcpy(entry->data + entry->data_len, rxData, dlc);
              entry->data_len = new_len;
              DEBUG_PRINT(LOG_DEBUG, "CAN FD Rx", "Appended %d bytes, total: %zu", dlc, entry->data_len);

            } else {
              /* Создаем новую запись */
              accumulated_data_t* entry = &accumulated_data[entry_idx];

              entry->data_len           = dlc;
              entry->data_capacity      = dlc + 32; /* Запас */
              entry->data               = malloc(entry->data_capacity);

              if(!entry->data) {
                DEBUG_PRINT(LOG_ERROR, "CAN FD", "malloc failed");
                memset(entry, 0, sizeof(accumulated_data_t));
                continue;
              }

              memcpy(entry->data, rxData, dlc);

              *entry = (accumulated_data_t) {
                  .HeaderCode     = HeaderCode,
                  .ArgumentCode   = ArgumentCode,
                  .data           = entry->data, /* Уже выделено */
                  .data_len       = dlc,
                  .data_capacity  = entry->data_capacity,
                  .TargetID       = TargetID,
                  .ReturnID       = ReturnID,
                  .created_at     = clock(),
                  .timestamp      = clock(),
                  .is_full_packet = 0,
              };

              current_entries++;
              DEBUG_PRINT(LOG_DEBUG, "CAN FD Rx", "New entry %zu, len: %zu", entry_idx, dlc);
            }

            /* Обновляем состояние */
            accumulated_data[entry_idx].is_full_packet = is_full_packet;
            accumulated_data[entry_idx].timestamp      = clock();
          }

          /* Если пакет полный - обрабатываем */
          if(is_full_packet && entry_idx < MAX_MODULES) {
            accumulated_data_t* entry = &accumulated_data[entry_idx];

            const char* header        = get_string_by_code(entry->HeaderCode, header_map, HEADER_MAP_SIZE);
            const char* argument      = get_string_by_code(entry->ArgumentCode, argument_map, ARGUMENT_MAP_SIZE);

            if(!header || !argument) {
              DEBUG_PRINT(LOG_ERROR, "CAN FD", "Invalid codes");
            } else {
              DEBUG_PRINT(LOG_DEBUG, "CAN FD Process", "%s | %s | Len: %zu | ReturnID: %d | TargetID: %d", header, argument, entry->data_len, ReturnID,
                          TargetID);

              if(strcmp(argument, "ModuleInfo") == 0) {
                cJSON* root = cJSON_Parse((const char*) entry->data);
                if(!root) { goto cleanup_module_info; }
                cJSON* ModulePort = cJSON_GetObjectItem(root, "ModulePort");
                cJSON* ModuleID   = cJSON_GetObjectItem(root, "ModuleID");
                cJSON* ModuleSN   = cJSON_GetObjectItem(root, "ModuleSN");
                cJSON* ModuleName = cJSON_GetObjectItem(root, "ModuleName");
                cJSON* ModuleFW   = cJSON_GetObjectItem(root, "ModuleFW");
                if(ModulePort && cJSON_IsNumber(ModulePort) && ModuleID && cJSON_IsNumber(ModuleID) && ModuleSN && cJSON_IsString(ModuleSN) && ModuleName &&
                   cJSON_IsString(ModuleName) && ModuleFW && cJSON_IsNumber(ModuleFW)) {
                  add_module_to_list(ModulePort->valueint, ModuleID->valueint, ModuleSN->valuestring, ModuleName->valuestring, ModuleFW->valueint);
                }
              cleanup_module_info:
                if(root) cJSON_Delete(root);
                if(entry->data) { free(entry->data); }
                memset(entry, 0, sizeof(accumulated_data_t));
                current_entries--;
                continue;
              }

              /* Ключевой момент: преобразуем base64 в бинарные */
              char* base64_str = NULL;
              if(entry->data_len > 0) {
                /* Вычисляем размер для base64: (data_len + 2) / 3 * 4 + 1 */
                size_t base64_len = ((entry->data_len + 2) / 3) * 4 + 1;
                base64_str        = malloc(base64_len);

                if(base64_str) {
                  size_t output_len = 0;
                  int    ret        = mbedtls_base64_encode((unsigned char*) base64_str, base64_len, &output_len, entry->data, entry->data_len);

                  if(ret == 0) {
                    base64_str[output_len] = '\0';
                    DEBUG_PRINT(LOG_DEBUG, "CAN FD", "Base64 encoded: %s", base64_str);
                  } else {
                    DEBUG_PRINT(LOG_ERROR, "CAN FD", "Base64 encode failed: %d", ret);
                    free(base64_str);
                    base64_str = strdup("{}"); /* Fallback */
                  }
                }
              } else {
                base64_str = strdup("{}");
              }

              const char* module_sn = get_module_sn_by_id(ReturnID);
              DEBUG_PRINT(LOG_DEBUG, "CAN RX", "Sn: %s", module_sn);

              if(!base64_str) {
                DEBUG_PRINT(LOG_ERROR, "CAN FD", "Failed to prepare base64");
              } else {
                /* Передаем base64 строку в парсеры */
                if(strcmp(header, "GET") == 0) {
                  ParserGET(module_sn, CAN_PORT, argument, base64_str);
                } else if(strcmp(header, "SET") == 0) {
                  if(strcmp(argument, "UpgradeStart") == 0) FDCAN_SET_UpgradeStart();
                  else ParserSET(module_sn, CAN_PORT, argument, base64_str);
                } else if(strcmp(header, "OK!") == 0) {
                  if(strcmp(argument, "UpgradeStart") == 0) FDCAN_OK_UpgradeStart(entry->data, entry->ReturnID);
                  else if(strcmp(argument, "UpgradeProcess") == 0) FDCAN_OK_UpgradeProcess(entry->data, entry->ReturnID);
                  else if(strcmp(argument, "UpgradeCompleted") == 0) FDCAN_OK_UpgradeCompleted(entry->ReturnID);
                  else ParserOK(module_sn, CAN_PORT, argument, base64_str);
                } else if(strcmp(header, "ER!") == 0) {
                  if(strcmp(argument, "UpgradeProcess") == 0) FDCAN_ER_UpgradeProcess(entry->data, entry->ReturnID);
                  else if(strcmp(argument, "UpgradeError") == 0) FDCAN_ER_UpgradeError(entry->ReturnID);
                  else if(strcmp(argument, "UpgradeCompleted") == 0) FDCAN_ER_UpgradeCompleted(entry->ReturnID);
                  else if(strcmp(argument, "CheckApp") == 0) FDCAN_ER_CheckApp(entry->ReturnID);
                  else ParserER(module_sn, CAN_PORT, argument, base64_str);
                }

                free(base64_str);
              }
            }

            /* Освобождаем память записи */
            if(entry->data) { free(entry->data); }
            memset(entry, 0, sizeof(accumulated_data_t));
            current_entries--;
          }
        }
        MCP2518FD_ReceiveChannelEventOverflowClear(APP_RX_FIFO);
        MCP2518FD_ModuleEventClear(CAN_RX_EVENT);
      }

      /* Обработка ошибок */
      if(canEvents & (CAN_RX_OVERFLOW_EVENT | CAN_BUS_ERROR_EVENT | CAN_SYSTEM_ERROR_EVENT)) {
        CAN_ERROR_STATE errorState;
        uint8_t         tec, rec;
        CAN_ECC_EVENT   ecc;

        if(canEvents & CAN_RX_OVERFLOW_EVENT) {
          DEBUG_PRINT(LOG_ERROR, "CAN FD EventsHandle", "Rx FIFO Overflow DETECTED!");
          if(MCP2518FD_ReceiveChannelReset(APP_RX_FIFO) == 0) { DEBUG_PRINT(LOG_INFO, "CAN FD EventsHandle", "Rx FIFO Reset OK"); }
        }

        /* Проверка Bus-Off (самая критичная ошибка) */
        /* Проверка Bus-Off (самая критичная ошибка) */
        if(MCP2518FD_ErrorStateGet(&errorState) == 0 && (errorState & CAN_TX_BUS_OFF_STATE)) {
          uint8_t tec, rec;
          if(MCP2518FD_ErrorCountStateGet(&tec, &rec, &errorState) == 0) {
            DEBUG_PRINT(LOG_ERROR, "CAN FD EventsHandle", "CRITICAL: Bus-Off DETECTED! TEC:%d REC:%d - Full Reset", tec, rec);
          } else {
            DEBUG_PRINT(LOG_ERROR, "CAN FD EventsHandle", "CRITICAL: Bus-Off DETECTED - Full Reset");
          }

          /* Принудительный сброс FIFO и полная переинициализация */
          MCP2518FD_TransmitChannelReset(APP_TX_FIFO);
          MCP2518FD_ReceiveChannelReset(APP_RX_FIFO);
          MCP2518FD_ModuleEventClear(CAN_ALL_EVENTS);

          vTaskDelay(pdMS_TO_TICKS(100));
          Init_Driver();
          continue;
        }

        /* Проверка счетчиков ошибок */
        if(MCP2518FD_ErrorCountStateGet(&tec, &rec, &errorState) == 0 && (tec > 0 || rec > 0 || errorState > 0)) {
          DEBUG_PRINT(LOG_DEBUG, "CAN FD EventsHandle", "TEC: %d, REC: %d, State: 0x%02X | %s%s", tec, rec, errorState,
                      errorState & CAN_RX_BUS_PASSIVE_STATE ? " Rx Passive" : "", errorState & CAN_TX_BUS_PASSIVE_STATE ? " Tx Passive" : "");
        }

        /* Проверка ошибок ECC */
        if(MCP2518FD_EccEventGet(&ecc) == 0 && ecc && MCP2518FD_EccEventClear(ecc) != 0) { DEBUG_PRINT(LOG_ERROR, "CAN FD EventsHandle", "ECC: 0x%02X", ecc); }
      }

      /* Очистка событий */
      MCP2518FD_ModuleEventClear(canEvents);
    }

    /* Удаляем устаревшие записи - исправленная версия */
    for(size_t i = 0; i < MAX_MODULES; i++) {
      if(accumulated_data[i].created_at != 0 && (clock() - accumulated_data[i].created_at) > TIMEOUT_MS) {
        if(accumulated_data[i].data) { free(accumulated_data[i].data); }
        memset(&accumulated_data[i], 0, sizeof(accumulated_data_t));
        current_entries--;
      }
    }

    /* Периодическая проверка здоровья (раз в healthCheckInterval) */
    TickType_t currentTime = xTaskGetTickCount();
    if(currentTime - lastHealthCheck >= healthCheckInterval) {
      lastHealthCheck = currentTime;
      /* Проверка состояния FIFO */
      CAN_RX_FIFO_STATUS status;
      if(MCP2518FD_ReceiveChannelStatusGet(APP_RX_FIFO, &status) == 0) {
        if(status & CAN_RX_FIFO_OVERFLOW) {
          DEBUG_PRINT(LOG_ERROR, "CAN FD", "FIFO Overflow");
          MCP2518FD_ReceiveChannelReset(APP_RX_FIFO);
        }
      }

      /* Проверка режима работы */
      CAN_OPERATION_MODE mode = MCP2518FD_GetOperationMode();
      if(mode != CAN_NORMAL_MODE) DEBUG_PRINT(LOG_ERROR, "CAN FD", "Invalid Mode: %d", mode);
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }

  DEBUG_PRINT(LOG_ERROR, "CAN FD EventsHandle", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Режимы работы FDCAN */
typedef enum {
  FDCAN_IDLE_TASK = 1, /* Пустой цикл */
  UPGRADE_TIMEOUT = 2
} fdcan_mode_task_t;
static fdcan_mode_task_t flag_fdcan_task = FDCAN_IDLE_TASK;
/* Генерация и отправка случайных данных */
// static void Task_CAN_TX(void* arg) {
//   /* Структура сообщения */
//   typedef struct {
//     char header[6];               /* Заголовок */
//     char argument[33];            /* Аргумент */
//     char value[MAX_VALUE_LENGTH]; /* Значение */
//   } can_message_t;
//   can_message_t tx_packet = {0};
//   uint8_t       flag      = 0;
//   while(1) {
//     if(flag == 0) {
//       flag = 1;

//       memset(&tx_packet, 0, sizeof(can_message_t));
//       int index_header = 2;
//       snprintf(tx_packet.header, sizeof(tx_packet.header), "%s", header_map[index_header].arg_str);
//       int index_argument = 13;
//       snprintf(tx_packet.argument, sizeof(tx_packet.argument), "%s", argument_map[index_argument].arg_str);
//       int value_size = random_range(0, 64);
//       esp_fill_random(tx_packet.value, value_size);
//       prepare_can_identifier(tx_packet.header, tx_packet.argument, 0xFF, 0xFF);
//       can_print(tx_packet.header, tx_packet.argument, (const uint8_t*) tx_packet.value, value_size);

//       vTaskDelay(pdMS_TO_TICKS(500));


//       memset(&tx_packet, 0, sizeof(can_message_t));
//       index_header = 1;
//       snprintf(tx_packet.header, sizeof(tx_packet.header), "%s", header_map[index_header].arg_str);
//       index_argument = 5;
//       snprintf(tx_packet.argument, sizeof(tx_packet.argument), "%s", argument_map[index_argument].arg_str);
//       // value_size = random_range(0, 35);
//       // esp_fill_random(tx_packet.value, value_size);

//       const char* plain_text = "Hello World";
//       value_size             = strlen(plain_text);

//       char*  base64_str      = NULL;
//       size_t base64_len      = ((value_size + 2) / 3) * 4 + 1;
//       base64_str             = malloc(base64_len);
//       if(base64_str) {
//         size_t output_len = 0;
//         int    ret        = mbedtls_base64_encode((unsigned char*) base64_str, base64_len, &output_len, (const unsigned char*) plain_text, value_size);
//         if(ret == 0) base64_str[output_len] = '\0';
//         else {
//           free(base64_str);
//           base64_str = strdup("{}"); /* Fallback */
//         }
//       }
//       prepare_can_identifier(tx_packet.header, tx_packet.argument, 0xFF, 0xFF);
//       can_print(tx_packet.header, tx_packet.argument, (const uint8_t*) base64_str, base64_len);

//       free(base64_str);
//     }
//     vTaskDelay(pdMS_TO_TICKS(500));

//     // switch(flag_fdcan_task) {
//     //   case FDCAN_IDLE_TASK: break;
//     //   case UPGRADE_TIMEOUT:
//     //     // fclose(upgrade_file);
//     //     // remove(file_path);
//     //     // WEBSOCKET_PRINT(upgrade.module_id, upgrade.source_request, "ER!", "UpgradeProcess", "System", "Upgrade Timeout", NULL);
//     //     DEBUG_PRINT(LOG_ERROR, "ER!", "UpgradeProcess");
//     //     flag_fdcan_task = FDCAN_IDLE_TASK;
//     //     delete_upgrade_timer();
//     //     break;

//     //   default: flag_fdcan_task = FDCAN_IDLE_TASK; break;
//     // }

//     /* Генерируем случайное сообщение и отправляем в порт */
//     // memset(&tx_packet, 0, sizeof(can_message_t));
//     // int index_header = random_range(0, HEADER_MAP_SIZE - 1);
//     // snprintf(tx_packet.header, sizeof(tx_packet.header), "%s", header_map[index_header].arg_str);
//     // int index_argument = random_range(0, ARGUMENT_MAP_SIZE - 1);
//     // snprintf(tx_packet.argument, sizeof(tx_packet.argument), "%s", argument_map[index_argument].arg_str);
//     // int value_size = random_range(0, 16);
//     // int value_size = 75;
//     // memset(log_buf, 0, sizeof(log_buf));
//     // uint8_t log_buf[14];
//     // log_buf[0]  = (config.ICM42688Temperature >> 8) & 0xFF;
//     // log_buf[1]  = (config.ICM42688Temperature) & 0xFF;
//     // log_buf[2]  = (config.ICM42688ACCELDataX >> 8) & 0xFF;
//     // log_buf[3]  = (config.ICM42688ACCELDataX) & 0xFF;
//     // log_buf[4]  = (config.ICM42688ACCELDataY >> 8) & 0xFF;
//     // log_buf[5]  = (config.ICM42688ACCELDataY) & 0xFF;
//     // log_buf[6]  = (config.ICM42688ACCELDataZ >> 8) & 0xFF;
//     // log_buf[7]  = (config.ICM42688ACCELDataZ) & 0xFF;
//     // log_buf[8]  = (config.ICM42688GYRODataX >> 8) & 0xFF;
//     // log_buf[9]  = (config.ICM42688GYRODataX) & 0xFF;
//     // log_buf[10] = (config.ICM42688GYRODataY >> 8) & 0xFF;
//     // log_buf[11] = (config.ICM42688GYRODataY) & 0xFF;
//     // log_buf[12] = (config.ICM42688GYRODataZ >> 8) & 0xFF;
//     // log_buf[13] = (config.ICM42688GYRODataZ) & 0xFF;  // can_print(tx_packet.header, tx_packet.argument, tx_packet.value);
//     // can_print("OK!", "ModuleSrteam-1", log_buf, sizeof(log_buf));

//     /* Генерация и отправка JSON строки с данными для графиков */
//     // char json_buffer[256];
//     // snprintf(json_buffer, sizeof(json_buffer),
//     //          "["
//     //          "{\"name\":\"Roll\",\"value\":%d},"
//     //          "{\"name\":\"Pitch\",\"value\":%d},"
//     //          "{\"name\":\"Yaw\",\"value\":%d}"
//     //          "]",
//     //          random_range(-180, 180), random_range(-90, 90), random_range(-180, 180));
//     // DEBUG_PRINT("OK!", "GraphData", json_buffer);

//     /* Задержка перед следующей отправкой */
//     // vTaskDelay(pdMS_TO_TICKS(100));
//   }

//   DEBUG_PRINT(LOG_ERROR, "CAN FD Tx", "Task Stopped");
//   vTaskDelete(NULL);
// }

void Init_MCP2518FD(uint8_t priority, size_t task_size) {
  esp_err_t ret       = ESP_FAIL;

  /* Создаем семафор для прерываний */
  CANFD_Int_Semaphore = xSemaphoreCreateBinary();
  if(CANFD_Int_Semaphore == NULL) fatal_error("Init MCP2518FD", "Failed Create Semaphore");

  /* Создаем семафор для SPI */
  CANFD_SPI_SemaphoreHandler = xSemaphoreCreateBinary();
  if(CANFD_SPI_SemaphoreHandler == NULL) { fatal_error("Init MCP2518FD", "Failed Create Semaphore"); }

  /* Настройка прерываний */
  // gpio_install_isr_service(ESP_INTR_FLAG_LEVEL3);
  gpio_config_t io_conf = {
      .intr_type    = GPIO_INTR_NEGEDGE,
      .mode         = GPIO_MODE_INPUT,
      .pin_bit_mask = (1ULL << CONFIG_USE_MCP2518FD_INT_PIN),
      .pull_up_en   = GPIO_PULLUP_ENABLE,
  };
  gpio_config(&io_conf);

  /* Регистрируем и инициализируем устройство на шине */
  spi_device_interface_config_t device_config = {
      .command_bits     = 0,                           /* Количество бит (0-16) в фазе команды (только если SPI_TRANS_VARIABLE_CMD не используется) */
      .address_bits     = 0,                           /* Количество бит (0-64) в адресной фазе (только если SPI_TRANS_VARIABLE_ADDR не используется) */
      .dummy_bits       = 0,                           /* Количество фиктивных битов, вставляемых между фазой адреса и данными */
      .mode             = 0,                           /* Режим SPI (CPOL, CPHA) (0 = 0,0; 1 = 0,1; 2 = 1,0; 3 = 1,1) */
      .duty_cycle_pos   = 128,                         /* Коэффициент заполнения положительного тактового сигнала с шагом 1/256 */
      .cs_ena_pretrans  = 0,                           /* Циклы (0–16) перед транзакцией при которых пин CS будет 0 (только полудуплексный режим) */
      .cs_ena_posttrans = 0,                           /* Циклы (0–16) после транзакции при которых пин CS будет 0 */
      .clock_speed_hz   = SPI_MASTER_FREQ_10M,         /* Частота тактирования SPI */
      .input_delay_ns   = 0,                           /* Время, необходимое между подтверждением SCK и MISO (желательно указать при SCK более 8MHz) */
      .sample_point     = SPI_SAMPLING_POINT_PHASE_0,  /* Настройка точки выборки принимающего бита spi master */
      .spics_io_num     = CONFIG_USE_MCP2518FD_CS_PIN, /* Пин выбора чипа */
      .flags            = 0,                           /* SPI_DEVICE_NO_DUMMY. Побитовое ИЛИ флагов SPI_DEVICE_* */
      .queue_size       = 3,                           /* Сколько транзакций может находиться в очереди с помощью spi_device_queue_trans одновременно */
      .pre_cb           = NULL,                        /* Обратный вызов перед передачей (вызывается в контексте прерывания и должен находиться в IRAM) */
      .post_cb          = NULL,                        /* Обратный вызов после передачи (вызывается в контексте прерывания и должен находиться в IRAM) */
  };

  ret = spi_bus_add_device(CONFIG_USE_MCP2518FD_HOST, &device_config, &CANFD_SPI_Handle);
  if(ret != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Init MCP2518FD", "Failed Add Device, Code: 0x%02X", ret);
    fatal_error("Init MCP2518FD", "SPI Bus Add Device");
  }

  /* Инициализация MCP2518FD */
  Init_Driver();

  /* Установливаем обработчик прерываний */
  gpio_isr_handler_add(CONFIG_USE_MCP2518FD_INT_PIN, mcp2518fd_int_handler, NULL);

  /* Создаем задачу обработчики событий */
  if(xTaskCreate(Task_CAN_EventsHandle, "CAN_EVENTS", task_size, NULL, priority, NULL) != pdPASS) {
    fatal_error("Init MCP2518FD", "CAN FD Events Task Not Created");
  }

  // Инициализируем структуру upgrade
  memset(&upgrade, 0, sizeof(upgrade));

  /* Создаем задачу отправки CAN FD сообщений (для теста) */
  // if(xTaskCreate(Task_CAN_TX, "CAN_TX", task_size, NULL, priority, NULL) != pdPASS) { fatal_error("Init CAN FD", "Task Tx Not Created"); }

  vTaskDelay(pdMS_TO_TICKS(25));
  DEBUG_PRINT(LOG_INFO, "Init CAN FD", "");
}

void upgrade_timeout_cb(void* arg) {
  DEBUG_PRINT(LOG_INFO, "UpgradeTimer", "Timeout callback triggered");
  flag_fdcan_task = UPGRADE_TIMEOUT;
}

// Создаем таймер один раз при инициализации
void init_upgrade_timer(void) {
  if(!upgrade.timer) {
    const esp_timer_create_args_t args = {.callback = &upgrade_timeout_cb, .name = "upgrade_timeout"};
    esp_timer_create(&args, &upgrade.timer);
  }
}

void start_upgrade_timer(uint32_t timeout_ms) {
  if(upgrade.timer) {
    esp_timer_stop(upgrade.timer);
    esp_timer_start_once(upgrade.timer, timeout_ms * 1000);  // мс → мкс
  }
}

void reset_upgrade_timer(uint32_t timeout_ms) {
  if(upgrade.timer) {
    // esp_timer_stop(upgrade.timer);
    esp_timer_start_once(upgrade.timer, timeout_ms * 1000);  // мс → мкс
  }
}

void stop_upgrade_timer(void) {
  if(upgrade.timer) { esp_timer_stop(upgrade.timer); }
}

void delete_upgrade_timer(void) {
  if(upgrade.timer) {
    esp_timer_stop(upgrade.timer);
    esp_timer_delete(upgrade.timer);
    upgrade.timer = NULL;
  }
}

void FDCAN_SET_UpgradeStart() {
  config.TargetID = get_module_id_by_sn(config.ModuleSN);
  DEBUG_PRINT(LOG_INFO, "FDCAN_SET_UpgradeStart", "ModuleSN: %s | TargetID: %d", config.ModuleSN, config.TargetID);
  // Готовим 4 байта версии прошивки (little‑endian)
  uint32_t fw_version       = config.ModuleFW;
  uint32_t fw_size          = Get_File_Size(FIRMWARE_UPGRADE_PATH);
  uint8_t  meta_firmware[8] = {(uint8_t) (fw_version & 0xFF),         (uint8_t) ((fw_version >> 8) & 0xFF), (uint8_t) ((fw_version >> 16) & 0xFF),
                               (uint8_t) ((fw_version >> 24) & 0xFF), (uint8_t) (fw_size & 0xFF),           (uint8_t) ((fw_size >> 8) & 0xFF),
                               (uint8_t) ((fw_size >> 16) & 0xFF),    (uint8_t) ((fw_size >> 24) & 0xFF)};

  prepare_can_identifier("SET", "UpgradeStart", config.TargetID, config.DevModuleID);
  can_print("SET", "UpgradeStart", meta_firmware, sizeof(meta_firmware));
  init_upgrade_timer();        // Инициализируем таймер один раз
  start_upgrade_timer(10000);  // 5 секунд
}

void FDCAN_SET_UpgradeProcess() {
  stop_upgrade_timer();  // останавливаем вместо удаления

  if(firmware_offset >= firmware_total_len) {
    uint32_t calc_crc32 = get_crc_32(FIRMWARE_UPGRADE_PATH);
    uint8_t  crc_buf[4] = {(uint8_t) (calc_crc32 & 0xFF), (uint8_t) ((calc_crc32 >> 8) & 0xFF), (uint8_t) ((calc_crc32 >> 16) & 0xFF),
                           (uint8_t) ((calc_crc32 >> 24) & 0xFF)};
    prepare_can_identifier("SET", "UpgradeCompleted", config.TargetID, config.DevModuleID);
    can_print("SET", "UpgradeCompleted", crc_buf, sizeof(crc_buf));
    fclose(firmware_file);
    firmware_file             = NULL;
    firmware_progress_percent = 0;
    if(upgrade.timer) {
      delete_upgrade_timer();  // полностью удаляем таймер
    }
    return;
  }
  uint8_t fw_data[256] = {0};
  size_t  remaining    = firmware_total_len - firmware_offset;
  size_t  chunk_size   = (remaining >= firmware_payload) ? firmware_payload : remaining;
  if(chunk_size > sizeof(fw_data)) chunk_size = sizeof(fw_data);
  fseek(firmware_file, firmware_offset, SEEK_SET);
  size_t read_bytes = fread(fw_data, 1, chunk_size, firmware_file);
  if(read_bytes == chunk_size) {
    uint8_t tx_frame[260] = {0};
    tx_frame[0]           = (firmware_frame_index >> 0) & 0xFF;
    tx_frame[1]           = (firmware_frame_index >> 8) & 0xFF;
    tx_frame[2]           = (firmware_frame_index >> 16) & 0xFF;
    tx_frame[3]           = (firmware_frame_index >> 24) & 0xFF;
    memcpy(&tx_frame[4], fw_data, chunk_size);
    prepare_can_identifier("SET", "UpgradeProcess", config.TargetID, config.DevModuleID);
    can_print("SET", "UpgradeProcess", tx_frame, chunk_size + 4);
  } else {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Read Error");
    fclose(firmware_file);
    firmware_file = NULL;
  }

  if(upgrade.timer) {
    reset_upgrade_timer(5000);  // перезапускаем на 5 секунд
  }
}

void FDCAN_OK_UpgradeStart(uint8_t* data, uint8_t id) {
  stop_upgrade_timer();  // останавливаем вместо удаления

  firmware_frame_index      = 0;
  firmware_progress_percent = 0;
  DEBUG_PRINT(LOG_INFO, "FDCAN_OK_UpgradeStart", "ChunkSize: %d", *data);
  cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", 0);
  if(json_progress) {
    WEBSOCKET_PRINT(id, WEBSOCKET, "OK!", "UpgradeStart", "OK!", "UpgradeStart", json_progress);
    cJSON_Delete(json_progress);
  }
  firmware_file = fopen(FIRMWARE_UPGRADE_PATH, "r");
  if(firmware_file == NULL) {
    DEBUG_PRINT(LOG_ERROR, "FDCAN Firmware Upgrade", "Open BIN File");
    WEBSOCKET_PRINT(id, WEBSOCKET, "OK!", "UpgradeStart", "FDCAN", "Failed Open BIN File", NULL);
    return;
  } else {
    fseek(firmware_file, 0, SEEK_END);
    firmware_total_len = ftell(firmware_file);
    fseek(firmware_file, 0, SEEK_SET);
    firmware_offset  = 0;
    firmware_payload = *data;
  }

  FDCAN_SET_UpgradeProcess();
}

void FDCAN_OK_UpgradeProcess(uint8_t* data, uint8_t id) {
  // СБРАСЫВАЕМ счетчик retry!
  firmware_er_upgrade_retry_counter           = 0;

  fdcan_module_current_frame_t* current_frame = (fdcan_module_current_frame_t*) data;
  if(current_frame->FrameIndex == firmware_frame_index) { firmware_frame_index++; }
  firmware_offset += firmware_payload;
  uint8_t progress = (firmware_offset * 100) / firmware_total_len;
  if(progress % 10 == 0) {
    if(firmware_progress_percent != progress) {
      firmware_progress_percent = progress;
      cJSON* json_obj           = cJSON_CreateObject();
      if(json_obj == NULL) { DEBUG_PRINT(LOG_ERROR, "FDCAN Rx", "Failed to Create JSON Object"); }
      cJSON_AddNumberToObject(json_obj, "Progress", progress);
      cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", progress);
      if(json_progress) {
        // WEBSOCKET_PRINT(id, WEBSOCKET, "OK!", "UpgradeProcess", "OK!", "UpgradeProcess", json_progress);
        cJSON_Delete(json_progress);
      }
    }
  }

  FDCAN_SET_UpgradeProcess();
}

void FDCAN_OK_UpgradeCompleted(uint8_t id) {
  firmware_frame_index              = 0;
  firmware_progress_percent         = 0;
  firmware_payload                  = 0;
  firmware_offset                   = 0;
  firmware_total_len                = 0;
  firmware_er_upgrade_retry_counter = 0;
  fclose(firmware_file);
  firmware_file        = NULL;
  // delete_file(FIRMWARE_UPGRADE_PATH);
  cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", 0);
  if(json_progress) {
    WEBSOCKET_PRINT(id, WEBSOCKET, "OK!", "UpgradeCompleted", "OK!", "UpgradeCompleted", json_progress);
    cJSON_Delete(json_progress);
  }
  DEBUG_PRINT(LOG_INFO, "FDCAN Firmware Upgrade", "");
}

void FDCAN_ER_UpgradeProcess(uint8_t* data, uint8_t id) {
  fdcan_module_current_frame_t* current_frame = (fdcan_module_current_frame_t*) data;
  if(current_frame->FrameIndex == firmware_frame_index) {
    DEBUG_PRINT(LOG_WARNING, "FDCAN_ER_UpgradeProcess", "");
    if(firmware_er_upgrade_retry_counter < 3) {
      firmware_er_upgrade_retry_counter++;
      FDCAN_SET_UpgradeProcess();
    }
  } else {
    FDCAN_ER_UpgradeError(id);
  }
}

void FDCAN_ER_UpgradeCompleted(uint8_t id) {
  firmware_frame_index              = 0;
  firmware_progress_percent         = 0;
  firmware_payload                  = 0;
  firmware_offset                   = 0;
  firmware_total_len                = 0;
  firmware_er_upgrade_retry_counter = 0;
  fclose(firmware_file);
  firmware_file        = NULL;
  // delete_file(FIRMWARE_UPGRADE_PATH);
  cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", 0);
  if(json_progress) {
    WEBSOCKET_PRINT(id, WEBSOCKET, "ER!", "UpgradeCompleted", "ER!", "UpgradeCompleted", json_progress);
    cJSON_Delete(json_progress);
  }
  DEBUG_PRINT(LOG_ERROR, "FDCAN UpgradeCompleted", "");
}

void FDCAN_ER_UpgradeError(uint8_t id) {
  firmware_frame_index              = 0;
  firmware_progress_percent         = 0;
  firmware_payload                  = 0;
  firmware_offset                   = 0;
  firmware_total_len                = 0;
  firmware_er_upgrade_retry_counter = 0;
  fclose(firmware_file);
  firmware_file        = NULL;
  // delete_file(FIRMWARE_UPGRADE_PATH);
  cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", 0);
  if(json_progress) {
    WEBSOCKET_PRINT(id, WEBSOCKET, "ER!", "UpgradeError", "ER!", "UpgradeError", json_progress);
    cJSON_Delete(json_progress);
  }
  DEBUG_PRINT(LOG_ERROR, "FDCAN UpgradeError", "");
}

void FDCAN_ER_CheckApp(uint8_t id) { WEBSOCKET_PRINT(id, WEBSOCKET, "ER!", "CheckApp", "OK!", "DataStream", NULL); }
#endif