
#include "driver.h"

#if defined(CONFIG_USE_DISPLAY)

#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>

#include "../../common/common.h"
#include "../../core/system_console/system_console.h"

/* Дескрипторы задач */
TaskHandle_t xHandle_Display_Manager;


/************************************************************************************/
/* Инициализация чип селекта */
void Display_IO_Init(void) {
  gpio_reset_pin(CONFIG_USE_DISPLAY_CS_PIN);
  gpio_set_direction(CONFIG_USE_DISPLAY_CS_PIN, GPIO_MODE_OUTPUT);
  gpio_set_pull_mode(CONFIG_USE_DISPLAY_CS_PIN, GPIO_PULLUP_ENABLE);
  gpio_set_level(CONFIG_USE_DISPLAY_CS_PIN, 1);

  gpio_config_t io_conf = {
      .intr_type    = GPIO_INTR_DISABLE,
      .mode         = GPIO_MODE_OUTPUT,
      .pin_bit_mask = (1ULL << CONFIG_USE_DISPLAY_DC_PIN) | (1ULL << CONFIG_USE_DISPLAY_LED_PIN),
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .pull_up_en   = GPIO_PULLUP_DISABLE,
  };
  gpio_config(&io_conf);
  gpio_set_level(CONFIG_USE_DISPLAY_LED_PIN, 1);
}

/* Задача менеджера WiFi (проверка и переключение режимов) */
static void Task_Display_Manager(void* arg) {
  while(1) {
    // lv_task_handler();
    // ui_tick();
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  DEBUG_PRINT(LOG_ERROR, "WiFi", "Task Stopped");
  vTaskDelete(NULL);
}

void Init_Display(uint8_t priority, size_t task_size) {
  // ui_init();

  /* Запускаем задачу отслеживания и переключения режимов WiFi */
  if(xTaskCreate(Task_Display_Manager, "Task_Display_Manager", task_size, NULL, priority, &xHandle_Display_Manager) != pdPASS) {
    fatal_error("Init Display", "Task_Display_Manager Not Started");
  }
}

#endif
