/* components/driver/E32_433T33D/driver.c */
#include "driver.h"

#if defined(CONFIG_USE_E32_433T33D)

#include <esp_log.h>
#include <esp_timer.h>
#include <string.h>


/* Пример использования
#define LORA_UART_PORT UART_NUM_1
#define LORA_PIN_M0 GPIO_NUM_4
#define LORA_PIN_M1 GPIO_NUM_5
#define LORA_PIN_AUX GPIO_NUM_6
#define LORA_PIN_RX GPIO_NUM_7
#define LORA_PIN_TX GPIO_NUM_8

static e32_dev_t lora_dev;
void init_lora(void) {
  // Настройка UART
  uart_config_t uart_config = {
      .baud_rate = 9600,
      .data_bits = UART_DATA_8_BITS,
      .parity = UART_PARITY_DISABLE,
      .stop_bits = UART_STOP_BITS_1,
      .flow_ctrl = UART_HW_FLOWCTRL_DISABLE
  };

  uart_param_config(LORA_UART_PORT, &uart_config);
  uart_set_pin(LORA_UART_PORT, LORA_PIN_TX, LORA_PIN_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  uart_driver_install(LORA_UART_PORT, 1024, 0, 0, NULL, 0);

  // Инициализация модуля
  if (!e32_init(&lora_dev, LORA_UART_PORT, LORA_PIN_M0, LORA_PIN_M1, LORA_PIN_AUX)) {
    ESP_LOGE("LORA", "Initialization failed");
    return;
  }

  // Конфигурация
  e32_set_address(&lora_dev, 0x00, 0x01);
  e32_set_channel(&lora_dev, 15);
  e32_set_parity(&lora_dev, PB_8N1);
  e32_set_uart_rate(&lora_dev, UDR_9600);
  e32_set_air_rate(&lora_dev, ADR_2400);
  e32_set_tx_mode(&lora_dev, false);
  e32_set_pullup_mode(&lora_dev, true);
  e32_set_wakeup_time(&lora_dev, OPT_WAKEUP250);
  e32_set_fec_mode(&lora_dev, true);
  e32_set_transmit_power(&lora_dev, OPT_TP33);

  // Сохранение параметров
  e32_save_parameters(&lora_dev, PERMANENT);
  e32_print_parameters(&lora_dev);
}

// Отправка данных
void send_sensor_readings(float temperature, float humidity) {
  uint8_t data[8];
  memcpy(data, &temperature, 4);
  memcpy(data + 4, &humidity, 4);
  e32_433t33d_send_data(&lora_dev, data, sizeof(data));
}

// Прием данных в цикле
void receive_task(void* param) {
  uint8_t buffer[128];
  while(1) {
    if(e32_433t33d_available(&lora_dev)) {
      int len = e32_433t33d_receive_data(&lora_dev, buffer, sizeof(buffer));
      if(len > 0) handle_received_data(buffer, len);
    }
    vTaskDelay(50 / portTICK_PERIOD_MS);
  }
}
*/

static const char* TAG = "E32";

/* Приватные функции */
static void build_sped_byte(e32_dev_t* dev);
static void build_options_byte(e32_dev_t* dev);
static void complete_task(e32_dev_t* dev, uint32_t timeout_ms);
static bool read_parameters(e32_dev_t* dev, uint8_t command);

/* Стартовая инициализация */
e32_433t33d_error_t e32_433t33d_init(e32_dev_t* dev, uart_port_t uart_port, gpio_num_t pin_m0, gpio_num_t pin_m1, gpio_num_t pin_aux) {
  memset(dev, 0, sizeof(e32_dev_t));
  dev->config.uart_port = uart_port;
  dev->config.pin_m0    = pin_m0;
  dev->config.pin_m1    = pin_m1;
  dev->config.pin_aux   = pin_aux;
  dev->config.attempts  = 5;
  gpio_config_t io_conf = {
      .pin_bit_mask = (1ULL << pin_m0) | (1ULL << pin_m1),
      .mode         = GPIO_MODE_OUTPUT,
      .pull_up_en   = GPIO_PULLUP_DISABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type    = GPIO_INTR_DISABLE,
  };
  gpio_config(&io_conf);
  if(pin_aux != GPIO_NUM_NC) {
    io_conf.pin_bit_mask = (1ULL << pin_aux);
    io_conf.mode         = GPIO_MODE_INPUT;
    gpio_config(&io_conf);
  }
  e32_433t33d_set_mode(dev, MODE_NORMAL);
  e32_433t33d_set_mode(dev, MODE_PROGRAM);
  uint8_t factory_cmd[] = {0xC3, 0xC3, 0xC3};
  uart_write_bytes(dev->config.uart_port, (const char*) factory_cmd, sizeof(factory_cmd));
  uint8_t factory_params[6];
  bool    found    = false;
  int     attempts = 0;

  while(!found && attempts < dev->config.attempts) {
    int len = uart_read_bytes(dev->config.uart_port, factory_params, sizeof(factory_params), pdMS_TO_TICKS(1000));
    if(len == sizeof(factory_params) && factory_params[0] == 0xC3) {
      found                = true;
      dev->config.model    = factory_params[1];
      dev->config.version  = factory_params[2];
      dev->config.features = factory_params[3];
      break;
    }
    attempts++;
    vTaskDelay(pdMS_TO_TICKS(100));
    uart_write_bytes(dev->config.uart_port, (const char*) factory_cmd, sizeof(factory_cmd));
  }

  if(!found) {
    ESP_LOGE(TAG, "Failed to read factory parameters");
    e32_433t33d_set_mode(dev, MODE_NORMAL);
    return E32_433T33D_ERROR;
  }

  if(!read_parameters(dev, 0xC1)) {
    ESP_LOGE(TAG, "Failed to read current parameters");
    e32_433t33d_set_mode(dev, MODE_NORMAL);
    return E32_433T33D_ERROR;
  }

  e32_433t33d_set_mode(dev, MODE_NORMAL);
  dev->initialized = true;

  ESP_LOGI(TAG, "E32 initialized successfully");
  return E32_433T33D_OK;
}

