/* components/drivers/BL0910/BL0910.c */

#include "BL0910.h"

#include <driver/spi_master.h>
#include <driver/uart.h>
#include <esp_err.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static const char* TAG = "bl0910";

/* Коэффициенты для конфигурации:
  - Vref = 1.097V
  - Напряжение: делитель 2×300K + 1K, усиление x1
  - Ток: шунт 1mOm, усиление x16
*/
#define BL0910_DEFAULT_VREF       1.097f
#define BL0910_DEFAULT_KI         3004.557f /* (206000 × 0.001 × 16) / 1.097 */
#define BL0910_DEFAULT_KV         11998.18f /* (13162 × 1 × 1000) / (1.097 × 1000) */
#define BL0910_DEFAULT_KP         537.3f    /* (646.6 × 1 × 1 × 1000) / (1.097² × 1000) */
#define BL0910_DEFAULT_KE         0.00509f  /* Энергия на импульс в кВт·ч */

/* Константы UART протокола */
#define BL0910_UART_FRAME_SIZE    6
#define BL0910_UART_READ_DELAY_MS 10

/* SPI handle */
static spi_device_handle_t spi_handle = NULL;

/* Прототипы */
static uint8_t   bl0910_checksum_calc(uint8_t* data);
static bool      bl0910_checksum_check(uint8_t* data);
static esp_err_t bl0910_spi_write(bl0910_handle_t* handle, uint8_t* tx_data, size_t len);
static esp_err_t bl0910_spi_read(bl0910_handle_t* handle, uint8_t* tx_data, uint8_t* rx_data, size_t len);
static esp_err_t bl0910_uart_write(bl0910_handle_t* handle, uint8_t* data, size_t len);
static esp_err_t bl0910_uart_read(bl0910_handle_t* handle, uint8_t* data, size_t len);

/* Вычисление контрольной суммы: сумма первых 5 байтов => &=0xFF => ^=0xFF */
static uint8_t bl0910_checksum_calc(uint8_t* data) {
  uint8_t checksum = 0;
  for(int i = 0; i < 5; i++) { checksum += data[i]; }
  checksum &= 0xFF;
  checksum ^= 0xFF;
  return checksum;
}

/* Проверка контрольной суммы */
static bool bl0910_checksum_check(uint8_t* data) {
  uint8_t checksum = bl0910_checksum_calc(data);
  return (checksum == data[5]);
}

/* Запись по SPI */
static esp_err_t bl0910_spi_write(bl0910_handle_t* handle, uint8_t* tx_data, size_t len) {
  if(spi_handle == NULL) return ESP_ERR_INVALID_STATE;
  spi_transaction_t trans = {
      .length    = len * 8,
      .tx_buffer = tx_data,
      .rx_buffer = NULL,
  };
  esp_err_t ret = spi_device_transmit(spi_handle, &trans);
  if(ret != ESP_OK) ESP_LOGE(TAG, "SPI Transmit Failed: %s", esp_err_to_name(ret));
  return ret;
}

/* Чтение по SPI */
static esp_err_t bl0910_spi_read(bl0910_handle_t* handle, uint8_t* tx_data, uint8_t* rx_data, size_t len) {
  if(spi_handle == NULL) return ESP_ERR_INVALID_STATE;
  spi_transaction_t trans = {
      .length    = len * 8,
      .tx_buffer = tx_data,
      .rx_buffer = rx_data,
  };
  esp_err_t ret = spi_device_transmit(spi_handle, &trans);
  if(ret != ESP_OK) ESP_LOGE(TAG, "SPI Transmit Failed: %s", esp_err_to_name(ret));
  return ret;
}

/* Запись по UART */
static esp_err_t bl0910_uart_write(bl0910_handle_t* handle, uint8_t* data, size_t len) {
  int bytes_written = uart_write_bytes(handle->config.uart.uart_num, (const char*) data, len);
  if(bytes_written != len) {
    ESP_LOGE(TAG, "UART Write Failed: Wrote %d/%d Bytes", bytes_written, len);
    return ESP_FAIL;
  }
  return ESP_OK;
}

