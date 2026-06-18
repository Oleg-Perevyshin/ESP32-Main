/* components/drivers/MCP2518FD/CANFD_Driver.c */
#include "CANFD_Driver.h"

#include <driver/spi_master.h>
#include <esp_err.h>
#include <esp_system.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include "common.h"
#include "config_service.h"
#include "poe_canfd.h"
#include "system_console.h"

#define APP_TX_FIFO CAN_FIFO_CH2
#define APP_RX_FIFO CAN_FIFO_CH1
/* ********************************************************** */
/* Настройки компонента */
mcp2518fd_config_t mcp2518fd_config  = {0};

/* SPI дескриптор */
spi_device_handle_t CANFD_SPI_Handle = {0};

/* Семафор для работы прерывания */
SemaphoreHandle_t CANFD_Int_Semaphore;

/* Хэндлер семафора для MCP2518FD модуля */
SemaphoreHandle_t CANFD_SPI_SemaphoreHandler;

/* Обработчик прерывания CAN FD */
static void IRAM_ATTR mcp2518fd_int_handler(void* arg) {
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;                         /* Обработка прерывания */
  xSemaphoreGiveFromISR(CANFD_Int_Semaphore, &xHigherPriorityTaskWoken); /* Отправка уведомления задаче CAN */
  if(xHigherPriorityTaskWoken) portYIELD_FROM_ISR();
}

