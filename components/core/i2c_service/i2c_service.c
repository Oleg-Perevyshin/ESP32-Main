/* components/core/i2c_service/i2c_service.c */
#include "i2c_service.h"

#include "common.h"
#include "system_console.h"

#define MAX_I2C_PORTS       3
#define I2C_QUEUE_SIZE      20
#define I2C_TASK_STACK      4096
#define I2C_TASK_PRIO       10
#define DEFAULT_I2C_TIMEOUT pdMS_TO_TICKS(1000)

/* ********************************************************** */
/* Структура хоста */
typedef struct {
  i2c_port_t              port;
  i2c_master_bus_handle_t bus_handle;
  QueueHandle_t           queue;
  TaskHandle_t            task_handle;
  const char*             name;
} i2c_host_t;

static i2c_host_t i2c_hosts[MAX_I2C_PORTS];
static size_t     host_count = 0;

/* Структура для поиска хоста по дескриптору устройства */
typedef struct {
  i2c_master_dev_handle_t dev_handle;
  i2c_port_t              port;
  const char*             device_name;
} registered_i2c_device_t;

static registered_i2c_device_t registered_devices[10];
static size_t                  registered_device_count = 0;


/* ********************************************************** */
/* Задача обработки I2C */
static void i2c_transmit_task(void* arg) {
  i2c_host_t*  host = (i2c_host_t*) arg;
  i2c_packet_t packet;
  esp_err_t    ret;

  while(1) {
    if(xQueueReceive(host->queue, &packet, portMAX_DELAY) == pdPASS) {
      /* Запись-чтение */
      if(packet.write_buffer && packet.read_buffer) {
        ret = i2c_master_transmit_receive(packet.dev_handle, packet.write_buffer, packet.write_size, packet.read_buffer, packet.read_size,
                                          packet.timeout_ticks);
      }

      /* Только запись */
      else if(packet.write_buffer) {
        ret = i2c_master_transmit(packet.dev_handle, packet.write_buffer, packet.write_size, packet.timeout_ticks);
      }

      /* Только чтение */
      else if(packet.read_buffer) {
        ret = i2c_master_receive(packet.dev_handle, packet.read_buffer, packet.read_size, packet.timeout_ticks);
      }

      else {
        SC_LOG_E("I2C Transmit Task", "%s: No Buffers", host->name);
        continue;
      }

      if(ret != ESP_OK) SC_LOG_E("I2C Transmit Task", "%s: Failed 0x%X (%s)", host->name, ret, esp_err_to_name(ret));
      if(packet.semaphore) xSemaphoreGive(packet.semaphore);
    }
  }

  vTaskDelete(NULL);
}


/* ********************************************************** */
/* Инициализация хоста */
void Init_I2C_Service(i2c_port_t port, const char* name, int sda_pin, int scl_pin, uint32_t clock_source) {
  /* Проверка повторной инициализации */
  for(size_t i = 0; i < host_count; i++) {
    if(i2c_hosts[i].port == port) return SC_LOG_D("Init I2C Service", "%s Already Init", name);
  }

  /* Конфигурация шины */
  i2c_master_bus_config_t bus_config = {
      .clk_source                   = clock_source,
      .i2c_port                     = port,
      .sda_io_num                   = sda_pin,
      .scl_io_num                   = scl_pin,
      .glitch_ignore_cnt            = 7,
      .flags.enable_internal_pullup = true,
  };

  esp_err_t bus_init_ret = i2c_new_master_bus(&bus_config, &i2c_hosts[host_count].bus_handle);
  if(bus_init_ret != ESP_OK) Fatal_Error("Init I2C Service", "Failed Init Bus");

  /* Сканирование подключенных устройств на шине */
  // SC_LOG_I("Init I2C Service", "Scan %s...", name);
  // const int timeout_ms = 50;
  // for(uint8_t addr = 0x08; addr < 0x78; addr++) {
  //   esp_err_t probe_ret = i2c_master_probe(i2c_hosts[host_count].bus_handle, addr, timeout_ms);
  //   if(probe_ret == ESP_OK) SC_LOG_I("Init I2C Service", "-> Found 0x%02X", addr);
  //   vTaskDelay(pdMS_TO_TICKS(1));
  // }

  /* Создание очереди */
  QueueHandle_t queue = xQueueCreate(I2C_QUEUE_SIZE, sizeof(i2c_packet_t));
  if(!queue) {
    i2c_del_master_bus(i2c_hosts[host_count].bus_handle);
    Fatal_Error("Init I2C Service", "Failed Creation Queue");
  }

  /* Сохраняем структуру хоста */
  i2c_hosts[host_count] =
      (i2c_host_t) {.port = port, .bus_handle = i2c_hosts[host_count].bus_handle, .queue = queue, .task_handle = NULL, .name = name};

  /* Создаем задачу */
  // if(xTaskCreate(i2c_transmit_task, name, I2C_TASK_STACK, &i2c_hosts[host_count], I2C_TASK_PRIO, &i2c_hosts[host_count].task_handle) != pdPASS) {
  //   vQueueDelete(queue);
  //   i2c_del_master_bus(i2c_hosts[host_count].bus_handle);
  //   Fatal_Error("Init I2C Service", "Failed Creation Task");
  // }
  if(xTaskCreatePinnedToCore(i2c_transmit_task, name, I2C_TASK_STACK, &i2c_hosts[host_count], I2C_TASK_PRIO, &i2c_hosts[host_count].task_handle, 1) !=
     pdPASS) {
    vQueueDelete(queue);
    i2c_del_master_bus(i2c_hosts[host_count].bus_handle);
    Fatal_Error("Init I2C Service", "Failed Creation Task");
  }

  host_count++;
  SC_LOG_I("Init I2C Service", "Name: %s, SDA: %d, SCL: %d, Clock Source: %d", name, sda_pin, scl_pin, clock_source);
}