/* Чтение по UART */
static esp_err_t bl0910_uart_read(bl0910_handle_t* handle, uint8_t* data, size_t len) {
  int bytes_read = uart_read_bytes(handle->config.uart.uart_num, data, len, pdMS_TO_TICKS(BL0910_UART_READ_DELAY_MS));
  if(bytes_read != len) {
    ESP_LOGE(TAG, "UART Read Failed: Read %d/%d Bytes", bytes_read, len);
    return ESP_FAIL;
  }
  return ESP_OK;
}

/* Инициализация SPI */
static esp_err_t bl0910_init_spi(bl0910_handle_t* handle) {
  spi_bus_config_t bus_cfg = {
      .mosi_io_num     = handle->config.spi.mosi_pin,
      .miso_io_num     = handle->config.spi.miso_pin,
      .sclk_io_num     = handle->config.spi.sclk_pin,
      .quadwp_io_num   = -1,
      .quadhd_io_num   = -1,
      .max_transfer_sz = 32,
  };

  spi_device_interface_config_t dev_cfg = {
      .clock_speed_hz = handle->config.spi.clock_speed_hz,
      .mode           = 1, /* SPI mode 1 (CPOL=0, CPHA=1) */
      .spics_io_num   = handle->config.spi.cs_pin,
      .queue_size     = 1,
      .flags          = SPI_DEVICE_HALFDUPLEX,
  };

  esp_err_t ret = spi_bus_initialize(handle->config.spi.spi_host, &bus_cfg, SPI_DMA_DISABLED);
  if(ret != ESP_OK) {
    ESP_LOGE(TAG, "Init SPI Bus Failed: %s", esp_err_to_name(ret));
    return ret;
  }

  ret = spi_bus_add_device(handle->config.spi.spi_host, &dev_cfg, &spi_handle);
  if(ret != ESP_OK) {
    ESP_LOGE(TAG, "SPI Device Add Failed: %s", esp_err_to_name(ret));
    spi_bus_free(handle->config.spi.spi_host);
  }

  return ret;
}

