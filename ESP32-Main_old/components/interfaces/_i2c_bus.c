// components/i2c_bus/i2c_bus.c
#include "interfaces.h"

#if defined(CONFIG_USE_I2C_HOST_0) || defined(CONFIG_USE_I2C_HOST_1)

#include <stdio.h>

#include "../../common/common.h"
#include "../../core/system_console/system_console.h"
#include "../../main/main.h"
#include "../modules/magnetometer.h"

// ===================================================================
// Структура состояния одного I²C-порта
// ===================================================================
typedef struct {
  i2c_port_t              port;
  i2c_master_bus_handle_t bus_handle;
  QueueHandle_t           queue;
  TaskHandle_t            task_handle;
  const char*             name;
} i2c_port_state_t;

// Глобальный массив активных I²C-портов
static i2c_port_state_t active_i2c_ports[3];
static size_t           active_port_count = 0;

/* Отправка данных по I2C через очередь */
static void Task_I2C_Transmit(void* arg) {
  i2c_port_state_t* state = (i2c_port_state_t*) arg;
  i2c_device_t      msg;

  for(;;) {
    if(xQueueReceive(state->queue, &msg, portMAX_DELAY) == pdPASS) {
      esp_err_t ret;

      if(msg.read_size == 0) {
        // Только запись
        ret = i2c_master_transmit(msg.i2c_dev, msg.write_buffer, msg.write_size, -1);
      } else {
        // Запись + чтение
        ret = i2c_master_transmit_receive(msg.i2c_dev, msg.write_buffer, msg.write_size, msg.read_buffer, msg.read_size, -1);
      }

      if(ret != ESP_OK) { DEBUG_PRINT(LOG_ERROR, state->name, "Port %d | Addr 0x%02X | Err 0x%x", state->port, msg.addr, ret); }

      if(msg.semaphore) { xSemaphoreGive(msg.semaphore); }
    }
  }

  DEBUG_PRINT(LOG_ERROR, "I2C Transmit", "Task Stopped");
  vTaskDelete(NULL);
}

// ===================================================================
// Регистрация порта: создаём очередь + задачу
// ===================================================================
static void register_i2c_port(i2c_port_t port, i2c_master_bus_handle_t bus_handle, const char* name, uint8_t priority, size_t stack_size) {
  if(active_port_count >= 3) return;

  QueueHandle_t q = xQueueCreate(20, sizeof(i2c_device_t));
  if(!q) { DEBUG_PRINT(LOG_ERROR, "I2C Init", "Queue create failed for %s", name); }

  active_i2c_ports[active_port_count] = (i2c_port_state_t) {
      .port        = port,
      .bus_handle  = bus_handle,
      .queue       = q,
      .task_handle = NULL,  // пока NULL
      .name        = name,
  };

  char task_name[16];
  snprintf(task_name, sizeof(task_name), "I2C_%d_TX", port);
  if(xTaskCreate(Task_I2C_Transmit, task_name, stack_size,
                 &active_i2c_ports[active_port_count],  // ← уже безопасно
                 priority, &active_i2c_ports[active_port_count].task_handle) != pdPASS) {
    vQueueDelete(q);
    DEBUG_PRINT(LOG_ERROR, "I2C Init", "Task create failed for %s", name);
  }

  active_port_count++;

  // DEBUG_PRINT(LOG_INFO, "I2C Init", "%s queue+task created", name);
}

// ===================================================================
// Публичная функция — получить очередь по номеру порта
// ===================================================================
QueueHandle_t Get_I2C_Transmit_Queue(i2c_port_t port) {
  for(size_t i = 0; i < active_port_count; i++) {
    if(active_i2c_ports[i].port == port) { return active_i2c_ports[i].queue; }
  }
  return NULL;  // порт не инициализирован
}

// ===================================================================
// Публичная функция — получить bus_handle по номеру порта (для добавления устройств)
// ===================================================================
i2c_master_bus_handle_t Get_I2C_Bus_Handle(i2c_port_t port) {
  for(size_t i = 0; i < active_port_count; i++) {
    if(active_i2c_ports[i].port == port) { return active_i2c_ports[i].bus_handle; }
  }
  return NULL;
}

/* ********************************************************** */
/* Инициализация I2C интерфейса */
void Init_I2C_Bus(uint8_t priority, size_t task_size) {
  vTaskDelay(pdMS_TO_TICKS(25));

  // --------------------- Инициализация портов ---------------------
#if defined(CONFIG_USE_I2C_HOST_0)
  {
    i2c_master_bus_config_t cfg = {
        .clk_source                   = I2C_CLK_SRC_DEFAULT,
        .i2c_port                     = I2C_NUM_0,
        .scl_io_num                   = CONFIG_USE_I2C_0_SCL_PIN,
        .sda_io_num                   = CONFIG_USE_I2C_0_SDA_PIN,
        .glitch_ignore_cnt            = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t handle;
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &handle));
    register_i2c_port(I2C_NUM_0, handle, "I2C Port 0", priority, task_size);
    // DEBUG_PRINT(LOG_INFO, "I2C Init", "Port 0 initialized");
  }
#endif

#if defined(CONFIG_USE_I2C_HOST_1)
  {
    i2c_master_bus_config_t cfg = {
        .clk_source                   = I2C_CLK_SRC_DEFAULT,
        .i2c_port                     = I2C_NUM_1,
        .scl_io_num                   = CONFIG_USE_I2C_1_SCL_PIN,
        .sda_io_num                   = CONFIG_USE_I2C_1_SDA_PIN,
        .glitch_ignore_cnt            = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t handle;
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &handle));
    register_i2c_port(I2C_NUM_1, handle, "I2C Port 1", priority, task_size);
    DEBUG_PRINT(LOG_INFO, "I2C Init", "Port 1 initialized");
  }
#endif

#if defined(CONFIG_USE_I2C_HOST_2)
  {
    i2c_master_bus_config_t cfg = {
        .clk_source                   = I2C_CLK_SRC_DEFAULT,
        .i2c_port                     = I2C_NUM_2,
        .scl_io_num                   = CONFIG_USE_I2C_2_SCL_PIN,
        .sda_io_num                   = CONFIG_USE_I2C_2_SDA_PIN,
        .glitch_ignore_cnt            = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t handle;
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &handle));
    register_i2c_port(I2C_NUM_2, handle, "I2C Port 2", priority, task_size);
    DEBUG_PRINT(LOG_INFO, "I2C Init", "Port 2 initialized");
  }
#endif

  // --------------------- Сканирование шин ---------------------
  for(size_t i = 0; i < active_port_count; i++) {
    vTaskDelay(pdMS_TO_TICKS(10));
    // DEBUG_PRINT(LOG_DEBUG, "I2C Scan", "Scanning Port %d...", active_i2c_ports[i].port);

    for(int addr = 8; addr < 120; addr++) {
      if(i2c_master_probe(active_i2c_ports[i].bus_handle, addr, 100 / portTICK_PERIOD_MS) == ESP_OK) {
        // DEBUG_PRINT(LOG_INFO, "I2C Found", "Port %d | Addr 0x%02X", active_i2c_ports[i].port, addr);
      }
    }
  }

  /* Инициализация магнитометра */
#if defined(CONFIG_USE_RM3100)
  Init_Magn(priority, 5 * 1024);
#endif

  DEBUG_PRINT(LOG_INFO, "Init I2C", "");
}

#endif