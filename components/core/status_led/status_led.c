/* components/status_led/status_led.c */

#include "status_led.h"

// #include <driver/gpio.h>
#include <driver/rmt_tx.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include "common.h"
#include "config_service.h"
#include "system_console.h"

#define RMT_LED_STRIP_RESOLUTION_HZ 10 * 1000 * 1000
#define MAX_STATES                  4
#define SYMBOLS_PER_LED             24
#define RESET_SYMBOLS               1

static uint32_t delays[MAX_STATES] = {0};
static uint8_t  num_leds           = 1;
static uint8_t  status_led_pin     = 5;

typedef struct {
  uint8_t r, g, b;
} color_t;
static color_t current_colors;

void Set_Status_Led(event_log_color_t event, uint32_t time1, uint32_t time2, uint32_t time3, uint32_t time4) {
  uint32_t new_delays[MAX_STATES] = {time1, time2, time3, time4};
  memcpy(delays, new_delays, sizeof(delays));
  switch(event) {
    case EVENT_LOG_COLOR_OFF: current_colors = (color_t) {0, 0, 0}; break;
    case EVENT_LOG_COLOR_ERROR: current_colors = (color_t) {0, 50, 0}; break;
    case EVENT_LOG_COLOR_WARNING: current_colors = (color_t) {50, 50, 0}; break;
    case EVENT_LOG_COLOR_INFO: current_colors = (color_t) {50, 0, 0}; break;
    case EVENT_LOG_COLOR_DEBUG: current_colors = (color_t) {0, 50, 50}; break;
    default: current_colors = (color_t) {mcfg.DebColor[0], mcfg.DebColor[1], mcfg.DebColor[2]}; break;
  }
}

static size_t encoder_callback(const void* data, size_t data_size, size_t symbols_written, size_t symbols_free, rmt_symbol_word_t* symbols,
                               bool* done, void* arg) {
  (void) symbols_written;
  (void) arg;
  size_t required_symbols = (SYMBOLS_PER_LED * num_leds) + RESET_SYMBOLS;
  if(symbols_free < required_symbols) {
    SC_LOG_E("encoder_callback", "Not Enough Symbols Free");
    return 0;
  }
  const color_t* colors = (const color_t*) data;
  size_t         pos    = 0;
  for(int led = 0; led < num_leds; led++) {
    uint8_t rgb[3] = {colors->r, colors->g, colors->b};
    for(int col = 0; col < 3; col++) {
      for(int bit = 0; bit < 8; bit++) {
        bool isSet     = rgb[col] & (1 << (7 - bit));
        symbols[pos++] = (rmt_symbol_word_t) {.level0 = 1, .duration0 = isSet ? 9 : 3, .level1 = 0, .duration1 = isSet ? 3 : 8};
      }
    }
  }
  symbols[pos++] = (rmt_symbol_word_t) {.level0 = 0, .duration0 = 500, .level1 = 0, .duration1 = 0};
  *done          = 1;
  return pos;
}

/* Задача работы со светодиодом статус */
static void Task_StatusLed(void* arg) {
  bool is_addressable = *(bool*) arg;

  if(is_addressable) {
    size_t mem_block_symbols = ((SYMBOLS_PER_LED * num_leds + RESET_SYMBOLS) + 63) / 64 * 64;
    if(mem_block_symbols < 64) mem_block_symbols = 64;
    if(mem_block_symbols > 4096) mem_block_symbols = 4096;

    rmt_channel_handle_t    led_chan  = NULL;
    rmt_tx_channel_config_t tx_config = {
        .clk_src           = RMT_CLK_SRC_DEFAULT,
        .gpio_num          = status_led_pin,
        .mem_block_symbols = mem_block_symbols,
        .resolution_hz     = RMT_LED_STRIP_RESOLUTION_HZ,
        .trans_queue_depth = 4,
    };

    if(rmt_new_tx_channel(&tx_config, &led_chan) != ESP_OK) {
      SC_LOG_E("StatusLed Task", "RMT Channel Failed");
      vTaskDelete(NULL);
      return;
    }

    rmt_encoder_handle_t        simple_encoder = NULL;
    rmt_simple_encoder_config_t encoder_cfg    = {.callback = encoder_callback, .arg = NULL, .min_chunk_size = 64};
    if(rmt_new_simple_encoder(&encoder_cfg, &simple_encoder) != ESP_OK) {
      SC_LOG_E("StatusLed Task", "Task Stopped, RMT New Encoder");
      vTaskDelete(NULL);
      return;
    }
    if(rmt_enable(led_chan) != ESP_OK) {
      SC_LOG_E("StatusLed Task", "Task Stopped, RMT Enable");
      vTaskDelete(NULL);
      return;
    }

    rmt_transmit_config_t tx = {.loop_count = 0};
    while(1) {
      for(size_t i = 0; i < MAX_STATES; i++) {
        current_colors = (color_t) {mcfg.DebColor[1], mcfg.DebColor[0], mcfg.DebColor[2]};
        if(rmt_transmit(led_chan, simple_encoder, &current_colors, sizeof(current_colors), &tx) != ESP_OK) SC_LOG_W("StatusLed Task", "RMT Transmit");
        if(rmt_tx_wait_all_done(led_chan, portMAX_DELAY) != ESP_OK) SC_LOG_W("StatusLed Task", "RMT TX Wait All Done");
        vTaskDelay(pdMS_TO_TICKS(delays[i]));

        current_colors = (color_t) {0, 0, 0};
        if(rmt_transmit(led_chan, simple_encoder, &current_colors, sizeof(current_colors), &tx) != ESP_OK) SC_LOG_W("StatusLed Task", "RMT Transmit");
        if(rmt_tx_wait_all_done(led_chan, portMAX_DELAY) != ESP_OK) SC_LOG_W("StatusLed Task", "RMT TX Wait All Done");
        vTaskDelay(pdMS_TO_TICKS(LONG));
      }
      vTaskDelay(pdMS_TO_TICKS(2000));
    }
  } else {
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << status_led_pin),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);

    while(1) {
      for(size_t i = 0; i < MAX_STATES; i++) {
        gpio_set_level(status_led_pin, 0);
        vTaskDelay(pdMS_TO_TICKS(delays[i]));
        gpio_set_level(status_led_pin, 1);
        vTaskDelay(pdMS_TO_TICKS(LONG));
      }
      vTaskDelay(pdMS_TO_TICKS(1500));
    }
  }

  SC_LOG_E("Status Led Task", "Stopped");
  vTaskDelete(NULL);
}

/* Инициализация задачи управления светодиодом статуса */
void Init_Status_Led(gpio_num_t pin, uint8_t led_count, bool is_addressable) {
  status_led_pin = pin;
  num_leds       = led_count;
  if(xTaskCreate(Task_StatusLed, "Task Status Led", 2048, (void*) &is_addressable, 10, NULL) != pdPASS) {
    Fatal_Error("Init Status Led", "Task Not Created");
  }
  Set_Status_Led(EVENT_LOG_COLOR_INFO, SHORT, SHORT, SHORT, SHORT);
  SC_LOG_I("Init Status Led", "");
}
