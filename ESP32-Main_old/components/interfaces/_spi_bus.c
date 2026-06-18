// components/spi_bus/spi_bus.c
#include "interfaces.h"

#if defined(CONFIG_USE_SPI_HOST_1) || defined(CONFIG_USE_SPI_HOST_2) || defined(CONFIG_USE_SPI_HOST_3) || defined(CONFIG_USE_SPI_HOST_4) || \
    defined(CONFIG_USE_SPI_HOST_5)

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <freertos/FreeRTOS.h>
#include <stdio.h>

#include "../common/common.h"
#include "../modules/display.h"
#include "../modules/ext_storage.h"
#include "../modules/imu.h"
#include "../system_console/system_console.h"
#include "interfaces.h"

// Структура для хранения состояния одного SPI-хоста
typedef struct {
  spi_host_device_t host_id;
  QueueHandle_t     queue;
  TaskHandle_t      task_handle;
  const char*       name;
} spi_host_state_t;

// Глобальный массив активных хостов (заполняется на старте)
static spi_host_state_t active_spi_hosts[5];
static size_t           active_host_count = 0;

/* ********************************************************** */
/* Отправка данных по SPI через очередь */
static void Task_SPI_Transmit(void* arg) {
  spi_host_state_t* state = (spi_host_state_t*) arg;
  spi_device_t      spi_device;
  while(1) {
    if(xQueueReceive(state->queue, &spi_device, portMAX_DELAY) == pdPASS) {
      spi_transaction_ext_t transaction = {0};

      /* Базовые параметры */
      transaction.base.length           = spi_device.length;      // Биты данных
      transaction.base.rxlength         = spi_device.rx_len * 8;  // Биты приема
      transaction.base.tx_buffer        = spi_device.data_tx;
      transaction.base.rx_buffer        = spi_device.data_rx;

      /* Настройка расширенных параметров */
      if(spi_device.command_bits > 0) {
        transaction.base.flags |= SPI_TRANS_VARIABLE_CMD;
        transaction.command_bits = spi_device.command_bits;
        transaction.base.cmd     = spi_device.command;
      }
      if(spi_device.address_bits > 0) {
        transaction.base.flags |= SPI_TRANS_VARIABLE_ADDR;
        transaction.address_bits = spi_device.address_bits;
        transaction.base.addr    = spi_device.address;
      }
      if(spi_device.dummy_bits > 0) {
        transaction.base.flags |= SPI_TRANS_VARIABLE_DUMMY;
        transaction.dummy_bits = spi_device.dummy_bits;
      }

      /* Выполняем передачу */
      // ret = spi_device_transmit(spi_device.spi_handle, &transaction);
      esp_err_t ret = spi_device_polling_transmit(spi_device.spi_handle, (spi_transaction_t*) &transaction);

      if(ret != ESP_OK)
        DEBUG_PRINT(LOG_ERROR, "Task_SPI_Transmit", "Code: 0x%02X, CMD: 0x%02X, ADDR: 0x%08lX", ret, spi_device.command, (uint32_t) spi_device.address);
      if(spi_device.semaphore) { xSemaphoreGive(spi_device.semaphore); }
    }
  }

  DEBUG_PRINT(LOG_ERROR, "SPI Transmit", "Task Stopped");
  vTaskDelete(NULL);
}

// ===================================================================
// Добавление хоста в массив активных + создание очереди и задачи
// ===================================================================
static void register_spi_host(spi_host_device_t host_id, const char* name, uint8_t priority, size_t stack_size) {
  if(active_host_count >= 5) return;

  QueueHandle_t q = xQueueCreate(20, sizeof(spi_device_t));
  if(!q) { DEBUG_PRINT(LOG_ERROR, "SPI Init", "Queue create failed for %s", name); }

  TaskHandle_t task;
  active_spi_hosts[active_host_count] = (spi_host_state_t) {
      .host_id     = host_id,
      .queue       = q,
      .task_handle = task,
      .name        = name,
  };
  if(xTaskCreate(Task_SPI_Transmit, name, stack_size, &active_spi_hosts[active_host_count], priority, &task) != pdPASS) {
    vQueueDelete(q);
    DEBUG_PRINT(LOG_ERROR, "SPI Init", "Task create failed for %s", name);
  }

  active_host_count++;

  // DEBUG_PRINT(LOG_INFO, "SPI Init", "%s queue+task created", name);
}

// ===================================================================
// Публичная функция — получить очередь для нужного хоста
// ===================================================================
QueueHandle_t Get_SPI_Transmit_Queue(spi_host_device_t host) {
  for(size_t i = 0; i < active_host_count; i++) {
    if(active_spi_hosts[i].host_id == host) { return active_spi_hosts[i].queue; }
  }
  return NULL;  // хост не инициализирован
}

void ICM42688_IO_Init(void) {
  gpio_reset_pin(CONFIG_USE_ICM42688_SPI_CS_PIN);
  gpio_set_direction(CONFIG_USE_ICM42688_SPI_CS_PIN, GPIO_MODE_OUTPUT);
  gpio_set_pull_mode(CONFIG_USE_ICM42688_SPI_CS_PIN, GPIO_PULLUP_ENABLE);
  gpio_set_level(CONFIG_USE_ICM42688_SPI_CS_PIN, 1);
}