/* ********************************************************** */
/* Регистрация устройства с индивидуальной скоростью */
i2c_master_dev_handle_t I2C_Register_Device(i2c_port_t port, const char* device_name, uint8_t device_address, uint32_t device_speed_hz) {
  if(!device_name) {
    SC_LOG_E("I2C Service | Registrar", "Invalid Name");
    return NULL;
  }

  /* Поиск хоста (шины) */
  i2c_master_bus_handle_t bus_handle = NULL;
  for(size_t i = 0; i < host_count; i++) {
    if(i2c_hosts[i].port == port) {
      bus_handle = i2c_hosts[i].bus_handle;
      break;
    }
  }

  if(!bus_handle) {
    SC_LOG_E("I2C Service | Registrar", "Bus Port %d Not Init", port);
    return NULL;
  }

  /* Конфигурация устройства с собственной скоростью */
  i2c_device_config_t dev_config = {
      .dev_addr_length = I2C_ADDR_BIT_LEN_7,
      .device_address  = device_address,
      .scl_speed_hz    = device_speed_hz, /* Индивидуальная скорость устройства */
  };

  i2c_master_dev_handle_t dev_handle;
  esp_err_t               add_ret = i2c_master_bus_add_device(bus_handle, &dev_config, &dev_handle);
  if(add_ret != ESP_OK) {
    SC_LOG_E("I2C Service | Registrar", "Failed Add %s: 0x%X", device_name, add_ret);
    return NULL;
  }

  /* Сохранение для поиска хоста по дескриптору */
  if(registered_device_count < 10) {
    registered_devices[registered_device_count++] = (registered_i2c_device_t) {.dev_handle = dev_handle, .port = port, .device_name = device_name};
  }

  SC_LOG_I("I2C Service | Registrar", "Device: %s (Addr: 0x%02X, Speed: %d Hz)", device_name, device_address, device_speed_hz);
  return dev_handle;
}


/* ********************************************************** */
/* Отправка пакета в очередь */
esp_err_t I2C_Device_Send(i2c_master_dev_handle_t dev_handle, i2c_packet_t* packet) {
  /* Поиск порта (хоста) по дескриптору устройства */
  i2c_port_t port  = 0;
  bool       found = false;

  for(size_t i = 0; i < registered_device_count; i++) {
    if(registered_devices[i].dev_handle == dev_handle) {
      port  = registered_devices[i].port;
      found = true;
      break;
    }
  }

  if(!found) {
    SC_LOG_E("I2C Service | Send", "Device Not Registered");
    return ESP_ERR_NOT_FOUND;
  }

  /* Установка дескриптора в пакет */
  packet->dev_handle = dev_handle;

  /* Установка таймаута по умолчанию */
  if(packet->timeout_ticks == 0) packet->timeout_ticks = DEFAULT_I2C_TIMEOUT;

  /* Проверка буферов */
  if(!packet->write_buffer && !packet->read_buffer) {
    SC_LOG_E("I2C Service | Send", "No Buffers Specified");
    return ESP_ERR_INVALID_ARG;
  }

  /* Поиск и отправка в очередь хоста */
  for(size_t i = 0; i < host_count; i++) {
    if(i2c_hosts[i].port == port) {
      if(xQueueSend(i2c_hosts[i].queue, packet, pdMS_TO_TICKS(100)) != pdPASS) {
        SC_LOG_W("I2C Service | Send", "Queue Full For %s", i2c_hosts[i].name);
        return ESP_ERR_TIMEOUT;
      }
      if(xSemaphoreTake(packet->semaphore, (TickType_t) packet->timeout_ticks) == pdTRUE) {
        return ESP_OK;
      } else {
        return ESP_FAIL;
      }
    }
  }

  SC_LOG_E("I2C Service | Send", "Host For Port %d Not Found", port);
  return ESP_ERR_NOT_FOUND;
}