/* ********************************************************** */
/* Регистрация драйвера на шине SPI */
void Register_CANFD_SPI(spi_host_device_t host_id, gpio_num_t cs_pin) {
  spi_device_interface_config_t device_config = {
      .command_bits     = 0,                   /* Количество бит (0-16) в фазе команды (только если SPI_TRANS_VARIABLE_CMD не используется) */
      .address_bits     = 0,                   /* Количество бит (0-64) в адресной фазе (только если SPI_TRANS_VARIABLE_ADDR не используется) */
      .dummy_bits       = 0,                   /* Количество фиктивных битов, вставляемых между фазой адреса и данными */
      .mode             = 0,                   /* Режим SPI (CPOL, CPHA) (0 = 0,0; 1 = 0,1; 2 = 1,0; 3 = 1,1) */
      .duty_cycle_pos   = 128,                 /* Коэффициент заполнения положительного тактового сигнала с шагом 1/256 */
      .cs_ena_pretrans  = 0,                   /* Циклы (0–16) перед транзакцией при которых пин CS будет 0 (только полудуплексный режим) */
      .cs_ena_posttrans = 0,                   /* Циклы (0–16) после транзакции при которых пин CS будет 0 */
      .clock_speed_hz   = SPI_MASTER_FREQ_10M, /* Частота тактирования SPI */
      .input_delay_ns   = 0,                   /* Время между подтверждением SCK и MISO (желательно указать при SCK более 8MHz) */
      .sample_point     = SPI_SAMPLING_POINT_PHASE_0, /* Настройка точки выборки принимающего бита spi master */
      .spics_io_num     = cs_pin,                     /* Пин выбора чипа */
      .flags            = 0,                          /* SPI_DEVICE_NO_DUMMY. Побитовое ИЛИ флагов SPI_DEVICE_* */
      .queue_size       = 3,    /* Сколько транзакций может находиться в очереди с помощью spi_device_queue_trans одновременно */
      .pre_cb           = NULL, /* Обратный вызов перед передачей (вызывается в контексте прерывания и должен находиться в IRAM) */
      .post_cb          = NULL, /* Обратный вызов после передачи (вызывается в контексте прерывания и должен находиться в IRAM) */
  };

  /* Регистрируем через сервис */
  CANFD_SPI_Handle = SPI_Register_Device(host_id, "MCP2518FD", &device_config);
  if(!CANFD_SPI_Handle) Fatal_Error("MCP2518FD", "Failed SPI Registration");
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
          uint32_t id  = (uint32_t) rxObj.bF.id.SID;
          uint8_t  dlc = MCP2518FD_DlcToDataBytes(rxObj.bF.ctrl.DLC);
          if(dlc > 64) dlc = 64; /* Защита от переполнения */
          SC_LOG_D("CANFD Driver | Rx", "ID: %04X, Len: %d, DLC: %d", id, dlc, rxObj.bF.ctrl.DLC);
          CANFD_DataProcess(id, dlc, rxData);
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
          SC_LOG_E("CANFD Driver | EventsHandle", "Rx FIFO Overflow DETECTED!");
          if(MCP2518FD_ReceiveChannelReset(APP_RX_FIFO) == 0) { SC_LOG_I("CAN FD EventsHandle", "Rx FIFO Reset OK"); }
        }

        /* Проверка Bus-Off (самая критичная ошибка) */
        if(MCP2518FD_ErrorStateGet(&errorState) == 0 && (errorState & CAN_TX_BUS_OFF_STATE)) {
          uint8_t tec, rec;
          if(MCP2518FD_ErrorCountStateGet(&tec, &rec, &errorState) == 0) {
            SC_LOG_E("CANFD Driver | EventsHandle", "CRITICAL: Bus-Off DETECTED! TEC:%d REC:%d - Full Reset", tec, rec);
          } else {
            SC_LOG_E("CANFD Driver | EventsHandle", "CRITICAL: Bus-Off DETECTED - Full Reset");
          }

          /* Принудительный сброс FIFO и полная переинициализация */
          MCP2518FD_TransmitChannelReset(APP_TX_FIFO);
          MCP2518FD_ReceiveChannelReset(APP_RX_FIFO);
          MCP2518FD_ModuleEventClear(CAN_ALL_EVENTS);

          vTaskDelay(pdMS_TO_TICKS(100));
          Init_Driver(mcp2518fd_config.SpeedMode);
          continue;
        }

        /* Проверка счетчиков ошибок */
        if(MCP2518FD_ErrorCountStateGet(&tec, &rec, &errorState) == 0 && (tec > 0 || rec > 0 || errorState > 0)) {
          SC_LOG_D("CANFD Driver | EventsHandle", "TEC: %d, REC: %d, State: 0x%02X | %s%s", tec, rec, errorState,
                   errorState & CAN_RX_BUS_PASSIVE_STATE ? " Rx Passive" : "", errorState & CAN_TX_BUS_PASSIVE_STATE ? " Tx Passive" : "");
        }

        /* Проверка ошибок ECC */
        if(MCP2518FD_EccEventGet(&ecc) == 0 && ecc && MCP2518FD_EccEventClear(ecc) != 0) { SC_LOG_E("CAN FD EventsHandle", "ECC: 0x%02X", ecc); }
      }

      /* Очистка событий */
      MCP2518FD_ModuleEventClear(canEvents);
    }

    /* Периодическая проверка здоровья (раз в healthCheckInterval) */
    TickType_t currentTime = xTaskGetTickCount();
    if(currentTime - lastHealthCheck >= healthCheckInterval) {
      lastHealthCheck = currentTime;
      /* Проверка состояния FIFO */
      CAN_RX_FIFO_STATUS status;
      if(MCP2518FD_ReceiveChannelStatusGet(APP_RX_FIFO, &status) == 0) {
        if(status & CAN_RX_FIFO_OVERFLOW) {
          SC_LOG_E("CANFD Driver | FIFO Overflow", "");
          MCP2518FD_ReceiveChannelReset(APP_RX_FIFO);
        }
      }

      /* Проверка режима работы */
      CAN_OPERATION_MODE mode = MCP2518FD_GetOperationMode();
      if(mode != CAN_NORMAL_MODE) SC_LOG_E("CANFD Driver", "Invalid Mode: %d", mode);
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }

  SC_LOG_E("CANFD Driver | EventsHandle", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация устройства */
void Init_CANFD(gpio_num_t int_pin) {
  /* Устанавливаем GPIO ISR сервис */
  gpio_install_isr_service(ESP_INTR_FLAG_IRAM);

  /* Создаем семафор для прерываний */
  CANFD_Int_Semaphore = xSemaphoreCreateBinary();
  if(CANFD_Int_Semaphore == NULL) Fatal_Error("Init MCP2518FD", "Failed Create Int Semaphore");

  /* Создаем семафор для SPI */
  CANFD_SPI_SemaphoreHandler = xSemaphoreCreateBinary();
  if(CANFD_SPI_SemaphoreHandler == NULL) Fatal_Error("Init MCP2518FD", "Failed Create SPI Semaphore");

  /* Настройка пина прерываний */
  gpio_config_t int_config = {
      .intr_type    = GPIO_INTR_NEGEDGE, /* Спадающий фронт (active-low) */
      .mode         = GPIO_MODE_INPUT,
      .pin_bit_mask = (1ULL << int_pin),
      .pull_up_en   = GPIO_PULLUP_ENABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
  };
  if(gpio_config(&int_config) != ESP_OK) Fatal_Error("Init MCP2518FD", "Failed GPIO Config");

  /* Инициализация MCP2518FD */
  Init_Driver(mcp2518fd_config.SpeedMode);

  /* Устанавливаем обработчик прерываний */
  gpio_isr_handler_add(int_pin, mcp2518fd_int_handler, NULL);

  /* Создаем задачу обработчика событий */
  // if(xTaskCreate(events_handle_can_task, "CAN_EVENTS", task_size, NULL, priority, NULL) != pdPASS) {
  //   Fatal_Error("Init MCP2518FD", "CAN FD Events Task Not Created");
  // }

  /* Создаем задачу обработчики событий */
  // if(xTaskCreate(Task_CAN_EventsHandle, "CAN_EVENTS", 8192, NULL, 9, NULL) != pdPASS) {
  //   Fatal_Error("Init MCP2518FD", "CAN FD Events Task Not Created");
  // }
  if(xTaskCreatePinnedToCore(Task_CAN_EventsHandle, "CAN_EVENTS", 8192, NULL, 9, NULL, 1) != pdPASS) {
    Fatal_Error("Init MCP2518FD", "CAN FD Events Task Not Created");
  }

  SC_LOG_I("Init MCP2518FD", "");
}

/* ********************************************************** */
/* ********************************************************** */
/* Callback после чтения из NVS */
static void on_load(void) { SC_LOG_D("mcp2518fd", "Callback on_load"); }

/* Callback после сохрания в NVS */
static void on_save(void) { SC_LOG_D("mcp2518fd", "Callback on_save"); }

/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) {
  SC_LOG_D("Reset Config", "Group mcp2518fd");
  mcp2518fd_config.SpeedMode  = CAN_1000K_4M;
  mcp2518fd_config.TxAttempts = 0; /* Ретрансляция отключена */
}

