/* components/core/spi_service/spi_service.c */
#include "spi_service.h"

#include "system_console.h"

/* ********************************************************** */
#define MAX_SPI_HOSTS  3
#define SPI_QUEUE_SIZE 20
#define SPI_TASK_STACK 4096
#define SPI_TASK_PRIO  10

/* ********************************************************** */
/* Структура хоста */
typedef struct {
  spi_host_device_t host_id;
  QueueHandle_t     queue;
  TaskHandle_t      task_handle;
  const char*       name;
} spi_host_t;
static spi_host_t spi_hosts[MAX_SPI_HOSTS];
static size_t     host_count = 0;

/* Структура для зарегистрированных устройств */
typedef struct {
  spi_device_handle_t device_handle;
  spi_host_device_t   host_id;
  const char*         device_name;
} registered_device_t;
static registered_device_t registered_devices[10];
static size_t              registered_device_count = 0;


/* ********************************************************** */
/* Отправка данных по SPI через очередь */
static void spi_transmit_task(void* arg) {
  spi_host_t*  host = (spi_host_t*) arg;
  spi_packet_t packet;

  while(1) {
    if(xQueueReceive(host->queue, &packet, portMAX_DELAY) == pdPASS) {
      spi_transaction_ext_t transaction = {0};

      /* Базовые параметры */
      transaction.base.length           = packet.transaction.base.length;
      transaction.base.rxlength         = packet.transaction.base.rxlength * 8;
      transaction.base.tx_buffer        = packet.transaction.base.tx_buffer;
      transaction.base.rx_buffer        = packet.transaction.base.rx_buffer;
      transaction.base.flags            = packet.transaction.base.flags;

      /* Расширенные параметры */
      if(packet.transaction.command_bits > 0) {
        transaction.base.flags |= SPI_TRANS_VARIABLE_CMD;
        transaction.command_bits = packet.transaction.command_bits;
        transaction.base.cmd     = packet.transaction.base.cmd;
      }
      if(packet.transaction.address_bits > 0) {
        transaction.base.flags |= SPI_TRANS_VARIABLE_ADDR;
        transaction.address_bits = packet.transaction.address_bits;
        transaction.base.addr    = packet.transaction.base.addr;
      }
      if(packet.transaction.dummy_bits > 0) {
        transaction.base.flags |= SPI_TRANS_VARIABLE_DUMMY;
        transaction.dummy_bits = packet.transaction.dummy_bits;
      }

      /* Выполняем передачу */
      esp_err_t ret = spi_device_transmit(packet.spi_handle, (spi_transaction_t*) &transaction);
      // esp_err_t ret = spi_device_polling_transmit(packet.spi_handle, (spi_transaction_t*) &transaction);
      if(ret != ESP_OK) SC_LOG_E("SPI Transmit Task", "%s: Failed 0x%X", host->name, ret);

      /* Уведомляем */
      if(packet.semaphore) xSemaphoreGive(packet.semaphore);
    }
  }

  SC_LOG_E("SPI Transmit Task", "Stopped");
  vTaskDelete(NULL);
}

/* Инициализация хоста */
void Init_SPI_Service(spi_host_device_t host_id, const char* name, int mosi_pin, int miso_pin, int sclk_pin) {
  /* Проверяем, не инициализирован ли уже */
  for(size_t i = 0; i < host_count; i++) {
    if(spi_hosts[i].host_id == host_id) return SC_LOG_D("Init SPI Service", "%s Already Init", name);
  }

  /* Инициализируем шину, создаем очередь и сохраняем хост */
  spi_bus_initialize(host_id,
                     &(spi_bus_config_t) {
                         .mosi_io_num   = mosi_pin,
                         .miso_io_num   = miso_pin,
                         .sclk_io_num   = sclk_pin,
                         .quadwp_io_num = -1,
                         .quadhd_io_num = -1,
                     },
                     SPI_DMA_CH_AUTO);
  QueueHandle_t queue = xQueueCreate(SPI_QUEUE_SIZE, sizeof(spi_packet_t));
  if(!queue) return SC_LOG_E("Init SPI Service", "Failed Creation Queue For %s", name);
  spi_hosts[host_count] = (spi_host_t) {.host_id = host_id, .queue = queue, .task_handle = NULL, .name = name};

  /* Создаем задачу */
  // if(xTaskCreate(spi_transmit_task, name, SPI_TASK_STACK, &spi_hosts[host_count], SPI_TASK_PRIO, &spi_hosts[host_count].task_handle) != pdPASS) {
  //   vQueueDelete(queue);
  //   return SC_LOG_E("Init SPI Service", "Failed Creation Task For %s", name);
  // }
  if(xTaskCreatePinnedToCore(spi_transmit_task, name, SPI_TASK_STACK, &spi_hosts[host_count], SPI_TASK_PRIO, &spi_hosts[host_count].task_handle, 1) !=
     pdPASS) {
    vQueueDelete(queue);
    return SC_LOG_E("Init SPI Service", "Failed Creation Task For %s", name);
  }

  host_count++;
  SC_LOG_I("Init SPI Service", "Name: %s, MOSI: %d, MISO: %d, SCLK: %d", name, mosi_pin, miso_pin, sclk_pin);
}

/* ********************************************************** */
/* Регистрация устройства */
spi_device_handle_t SPI_Register_Device(spi_host_device_t host_id, const char* device_name, const spi_device_interface_config_t* device_config) {
  spi_device_handle_t handle;

  /* Проверяем аргументы */
  if(!device_config || !device_name) {
    SC_LOG_E("SPI Service Registrar", "Invalid Arguments");
    return NULL;
  }

  /* Регистрируем устройство на шине */
  esp_err_t ret = spi_bus_add_device(host_id, device_config, &handle);
  if(ret != ESP_OK) {
    SC_LOG_E("SPI Service Registrar", "Failed Add %s: 0x%X", device_name, ret);
    return NULL;
  }

  /* Сохраняем информацию об устройстве */
  if(registered_device_count < 10) {
    registered_devices[registered_device_count++] = (registered_device_t) {.device_handle = handle, .host_id = host_id, .device_name = device_name};
  }

  SC_LOG_I("SPI Service Registrar", "Registered Device: %s (CS: %d)", device_name, device_config->spics_io_num);
  return handle;
}

/* ********************************************************** */
/* Отправка пакета */
esp_err_t SPI_Device_Send(spi_device_handle_t device_handle, spi_packet_t* packet) {
  /* Находим устройство и его хост */
  spi_host_device_t host_id = 0;
  bool              found   = false;
  for(size_t i = 0; i < registered_device_count; i++) {
    if(registered_devices[i].device_handle == device_handle) {
      host_id = registered_devices[i].host_id;
      found   = true;
      break;
    }
  }

  if(!found) {
    SC_LOG_E("SPI Send Device", "Device not registered");
    return ESP_ERR_NOT_FOUND;
  }

  /* Устанавливаем handle в пакет */
  packet->spi_handle = device_handle;

  /* Находим очередь хоста */
  for(size_t i = 0; i < host_count; i++) {
    if(spi_hosts[i].host_id == host_id) {
      if(xQueueSend(spi_hosts[i].queue, packet, pdMS_TO_TICKS(100)) != pdPASS) {
        SC_LOG_W("SPI Send Device", "Queue full for host %s", spi_hosts[i].name);
        return ESP_ERR_TIMEOUT;
      }
      return ESP_OK;
    }
  }

  SC_LOG_E("SPI Send Device", "Host %d not found", host_id);
  return ESP_ERR_NOT_FOUND;
}