/* Чтение параметров */
static bool read_parameters(e32_dev_t* dev, uint8_t command) {
  uint8_t cmd[] = {command, command, command};
  uint8_t params[6];

  uart_write_bytes(dev->config.uart_port, (const char*) cmd, sizeof(cmd));

  int len = uart_read_bytes(dev->config.uart_port, params, sizeof(params), pdMS_TO_TICKS(1000));

  if(len != sizeof(params) || params[0] != command - 1) { return false; }

  dev->config.address_high   = params[1];
  dev->config.address_low    = params[2];
  dev->config.sped_byte      = params[3];
  dev->config.channel        = params[4];
  dev->config.options_byte   = params[5];

  // Разбор параметров
  dev->config.parity_bit     = (dev->config.sped_byte & 0xC0) >> 6;
  dev->config.uart_data_rate = (dev->config.sped_byte & 0x38) >> 3;
  dev->config.air_data_rate  = dev->config.sped_byte & 0x07;

  dev->config.option_trans   = (dev->config.options_byte & 0x80) >> 7;
  dev->config.option_pullup  = (dev->config.options_byte & 0x40) >> 6;
  dev->config.option_wakeup  = (dev->config.options_byte & 0x38) >> 3;
  dev->config.option_fec     = (dev->config.options_byte & 0x04) >> 2;
  dev->config.option_power   = dev->config.options_byte & 0x03;

  return true;
}

/* Установка режима работы */
void e32_433t33d_set_mode(e32_dev_t* dev, e32_mode_t mode) {
  vTaskDelay(pdMS_TO_TICKS(50));

  switch(mode) {
    case MODE_NORMAL:
      gpio_set_level(dev->config.pin_m0, 0);
      gpio_set_level(dev->config.pin_m1, 0);
      break;
    case MODE_WAKEUP:
      gpio_set_level(dev->config.pin_m0, 1);
      gpio_set_level(dev->config.pin_m1, 0);
      break;
    case MODE_POWERDOWN:
      gpio_set_level(dev->config.pin_m0, 0);
      gpio_set_level(dev->config.pin_m1, 1);
      break;
    case MODE_PROGRAM:
      gpio_set_level(dev->config.pin_m0, 1);
      gpio_set_level(dev->config.pin_m1, 1);
      break;
  }

  vTaskDelay(pdMS_TO_TICKS(50));
  complete_task(dev, 4000);
}

/* Сохранить параметр */
e32_433t33d_error_t e32_433t33d_save_parameters(e32_dev_t* dev, e32_save_t save_type) {
  if(!dev->initialized) return E32_433T33D_NOT_INIT;
  build_sped_byte(dev);
  build_options_byte(dev);
  e32_433t33d_set_mode(dev, MODE_PROGRAM);
  uint8_t params[] = {save_type, dev->config.address_high, dev->config.address_low, dev->config.sped_byte, dev->config.channel, dev->config.options_byte};
  uart_write_bytes(dev->config.uart_port, (const char*) params, sizeof(params));
  vTaskDelay(pdMS_TO_TICKS(50));
  complete_task(dev, 4000);
  e32_433t33d_set_mode(dev, MODE_NORMAL);
  return E32_433T33D_OK;
}

/* Отправить данные */
e32_433t33d_error_t e32_433t33d_send_data(e32_dev_t* dev, const uint8_t* data, uint16_t length) {
  if(!dev->initialized) return E32_433T33D_NOT_INIT;
  int sent = uart_write_bytes(dev->config.uart_port, (const char*) data, length);
  complete_task(dev, 1000);
  if(sent == length) return E32_433T33D_OK;
  else return E32_433T33D_ERROR;
}