void W25N01_IO_Init(void) {
  gpio_reset_pin(CONFIG_USE_W25N01_CS_PIN);
  gpio_set_direction(CONFIG_USE_W25N01_CS_PIN, GPIO_MODE_OUTPUT);
  gpio_set_pull_mode(CONFIG_USE_W25N01_CS_PIN, GPIO_PULLUP_ENABLE);
  gpio_set_level(CONFIG_USE_W25N01_CS_PIN, 1);
}

/* ********************************************************** */
/* Инициализация SPI интерфейса */
void Init_SPI_Bus(uint8_t priority, size_t task_size) {
  vTaskDelay(pdMS_TO_TICKS(25));

/* Инициализация чип селектов всех устройств на шине */
#if CONFIG_USE_MCP2518FD_CS_PIN >= 0
  MCP2518FD_IO_Init();
#endif

#if CONFIG_USE_ICM42688_SPI_CS_PIN >= 0
  ICM42688_IO_Init();
#endif

#if CONFIG_USE_W25N01_CS_PIN >= 0
  W25N01_IO_Init();
#endif

// #if CONFIG_USE_DISPLAY_CS_PIN >= 0
#if defined(CONFIG_USE_DISPLAY)
  Display_IO_Init();
#endif

  vTaskDelay(pdMS_TO_TICKS(10));

// Регистрация и инициализация всех включённых хостов
#if defined(CONFIG_USE_SPI_HOST_1)
  spi_bus_initialize(SPI1_HOST,
                     &(spi_bus_config_t) {
                         .mosi_io_num   = CONFIG_USE_SPI_1_MOSI_PIN,
                         .miso_io_num   = CONFIG_USE_SPI_1_MISO_PIN,
                         .sclk_io_num   = CONFIG_USE_SPI_1_SCLK_PIN,
                         .quadwp_io_num = -1,
                         .quadhd_io_num = -1,
                     },
                     SPI_DMA_CH_AUTO);
  register_spi_host(SPI1_HOST, "SPI Host 1", priority, task_size);
#endif

#if defined(CONFIG_USE_SPI_HOST_2)
  spi_bus_initialize(SPI2_HOST,
                     &(spi_bus_config_t) {
                         .mosi_io_num   = CONFIG_USE_SPI_2_MOSI_PIN,
                         .miso_io_num   = CONFIG_USE_SPI_2_MISO_PIN,
                         .sclk_io_num   = CONFIG_USE_SPI_2_SCLK_PIN,
                         .quadwp_io_num = -1,
                         .quadhd_io_num = -1,
                     },
                     SPI_DMA_CH_AUTO);
  register_spi_host(SPI2_HOST, "SPI Host 2", priority, task_size);
#endif

#if defined(CONFIG_USE_SPI_HOST_3)
  spi_bus_initialize(SPI3_HOST,
                     &(spi_bus_config_t) {
                         .mosi_io_num   = CONFIG_USE_SPI_3_MOSI_PIN,
                         .miso_io_num   = CONFIG_USE_SPI_3_MISO_PIN,
                         .sclk_io_num   = CONFIG_USE_SPI_3_SCLK_PIN,
                         .quadwp_io_num = -1,
                         .quadhd_io_num = -1,
                     },
                     SPI_DMA_CH_AUTO);
  register_spi_host(SPI3_HOST, "SPI Host 3", priority, task_size);
#endif

#if defined(CONFIG_USE_SPI_HOST_4)
  spi_bus_initialize(SPI4_HOST,
                     &(spi_bus_config_t) {
                         .mosi_io_num   = CONFIG_USE_SPI_4_MOSI_PIN,
                         .miso_io_num   = CONFIG_USE_SPI_4_MISO_PIN,
                         .sclk_io_num   = CONFIG_USE_SPI_4_SCLK_PIN,
                         .quadwp_io_num = -1,
                         .quadhd_io_num = -1,
                     },
                     SPI_DMA_CH_AUTO);
  register_spi_host(SPI4_HOST, "SPI Host 4", priority, task_size);
#endif

#if defined(CONFIG_USE_SPI_HOST_5)
  spi_bus_initialize(SPI5_HOST,
                     &(spi_bus_config_t) {
                         .mosi_io_num   = CONFIG_USE_SPI_5_MOSI_PIN,
                         .miso_io_num   = CONFIG_USE_SPI_5_MISO_PIN,
                         .sclk_io_num   = CONFIG_USE_SPI_5_SCLK_PIN,
                         .quadwp_io_num = -1,
                         .quadhd_io_num = -1,
                     },
                     SPI_DMA_CH_AUTO);
  register_spi_host(SPI5_HOST, "SPI Host 5", priority, task_size);
#endif

  vTaskDelay(pdMS_TO_TICKS(50));

  /* Инициализация внешнего хранилища */
#if defined(CONFIG_USE_W25N01)
  Init_Ext_Storage(10, 6 * 1024);
#endif
  /* Инициализация IMU */
#if defined(CONFIG_USE_ICM42688)
  Init_IMU(priority, 8 * 1024);
#endif
/* Инициализация шины CAN */
#if defined(CONFIG_USE_MCP2518FD)
  Init_MCP2518FD(10, 8 * 1024);
#endif
  /* Инициализация блока LoRa */
#if defined(LORA_INTERFACE)
  Init_LoRa(15, 6 * 1024);
#endif
  /* Инициализация дисплея */
#if defined(CONFIG_USE_DISPLAY)
  // Init_Display(15, 8 * 1024);
#endif

  DEBUG_PRINT(LOG_INFO, "Init SPI", "All Devices Initialized");
  vTaskDelay(pdMS_TO_TICKS(25));
}

#endif