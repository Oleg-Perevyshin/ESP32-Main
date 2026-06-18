/* components/modules/relay.c */
#include "relay.h"

#if defined(CONFIG_USE_RELAY)

#include <cJSON.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>

#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"

#define PIN_RELAY_1 1 /* Пин реле 1 ESP32-C3 */
#define PIN_RELAY_2 2 /* Пин реле 2 ESP32-C3 */

/* Структура состояния реле */
typedef struct {
  gpio_num_t  pin;
  bool*       active;
  TickType_t* delay;
  uint8_t*    state;   /* config.LoRaR1... */
  uint8_t*    timeout; /* config.LoRaR1Del... */
  const char* label;   /* "LoRaR1"... */
} relay_t;

/* Обработчик состояния реле */
static void handle_relay(relay_t* relay) {
  TickType_t now = xTaskGetTickCount();
  if(*relay->state == 2) {
    if(!*relay->active) {
      gpio_set_level(relay->pin, 1);
      *relay->active = true;
      *relay->delay  = (*relay->timeout > 0) ? now + pdMS_TO_TICKS(*relay->timeout * 1000) : 0;
      cJSON* changes = cJSON_CreateObject();
      if(changes) {
        cJSON_AddNumberToObject(changes, relay->label, 2);
        WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Relay", "Status Changed", changes);
      }
    } else if(*relay->delay > 0 && now >= *relay->delay) {
      gpio_set_level(relay->pin, 0);
      *relay->active = false;
      *relay->state  = 1;
      cJSON* changes = cJSON_CreateObject();
      if(changes) {
        cJSON_AddNumberToObject(changes, relay->label, 1);
        WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Relay", "Status Changed", changes);
      }
    }
  } else if(*relay->state == 1 && *relay->active) {
    gpio_set_level(relay->pin, 0);
    *relay->active = false;
    cJSON* changes = cJSON_CreateObject();
    if(changes) {
      cJSON_AddNumberToObject(changes, relay->label, 1);
      WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Relay", "Status Changed", changes);
    }
  }
}


/* Задача работы с реле */
static void Task_Relay(void* arg) {
  /* Статические переменные для хранения состояния реле и времени задержки */
  static bool       relay1_active = false;
  static bool       relay2_active = false;
  static TickType_t relay1_delay  = 0;
  static TickType_t relay2_delay  = 0;

  /* Настройка пинов реле */
  gpio_reset_pin(PIN_RELAY_1);
  gpio_set_direction(PIN_RELAY_1, GPIO_MODE_OUTPUT);
  gpio_set_level(PIN_RELAY_1, 0);
  gpio_reset_pin(PIN_RELAY_2);
  gpio_set_direction(PIN_RELAY_2, GPIO_MODE_OUTPUT);
  gpio_set_level(PIN_RELAY_2, 0);

  /* Создаем реле */
  relay_t relays[] = {
      {PIN_RELAY_1, &relay1_active, &relay1_delay, &config.LoRaR1, &config.LoRaR1Del, "LoRaR1"},
      {PIN_RELAY_2, &relay2_active, &relay2_delay, &config.LoRaR2, &config.LoRaR2Del, "LoRaR2"},
  };

  while(1) {
    for(size_t i = 0; i < sizeof(relays) / sizeof(relays[0]); i++) handle_relay(&relays[i]);
    vTaskDelay(pdMS_TO_TICKS(50));
  }

  DEBUG_PRINT(LOG_ERROR, "Relay", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация блока реле и LoRa */
void Init_Relay(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) { fatal_error("Init Relay", "Invalid Input Data"); }

  /* Задача для роботы с реле */
  if(xTaskCreate(Task_Relay, "Task Relay", task_size, NULL, priority, NULL) != pdPASS) { fatal_error("Init Relay", "Task Not Created"); }

  DEBUG_PRINT(LOG_INFO, "Init Relay", "");
}

#endif
