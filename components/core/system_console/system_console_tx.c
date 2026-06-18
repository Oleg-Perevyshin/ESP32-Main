/* components/core/system_console/system_console_tx.c */
#include <driver/uart.h>
#include <driver/usb_serial_jtag.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include "config_service.h"
#include "system_console.h"


/* Максимальный размер пакета при передаче */
#define SC_MAX_PACKET 8192

/* Размеры буферов по умолчанию */
#define SC_TX_H_SIZE  5  /* Заголовок */
#define SC_TX_A_SIZE  64 /* Аргумент */

/* ********************************************************** */
/* Состояние TX компонента */
static struct {
  bool              init;           /* Флаг инициализации */
  sc_interface_t    iface;          /* Текущий интерфейс */
  log_level_t       log_level;      /* Уровень логирования */
  uint8_t*          tx_buffer;      /* Буфер в куче для пакета */
  size_t            tx_buffer_size; /* Размер буфера */
  SemaphoreHandle_t mutex;          /* Мьютекс для защиты буфера */
} SC_Tx = {0};

/* ********************************************************** */
/* Callback на изменение уровня логирования */
void SC_Callback_LogLevel_Changed(void) {
  if(mcfg.SCLogLevel >= LOG_LEVEL_OFF && mcfg.SCLogLevel <= LOG_LEVEL_DEBUG) SC_Tx.log_level = mcfg.SCLogLevel;
  else SC_Tx.log_level = LOG_LEVEL_INFO;
  SC_LOG_D("SC-Tx Callback", "SCLogLevel Changed: %u", mcfg.SCLogLevel);
}

/* ********************************************************** */
/* Установка уровня логирования */
void SC_Set_Level(log_level_t level) {
  if(level >= LOG_LEVEL_OFF && level <= LOG_LEVEL_DEBUG) SC_Tx.log_level = level;
  else SC_Tx.log_level = LOG_LEVEL_INFO;
}

/* ********************************************************** */
/* Неблокирующая отправка сообщения */
void SC_Log(const char* header, const char* arg, const char* format, ...) {
  /* Проверяем инициализацию интерфейса */
  if(!SC_Tx.init) return;

  /* Определяем уровень сообщения из заголовка и фильтруем по уровню */
  log_level_t msg_level = LOG_LEVEL_INFO;
  if(strcmp(header, LOG_FATAL_ERROR) == 0 || strcmp(header, LOG_ERROR) == 0) msg_level = LOG_LEVEL_ERROR;
  else if(strcmp(header, LOG_WARNING) == 0) msg_level = LOG_LEVEL_WARNING;
  else if(strcmp(header, LOG_INFO) == 0) msg_level = LOG_LEVEL_INFO;
  else if(strcmp(header, LOG_DEBUG) == 0) msg_level = LOG_LEVEL_DEBUG;
  else if(strcmp(header, "ER!") == 0) {
    header    = LOG_ERROR;
    msg_level = LOG_LEVEL_ERROR;
  } else if(strcmp(header, "GET") == 0 || strcmp(header, "SET") == 0 || strcmp(header, "OK!") == 0) {
    header    = LOG_INFO;
    msg_level = LOG_LEVEL_INFO;
  }
  if(msg_level > SC_Tx.log_level) return;

  /* Захватываем мьютекс - блокируемся до получения */
  if(xSemaphoreTake(SC_Tx.mutex, portMAX_DELAY) != pdTRUE) return;

  /* Очищаем буфер */
  memset(SC_Tx.tx_buffer, 0, SC_Tx.tx_buffer_size);

  /* Формируем сообщение прямо в буфер */
  size_t pos   = 0;
  size_t h_len = strnlen(header, SC_TX_H_SIZE - 1);
  size_t a_len = strnlen(arg, SC_TX_A_SIZE - 1);
  if(pos + 1 > SC_Tx.tx_buffer_size) goto overflow;
  SC_Tx.tx_buffer[pos++] = SC_SOH;

  if(pos + h_len > SC_Tx.tx_buffer_size) goto overflow;
  memcpy(&SC_Tx.tx_buffer[pos], header, h_len);
  pos += h_len;

  if(pos + 1 > SC_Tx.tx_buffer_size) goto overflow;
  SC_Tx.tx_buffer[pos++] = SC_US;

  if(pos + a_len > SC_Tx.tx_buffer_size) goto overflow;
  memcpy(&SC_Tx.tx_buffer[pos], arg, a_len);
  pos += a_len;

  if(pos + 1 > SC_Tx.tx_buffer_size) goto overflow;
  SC_Tx.tx_buffer[pos++] = SC_STX;

  size_t value_start     = pos;
  if(format && format[0] && pos < SC_Tx.tx_buffer_size) {
    size_t  max_value = SC_Tx.tx_buffer_size - pos - 32;
    va_list args;
    va_start(args, format);
    int written = vsnprintf((char*) &SC_Tx.tx_buffer[pos], max_value, format, args);
    va_end(args);
    if(written > 0) {
      if((size_t) written > max_value - 1) written = max_value - 1;
      pos += written;
    }
  }

  if(pos + 1 > SC_Tx.tx_buffer_size) goto overflow;
  SC_Tx.tx_buffer[pos++] = SC_ETX;

  size_t  value_len      = pos - value_start - 1;  // длина VALUE без ETX
  uint8_t crc            = 0;
  crc                    = get_crc8_espidf(0, (const uint8_t*) header, h_len);
  crc                    = get_crc8_espidf(crc, (const uint8_t*) arg, a_len);
  crc                    = get_crc8_espidf(crc, &SC_Tx.tx_buffer[value_start], value_len);

  if(pos + 2 > SC_Tx.tx_buffer_size) goto overflow;
  const char* hex        = "0123456789ABCDEF";
  SC_Tx.tx_buffer[pos++] = hex[(crc >> 4) & 0x0F];
  SC_Tx.tx_buffer[pos++] = hex[crc & 0x0F];

  if(pos + 1 > SC_Tx.tx_buffer_size) goto overflow;
  SC_Tx.tx_buffer[pos++] = SC_US;
  uint32_t free_heap     = esp_get_free_heap_size();
  int      written       = snprintf((char*) &SC_Tx.tx_buffer[pos], SC_Tx.tx_buffer_size - pos, "%lu", (unsigned long) free_heap);
  if(written > 0) pos += written;

  if(pos + 2 > SC_Tx.tx_buffer_size) goto overflow;
  SC_Tx.tx_buffer[pos++] = SC_EOT;
  SC_Tx.tx_buffer[pos++] = '\n';

  /* Отправляем */
  if(SC_Tx.iface == SC_IFACE_UART && uart_is_driver_installed(SC_UART_NUM)) {
    uart_write_bytes(SC_UART_NUM, (char*) SC_Tx.tx_buffer, pos);
  }
#ifdef SOC_USB_SERIAL_JTAG_SUPPORTED
  else if(SC_Tx.iface == SC_IFACE_USB && usb_serial_jtag_is_driver_installed()) {
    usb_serial_jtag_write_bytes(SC_Tx.tx_buffer, pos, pdMS_TO_TICKS(50));
  }
#endif

  /* Освобождаем мьютекс */
  xSemaphoreGive(SC_Tx.mutex);
  return;

overflow:
  /* Принудительно завершаем пакет */
  const char err_marker[] = {SC_EOT, '\n'};
  if(SC_Tx.iface == SC_IFACE_UART && uart_is_driver_installed(SC_UART_NUM)) {
    uart_write_bytes(SC_UART_NUM, err_marker, 2);
  }
#ifdef SOC_USB_SERIAL_JTAG_SUPPORTED
  else if(SC_Tx.iface == SC_IFACE_USB && usb_serial_jtag_is_driver_installed()) {
    usb_serial_jtag_write_bytes(err_marker, 2, pdMS_TO_TICKS(50));
  }
#endif
  SC_Tx.tx_buffer[0] = '\0';
  xSemaphoreGive(SC_Tx.mutex);
}