/* Записи NVS */
static nvs_entry_t mcp2518fd_entries[] = {
    {"MCP2518FD.Speed", &mcp2518fd_config.SpeedMode, NVS_TYPE_U8, sizeof(mcp2518fd_config.SpeedMode), true, NULL},
    {NULL, NULL, 0, 0, false, NULL},
};

/* ********************************************************** */
/* Возвращаем объект с настройками модуля */
static JSON* Get_Config(void) {
  /* Создаем объект для настроек */
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;

  /* Добавляем данные из структуры в объект для настроек */
  JSON_AddNumberToObject(root, "MCP2518FD.Speed", mcp2518fd_config.SpeedMode);
  return root;
}

/* Функция регистрации конфигурации */
void Init_CANFD_Config(const char* group_name) {
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = mcp2518fd_entries,
      .on_load        = on_load,
      .on_save        = on_save,
      .on_missing     = Reset_Config,
      .config_getter  = Get_Config,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err == ESP_OK) {
    err = Config_Load_NVS(group_name); /* Загружаем конфигурации MCP2518FD из NVS */
    if(err != ESP_OK) SC_LOG_E("%s Config", "Load Failed, Code: %s", group_name, esp_err_to_name(err));
  }
}

/* ********************************************************** */
esp_err_t CANFD_Transmit(uint32_t base_id, const uint8_t* value, size_t value_length) {
  /* Проверка аргументов */
  if(value == NULL && value_length > 0) { return ESP_ERR_INVALID_ARG; }
  // SC_LOG_D("Tx Data", "Length: %d", value_length);
  /* Проверка состояния CAN */
  CAN_ERROR_STATE errorState;
  uint8_t         tec = 0, rec = 0;
  if(MCP2518FD_ErrorCountStateGet(&tec, &rec, &errorState) == 0) {
    if(errorState & CAN_TX_BUS_OFF_STATE) {
      SC_LOG_E("CANFD Tx", "Bus-Off! TEC:%d", tec);
      Init_Driver(mcp2518fd_config.SpeedMode);
      return ESP_FAIL;
    }
    if(tec > 64) SC_LOG_W("CANFD Tx", "High TEC:%d", tec);
  }
  /* Отправка фреймов с данными */
  uint8_t frame_count = value_length ? ((value_length + 63) / 64) : 1;
  bool    all_write   = false;
  size_t  offset      = 0;
  for(uint8_t i = 0; i < frame_count; i++) {
    /* Ждем готовности FIFO */
    uint32_t           start_ticks = xTaskGetTickCount();
    CAN_TX_FIFO_STATUS status;
    bool               fifo_ready = false;
    while((xTaskGetTickCount() - start_ticks) < pdMS_TO_TICKS(100)) {
      if(MCP2518FD_TransmitChannelStatusGet(APP_TX_FIFO, &status) != 0) { break; }
      if(status & CAN_TX_FIFO_NOT_FULL) {
        fifo_ready = true;
        break;
      }
      taskYIELD();
    }
    if(!fifo_ready) {
      SC_LOG_E("CANFD Tx", "FIFO timeout on frame %d", i);
      all_write = false;
      break;
    }
    /* Подготавливаем фрейм */
    size_t  remaining  = value_length - offset;
    size_t  chunk_size = (remaining > 64) ? 64 : remaining;
    bool    is_last    = (i == frame_count - 1);
    uint8_t dlc        = MCP2518FD_DataBytesToDlc(chunk_size);
    /* Формируем идентификатор */
    uint32_t frame_id  = base_id & 0x7FF;  // только младшие 11 бит
    if(is_last) { frame_id |= (1 << 10); }
    CAN_TX_MSGOBJ txObj = {0};
    txObj.bF.id.SID     = frame_id;
    txObj.bF.ctrl.IDE   = 0;
    txObj.bF.ctrl.FDF   = 1;
    txObj.bF.ctrl.BRS   = 1;
    txObj.bF.ctrl.DLC   = dlc;
    if(value_length == 0) { /* Удаленный фрейм (без данных) */
      txObj.bF.ctrl.DLC = 0;
      txObj.bF.ctrl.RTR = 1;
    }
    uint8_t data[64] = {0};
    memcpy(data, value + offset, chunk_size);
    /* Записывает фрейм в FIFO немедленно */
    int8_t result = MCP2518FD_TransmitChannelLoad(
        APP_TX_FIFO, &txObj, data, MCP2518FD_DlcToDataBytes(txObj.bF.ctrl.DLC),
        false); /* Если flush(последний аргумент) = 1, данные записываются в RAM и отправляются, если 0, то только записываются */
    if(result != 0) {
      SC_LOG_E("CANFD Tx", "Frame %d Failed: %d", i, result);
      /* Проверяем состояние шины */
      CAN_ERROR_STATE err_state;
      uint8_t         tec_val, rec_val;
      if(MCP2518FD_ErrorCountStateGet(&tec_val, &rec_val, &err_state) == 0 && (err_state & CAN_TX_BUS_OFF_STATE)) {
        SC_LOG_E("CANFD Tx", "Bus-Off Detected");
        Init_Driver(mcp2518fd_config.SpeedMode);
      }
      all_write = false;
      break;
    }
    offset += chunk_size;
    if(offset == value_length) all_write = true;
    if((offset % 1024 == 0) || all_write) { /* Запускаем передачу если записано 16 сообщений по 64 байта в RAM, либо все фреймы загружены */
      MCP2518FD_TransmitChannelFlush(APP_TX_FIFO);
      uint32_t start_time = xTaskGetTickCount();
      while((xTaskGetTickCount() - start_time) < pdMS_TO_TICKS(250)) {
        CAN_TX_FIFO_STATUS status;
        if(MCP2518FD_TransmitChannelStatusGet(APP_TX_FIFO, &status) != 0) {
          SC_LOG_W("CANFD Tx", "Transmission Timeout");
          return ESP_ERR_TIMEOUT;
        }
        if(status & CAN_TX_FIFO_EMPTY) { break; }
        if(status & CAN_TX_FIFO_ERROR) {
          SC_LOG_E("CANFD Tx", "FIFO Error");
          MCP2518FD_TransmitChannelReset(APP_TX_FIFO);
          SC_LOG_W("CANFD Tx", "Transmission Timeout");
          return ESP_ERR_TIMEOUT;
        }
        taskYIELD();
      }
    }
  }
  /* Если не все записано */
  if(!all_write) {
    /* Сбрасываем канал передачи в случае ошибки */
    MCP2518FD_TransmitChannelReset(APP_TX_FIFO);
    return ESP_FAIL;
  }
  return ESP_OK;
}