/* Инициализация UART */
static esp_err_t bl0910_init_uart(bl0910_handle_t* handle) {
  uart_config_t uart_cfg = {
      .baud_rate = handle->config.uart.baud_rate,
      .data_bits = UART_DATA_8_BITS,
      .parity    = UART_PARITY_DISABLE,
      .stop_bits = UART_STOP_BITS_1,
      .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
  };

  esp_err_t ret = uart_param_config(handle->config.uart.uart_num, &uart_cfg);
  if(ret != ESP_OK) {
    ESP_LOGE(TAG, "UART Param Config Failed: %s", esp_err_to_name(ret));
    return ret;
  }

  ret = uart_set_pin(handle->config.uart.uart_num, handle->config.uart.tx_pin, handle->config.uart.rx_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  if(ret != ESP_OK) {
    ESP_LOGE(TAG, "UART Pin Config Failed: %s", esp_err_to_name(ret));
    return ret;
  }

  ret = uart_driver_install(handle->config.uart.uart_num, 256, 256, 0, NULL, 0);
  if(ret != ESP_OK) { ESP_LOGE(TAG, "UART Driver Install Failed: %s", esp_err_to_name(ret)); }

  return ret;
}

/* Запись в регистр (общая для обоих интерфейсов) */
esp_err_t bl0910_write_reg(bl0910_handle_t* handle, uint8_t reg, uint32_t data) {
  uint8_t packet[6] = {0};
  packet[0]         = BL0910_WRITE_COMMAND;
  packet[1]         = reg;
  packet[2]         = (data >> 16) & 0xFF;
  packet[3]         = (data >> 8) & 0xFF;
  packet[4]         = data & 0xFF;
  packet[5]         = bl0910_checksum_calc(packet);
  if(handle->iface == BL0910_IFACE_SPI) return bl0910_spi_write(handle, packet, 6);
  else return bl0910_uart_write(handle, packet, 6);
}

/* Чтение регистра (общий для обоих интерфейсов) */
esp_err_t bl0910_read_reg(bl0910_handle_t* handle, uint8_t reg, int32_t* data) {
  uint8_t tx_packet[6] = {0};
  uint8_t rx_packet[6] = {0};

  tx_packet[0]         = BL0910_READ_COMMAND;
  tx_packet[1]         = reg;

  if(handle->iface == BL0910_IFACE_SPI) {
    /* Для SPI необходимо отправить команду, а затем прочитать ответ */
    esp_err_t ret = bl0910_spi_read(handle, tx_packet, rx_packet, 6);
    if(ret != ESP_OK) return ret;
  } else {
    /* Для UART сначала напишем команду, а затем читаем ответ */
    esp_err_t ret = bl0910_uart_write(handle, tx_packet, 2);
    if(ret != ESP_OK) return ret;
    vTaskDelay(pdMS_TO_TICKS(5));
    ret = bl0910_uart_read(handle, rx_packet, 6);
    if(ret != ESP_OK) return ret;
  }

  if(!bl0910_checksum_check(rx_packet)) {
    ESP_LOGW(TAG, "Checksum error for register 0x%02X", reg);
    return ESP_ERR_INVALID_CRC;
  }

  /* Преобразовать в 24-битное знаковое значение */
  *data = ((int32_t) ((int8_t) rx_packet[2]) << 16) | ((uint32_t) rx_packet[3] << 8) | (uint32_t) rx_packet[4];

  return ESP_OK;
}

/* Мягкий сброс */
esp_err_t bl0910_soft_reset(bl0910_handle_t* handle) { return bl0910_write_reg(handle, BL0910_REG_SOFT_RESET, 0x5A5A5A); }

/* Включение/отключение защиты пользователя от записи */
esp_err_t bl0910_set_write_protect(bl0910_handle_t* handle, bool enable) {
  uint32_t data = enable ? 0x005555 : 0x000000;
  return bl0910_write_reg(handle, BL0910_REG_USR_WRPROT, data);
}

/* Установить коэффициенты усиления PGA */
esp_err_t bl0910_set_gain(bl0910_handle_t* handle, uint32_t gain1, uint32_t gain2) {
  esp_err_t ret;
  ret = bl0910_set_write_protect(handle, true);
  if(ret != ESP_OK) return ret;
  ret = bl0910_write_reg(handle, BL0910_REG_GAIN1, gain1);
  if(ret != ESP_OK) return ret;
  ret = bl0910_write_reg(handle, BL0910_REG_GAIN2, gain2);
  if(ret != ESP_OK) return ret;
  ret = bl0910_set_write_protect(handle, false);
  return ret;
}

/* Установить режим измерения постоянного тока */
esp_err_t bl0910_set_dc_mode(bl0910_handle_t* handle) {
  esp_err_t ret;
  ret = bl0910_set_write_protect(handle, true);
  if(ret != ESP_OK) return ret;
  ret = bl0910_write_reg(handle, BL0910_REG_MODE1, 0x0007FF);
  if(ret != ESP_OK) return ret;
  ret = bl0910_write_reg(handle, BL0910_REG_MODE2, 0x2AAAAA);
  if(ret != ESP_OK) return ret;
  ret = bl0910_set_write_protect(handle, false);
  return ret;
}

/* Установить режим измерения переменного тока (по умолчанию после сброса) */
esp_err_t bl0910_set_ac_mode(bl0910_handle_t* handle) {
  esp_err_t ret;
  ret = bl0910_set_write_protect(handle, true);
  if(ret != ESP_OK) return ret;
  ret = bl0910_write_reg(handle, BL0910_REG_MODE1, 0x000000);
  if(ret != ESP_OK) return ret;
  ret = bl0910_write_reg(handle, BL0910_REG_MODE2, 0x000000);
  if(ret != ESP_OK) return ret;
  ret = bl0910_set_write_protect(handle, false);
  return ret;
}

/* Получить напряжение (канал 11) */
esp_err_t bl0910_get_voltage(bl0910_handle_t* handle, float* voltage) {
  int32_t   reg_value;
  esp_err_t ret = bl0910_read_reg(handle, BL0910_REG_RMS_11, &reg_value);
  if(ret != ESP_OK) return ret;
  *voltage = (float) reg_value / handle->kv;
  return ESP_OK;
}

/* Получить ток на указанном канале */
esp_err_t bl0910_get_current(bl0910_handle_t* handle, uint8_t channel, float* current) {
  uint8_t reg;
  switch(channel) {
    case 1: reg = BL0910_REG_RMS_1; break;
    case 2: reg = BL0910_REG_RMS_2; break;
    case 3: reg = BL0910_REG_RMS_3; break;
    case 4: reg = BL0910_REG_RMS_4; break;
    case 5: reg = BL0910_REG_RMS_5; break;
    case 6: reg = BL0910_REG_RMS_6; break;
    case 7: reg = BL0910_REG_RMS_7; break;
    case 8: reg = BL0910_REG_RMS_8; break;
    case 9: reg = BL0910_REG_RMS_9; break;
    case 10: reg = BL0910_REG_RMS_10; break;
    default: return ESP_ERR_INVALID_ARG;
  }
  int32_t   reg_value;
  esp_err_t ret = bl0910_read_reg(handle, reg, &reg_value);
  if(ret != ESP_OK) { return ret; }
  *current = (float) reg_value / handle->ki;
  return ESP_OK;
}

/* Получить мощность на указанном канале */
esp_err_t bl0910_get_power(bl0910_handle_t* handle, uint8_t channel, float* power) {
  uint8_t reg;
  switch(channel) {
    case 1: reg = BL0910_REG_WATT_1; break;
    case 2: reg = BL0910_REG_WATT_2; break;
    case 3: reg = BL0910_REG_WATT_3; break;
    case 4: reg = BL0910_REG_WATT_4; break;
    case 5: reg = BL0910_REG_WATT_5; break;
    case 6: reg = BL0910_REG_WATT_6; break;
    case 7: reg = BL0910_REG_WATT_7; break;
    case 8: reg = BL0910_REG_WATT_8; break;
    case 9: reg = BL0910_REG_WATT_9; break;
    case 10: reg = BL0910_REG_WATT_10; break;
    default: return ESP_ERR_INVALID_ARG;
  }
  int32_t   reg_value;
  esp_err_t ret = bl0910_read_reg(handle, reg, &reg_value);
  if(ret != ESP_OK) { return ret; }
  *power = (float) reg_value / handle->kp;
  return ESP_OK;
}

/* Получить энергию на указанном канале */
esp_err_t bl0910_get_energy(bl0910_handle_t* handle, uint8_t channel, float* energy) {
  uint8_t reg;
  switch(channel) {
    case 1: reg = BL0910_REG_CF_CNT_1; break;
    case 2: reg = BL0910_REG_CF_CNT_2; break;
    case 3: reg = BL0910_REG_CF_CNT_3; break;
    case 4: reg = BL0910_REG_CF_CNT_4; break;
    case 5: reg = BL0910_REG_CF_CNT_5; break;
    case 6: reg = BL0910_REG_CF_CNT_6; break;
    case 7: reg = BL0910_REG_CF_CNT_7; break;
    case 8: reg = BL0910_REG_CF_CNT_8; break;
    case 9: reg = BL0910_REG_CF_CNT_9; break;
    case 10: reg = BL0910_REG_CF_CNT_10; break;
    default: return ESP_ERR_INVALID_ARG;
  }
  int32_t   reg_value;
  esp_err_t ret = bl0910_read_reg(handle, reg, &reg_value);
  if(ret != ESP_OK) { return ret; }
  *energy = (float) reg_value * handle->ke;
  return ESP_OK;
}

/* Получить частоту линии */
esp_err_t bl0910_get_frequency(bl0910_handle_t* handle, float* frequency) {
  int32_t   period;
  esp_err_t ret = bl0910_read_reg(handle, BL0910_REG_PERIOD, &period);
  if(ret != ESP_OK) return ret;
  if(period > 0) *frequency = 10000000.0f / (float) period;
  else *frequency = 0;
  return ESP_OK;
}

/* Определите внутреннюю температуру */
esp_err_t bl0910_get_temperature(bl0910_handle_t* handle, float* temperature) {
  int32_t   tps1;
  esp_err_t ret = bl0910_read_reg(handle, BL0910_REG_TPS1, &tps1);
  if(ret != ESP_OK) return ret;
  *temperature = ((float) (tps1 - 64) * 12.5f / 59.0f) - 40.0f; /* Расчет: (TPS1 - 64) * 12.5 / 59 - 40 */
  return ESP_OK;
}

/* Установите калибровочные коэффициенты */
void bl0910_set_coefficients(bl0910_handle_t* handle, float ki, float kv, float kp, float ke) {
  handle->ki = ki;
  handle->kv = kv;
  handle->kp = kp;
  handle->ke = ke;
}

/* Получить калибровочные коэффициенты */
void bl0910_get_coefficients(bl0910_handle_t* handle, float* ki, float* kv, float* kp, float* ke) {
  if(ki) *ki = handle->ki;
  if(kv) *kv = handle->kv;
  if(kp) *kp = handle->kp;
  if(ke) *ke = handle->ke;
}

/* Инициализация драйвера */
esp_err_t bl0910_init(bl0910_handle_t* handle, bl0910_iface_t iface) {
  if(handle == NULL) return ESP_ERR_INVALID_ARG;
  handle->iface = iface;
  handle->vref  = BL0910_DEFAULT_VREF;
  handle->ki    = BL0910_DEFAULT_KI;
  handle->kv    = BL0910_DEFAULT_KV;
  handle->kp    = BL0910_DEFAULT_KP;
  handle->ke    = BL0910_DEFAULT_KE;
  esp_err_t ret;

  if(iface == BL0910_IFACE_SPI) {
    ret = bl0910_init_spi(handle);
    if(ret != ESP_OK) return ret;
  } else {
    ret = bl0910_init_uart(handle);
    if(ret != ESP_OK) return ret;
  }

  /* Выполняем мягкий сброс */
  ret = bl0910_soft_reset(handle);
  if(ret != ESP_OK) {
    ESP_LOGE(TAG, "Soft reset failed");
    return ret;
  }
  vTaskDelay(pdMS_TO_TICKS(10));

  /* Настройка параметров по умолчанию */
  ret = bl0910_set_write_protect(handle, true);
  if(ret != ESP_OK) return ret;

  /* Коэффициент усиления по умолчанию (0 = 1x для всех каналов) */
  ret = bl0910_write_reg(handle, BL0910_REG_GAIN1, 0x000000);
  if(ret != ESP_OK) return ret;

  ret = bl0910_write_reg(handle, BL0910_REG_GAIN2, 0x000000);
  if(ret != ESP_OK) return ret;

  /* Настройка датчика температуры */
  ret = bl0910_write_reg(handle, BL0910_REG_TPS_CTRL, 0x0007FF);
  if(ret != ESP_OK) return ret;

  /* Настройка fast RMS */
  ret = bl0910_write_reg(handle, BL0910_REG_FAST_RMS_CTRL, 0x40FFFF);
  if(ret != ESP_OK) return ret;

  ret = bl0910_set_write_protect(handle, false);
  ESP_LOGI(TAG, "Init BL0910");
  return ret;
}

/* Деинициализация драйвера */
esp_err_t bl0910_deinit(bl0910_handle_t* handle) {
  if(handle == NULL) return ESP_ERR_INVALID_ARG;
  if(handle->iface == BL0910_IFACE_SPI) {
    if(spi_handle) {
      spi_bus_remove_device(spi_handle);
      spi_handle = NULL;
    }
    spi_bus_free(handle->config.spi.spi_host);
  } else uart_driver_delete(handle->config.uart.uart_num);
  ESP_LOGI(TAG, "DeInit BL0910");
  return ESP_OK;
}