/* ********************************************************** */
/* Инициализация передатчика системной консоли */
void Init_SC_Tx(sc_interface_t iface) {
  /* Проверка повторной инициализации */
  if(SC_Tx.init) return;

  /* Выделяем TX буфер */
  SC_Tx.tx_buffer_size = SC_MAX_PACKET;
  SC_Tx.tx_buffer      = malloc(SC_Tx.tx_buffer_size);
  if(!SC_Tx.tx_buffer) {
    ESP_LOGE("Init SC-Tx", "Failed Allocate TX Buffer (%zu bytes)", SC_Tx.tx_buffer_size);
    return;
  }

  /* Создаем мьютекс */
  SC_Tx.mutex = xSemaphoreCreateMutex();
  if(!SC_Tx.mutex) {
    free(SC_Tx.tx_buffer);
    ESP_LOGE("Init SC-Tx", "Mutex Creation Failed");
    return;
  }

  /* Инициализация интерфейса */
  SC_Tx.iface = iface;
  if(iface == SC_IFACE_NONE) {
    ESP_LOGW("Init SC-Tx", "Interface Not Specified");
    return;
  }

  /* Инициализация UART интерфейса */
  else if(iface == SC_IFACE_UART) {
    uart_config_t uart_cfg = {
        .baud_rate  = 115200,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    if(uart_param_config(SC_UART_NUM, &uart_cfg) != ESP_OK ||
       uart_driver_install(SC_UART_NUM, SC_Tx.tx_buffer_size, SC_Tx.tx_buffer_size, 0, NULL, 0) != ESP_OK) {
      vSemaphoreDelete(SC_Tx.mutex);
      free(SC_Tx.tx_buffer);
      ESP_LOGE("Init SC-Tx", "UART Init Failed");
      return;
    }
  }
  /* Инициализация USB CDC интерфейса */
#ifdef SOC_USB_SERIAL_JTAG_SUPPORTED
  else if(iface == SC_IFACE_USB) {
    usb_serial_jtag_driver_config_t cfg = {
        .rx_buffer_size = SC_Tx.tx_buffer_size,
        .tx_buffer_size = SC_Tx.tx_buffer_size,
    };
    if(usb_serial_jtag_driver_install(&cfg) != ESP_OK) {
      vSemaphoreDelete(SC_Tx.mutex);
      free(SC_Tx.tx_buffer);
      ESP_LOGE("Init SC-Tx", "USB Init Failed");
      return;
    }
  }
#endif

  /* Устанавливаем уровень логирования */
  SC_Set_Level(LOG_LEVEL_DEBUG);

  SC_Tx.init = true;
  SC_LOG_I("Init SC-Tx", "");
}