/* Получить данные */
int e32_433t33d_receive_data(e32_dev_t* dev, uint8_t* buffer, uint16_t max_length) {
  if(!dev->initialized) return E32_433T33D_NOT_INIT;
  int received = uart_read_bytes(dev->config.uart_port, buffer, max_length, pdMS_TO_TICKS(1000));
  complete_task(dev, 1000);
  return received;
}

/* Проверяем доступность данных в буфере UART */
bool e32_433t33d_available(e32_dev_t* dev) {
  if(!dev->initialized) return E32_433T33D_NOT_INIT;
  size_t available = 0;
  uart_get_buffered_data_len(dev->config.uart_port, &available);
  return (available > 0);
}

/* Очистка буфера UART */
void e32_433t33d_flush(e32_dev_t* dev) {
  if(dev->initialized) { uart_flush(dev->config.uart_port); }
}

/* Функции конфигурации */
void e32_433t33d_set_address(e32_dev_t* dev, uint8_t high, uint8_t low) {
  dev->config.address_high = high;
  dev->config.address_low  = low;
}
void e32_433t33d_set_channel(e32_dev_t* dev, uint8_t channel) { dev->config.channel = channel; }
void e32_433t33d_set_parity(e32_dev_t* dev, e32_parity_t parity) { dev->config.parity_bit = parity; }
void e32_433t33d_set_uart_rate(e32_dev_t* dev, e32_uart_rate_t rate) { dev->config.uart_data_rate = rate; }
void e32_433t33d_set_air_rate(e32_dev_t* dev, e32_air_rate_t rate) { dev->config.air_data_rate = rate; }
void e32_433t33d_set_tx_mode(e32_dev_t* dev, bool fixed_mode) { dev->config.option_trans = fixed_mode ? OPT_FMENABLE : OPT_FMDISABLE; }
void e32_433t33d_set_pullup_mode(e32_dev_t* dev, bool push_pull) { dev->config.option_pullup = push_pull ? OPT_IOPUSHPULL : OPT_IOOPENDRAIN; }
void e32_433t33d_set_wakeup_time(e32_dev_t* dev, uint8_t wakeup_time) { dev->config.option_wakeup = wakeup_time; }
void e32_433t33d_set_fec_mode(e32_dev_t* dev, bool fec_enabled) { dev->config.option_fec = fec_enabled ? OPT_FECENABLE : OPT_FECDISABLE; }
void e32_433t33d_set_transmit_power(e32_dev_t* dev, uint8_t power) { dev->config.option_power = power & 0x03; }

/* Утилиты */
/* Получить состояние пина AUX */
bool e32_433t33d_get_aux_state(e32_dev_t* dev) {
  if(dev->config.pin_aux == GPIO_NUM_NC) return true;
  return gpio_get_level(dev->config.pin_aux);
}

/* Сброс модуля */
void e32_433t33d_reset(e32_dev_t* dev) {
  e32_433t33d_set_mode(dev, MODE_PROGRAM);
  uint8_t reset_cmd[] = {0xC4, 0xC4, 0xC4};
  uart_write_bytes(dev->config.uart_port, (const char*) reset_cmd, sizeof(reset_cmd));
  complete_task(dev, 4000);
  e32_433t33d_set_mode(dev, MODE_NORMAL);
}

/* Собираем SPED байт */
static void build_sped_byte(e32_dev_t* dev) {
  dev->config.sped_byte = (dev->config.parity_bit << 6) | (dev->config.uart_data_rate << 3) | dev->config.air_data_rate;
}

/* Собираем OPTIONS байт */
static void build_options_byte(e32_dev_t* dev) {
  dev->config.options_byte = (dev->config.option_trans << 7) | (dev->config.option_pullup << 6) | (dev->config.option_wakeup << 3) |
                             (dev->config.option_fec << 2) | dev->config.option_power;
}

/* Таймер ожидания завершения операции */
static void complete_task(e32_dev_t* dev, uint32_t timeout_ms) {
  uint32_t start_time = esp_timer_get_time() / 1000;
  if(dev->config.pin_aux != GPIO_NUM_NC) {
    while(!e32_433t33d_get_aux_state(dev)) {
      vTaskDelay(pdMS_TO_TICKS(50));
      if((esp_timer_get_time() / 1000 - start_time) > timeout_ms) { break; }
    }
  } else vTaskDelay(pdMS_TO_TICKS(1000));
}

/* Вывод параметров (для отладки) */
void e32_433t33d_print_parameters(e32_dev_t* dev) {
  ESP_LOGI(TAG, "Model: %d, Version: %d, Features: %d", dev->config.model, dev->config.version, dev->config.features);
  ESP_LOGI(TAG, "Address: 0x%02X%02X, Channel: %d", dev->config.address_high, dev->config.address_low, dev->config.channel);
  ESP_LOGI(TAG, "SPED: 0x%02X, Options: 0x%02X", dev->config.sped_byte, dev->config.options_byte);
}

#endif