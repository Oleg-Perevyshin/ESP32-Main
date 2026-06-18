/* components/system_console/system_console.c */
#include "system_console.h"

#include <driver/uart.h>
#include <driver/usb_serial_jtag.h>
#include <esp_chip_info.h>
// #include <esp_flash.h>
#include <freertos/FreeRTOS.h>
#include <stdint.h>
#include <string.h>

#include "../../common/common.h"
#include "../../interfaces/interfaces.h"

/* ********************************************************** */
/* Настройки отладочного порта UART */
#define DEBUG_BUFFER_SIZE 4096
#define DEBUG_PORT_NUM    0

/* ********************************************************** */
/* Служебные символы форматирования пакета */
/* Пакет имеет вид: [SOH] HEADER [US] ARGUMENT [STX] VALUE [ETX] CRC8 [EOT] */
#define SOH               0x01 /* Начало пакета */
#define US                0x1F /* Разделитель заголовка и аргумента в пакете */
#define STX               0x02 /* Начало данных в пакете */
#define ETX               0x03 /* Конец данных в пакете */
#define EOT               0x04 /* Конец пакета */

/* Глобальные переменные для управления состоянием */
static TaskHandle_t debug_task_handle   = NULL;
static debug_port_t current_active_port = DEBUG_NONE;

/* Передача пакета в отладочный порт */
/* Пакет имеет вид: [SOH] HEADER [US] ARGUMENT [STX] VALUE [ETX] CRC8 [US] FHS [EOT] */
void DEBUG_PRINT(const char* header, const char* argument, const char* format, ...) {
  /* Проверяем режим и входные данные */
  if(config.DebLevel == LEVEL_LOG_OFF) return;
  if(header == NULL || argument == NULL || format == NULL) {
    DEBUG_PRINT(LOG_ERROR, "LOG", "Invalid Input Data");
    return;
  }

  /* Проверяем уровень отладки перед обработкой аргументов */
  bool should_print = false;
  switch(config.DebLevel) {
    case LEVEL_LOG_ERROR: should_print = (strcmp(header, "ER!") == 0 || strcmp(header, LOG_ERROR) == 0); break;
    case LEVEL_LOG_WARNING:
      should_print = (strcmp(header, "ER!") == 0 || strcmp(header, LOG_ERROR) == 0 || strcmp(header, "WR!") == 0 || strcmp(header, LOG_WARNING) == 0);
      break;
    case LEVEL_LOG_INFO:
      should_print = (strcmp(header, "ER!") == 0 || strcmp(header, LOG_ERROR) == 0 || strcmp(header, "WR!") == 0 || strcmp(header, LOG_WARNING) == 0 ||
                      strcmp(header, "INFO") == 0 || strcmp(header, LOG_INFO) == 0);
      break;
    case LEVEL_LOG_DEBUG: should_print = true; break;
    default: return;
  }
  if(!should_print) return;

  /* Обрабатываем входные данные */
  va_list args;
  va_start(args, format);

  {  // копия для безопасного vsnprintf
    va_list args_copy;
    va_copy(args_copy, args);

    // считаем размер
    size_t value_size = vsnprintf(NULL, 0, format, args_copy) + 1;
    va_end(args_copy);

    char* message = malloc(value_size);
    if(message == NULL) {
      va_end(args);
      DEBUG_PRINT(LOG_ERROR, "LOG", "Memory Allocation");
      return;
    }
    free(message);
  }

  size_t value_size = vsnprintf(NULL, 0, format, args) + 1;
  va_end(args);

  if(value_size > DEBUG_BUFFER_SIZE) {
    DEBUG_PRINT(LOG_ERROR, "LOG", "Data Size Exceeded");
    return;
  }

  char* message = malloc(value_size);
  if(message == NULL) {
    DEBUG_PRINT(LOG_ERROR, "LOG", "Memory Allocation");
    return;
  }

  va_start(args, format);
  vsnprintf(message, value_size, format, args);
  va_end(args);

  /* Вычисляем размер пакета */
  size_t header_len   = strlen(header);
  size_t argument_len = strlen(argument);
  size_t message_len  = strlen(message);

  /* Формируем данные для CRC */
  size_t crc_data_len = header_len + argument_len + message_len;
  char*  crc_data     = malloc(crc_data_len + 1);
  if(crc_data == NULL) {
    free(message);
    DEBUG_PRINT(LOG_ERROR, "LOG", "CRC Buffer Allocation");
    return;
  }

  snprintf(crc_data, crc_data_len + 1, "%s%s%s", header, argument, message);

  /* Вычисляем CRC */
  uint8_t calc_crc = get_crc_8((const uint8_t*) crc_data, crc_data_len, true);
  free(crc_data);

  /* Формируем полный пакет */
  uint32_t fhs       = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
  size_t   pack_size = 1 + header_len + 1 + argument_len + 1 + message_len + 1 + 2 + 1 + 10 + 1 + 1 + 1;

  if(pack_size > DEBUG_BUFFER_SIZE) {
    free(message);
    DEBUG_PRINT(LOG_ERROR, "LOG", "Large Packet");
    return;
  }

  char* packet = malloc(pack_size);
  if(packet == NULL) {
    free(message);
    DEBUG_PRINT(LOG_ERROR, "LOG", "Packet Buffer Allocation");
    return;
  }

  /* Формируем пакет и отправляем */
  int len = snprintf(packet, pack_size, "%c%s%c%s%c%s%c%02X%c%u%c\n", SOH, header, US, argument, STX, message, ETX, calc_crc, US, (unsigned int) fhs, EOT);
  if(len > 0 && len < pack_size) {
    if(config.DebPort == DEBUG_UART && uart_is_driver_installed(DEBUG_PORT_NUM)) uart_write_bytes(DEBUG_PORT_NUM, packet, len);

#ifdef SOC_USB_SERIAL_JTAG_SUPPORTED
    if(config.DebPort == DEBUG_USB && usb_serial_jtag_is_driver_installed()) usb_serial_jtag_write_bytes(packet, len, pdMS_TO_TICKS(100));
#endif
  } else DEBUG_PRINT(LOG_ERROR, "LOG", "Error Formatting Packet");

  free(message);
  free(packet);
}

/* ********************************************************** */
/* Получение и обработка данных UART, пакет имеет вид: [SOH] HEADER [US] ARGUMENT [STX] VALUE [ETX] CRC8 [EOT] */
static void Task_RX_Debug_Port(void* arg) {
  /* Запоминаем текущий порт и настраиваем буфер для входящих данных */
  uint8_t* data = (uint8_t*) malloc(DEBUG_BUFFER_SIZE);
  if(!data) {
    DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Task Stopped, Error Memory Allocation");
    vTaskDelete(NULL);
  }

  while(1) {
    int package_length = 0;
    if(config.DebPort == DEBUG_UART) {
      package_length = uart_read_bytes(DEBUG_PORT_NUM, data, DEBUG_BUFFER_SIZE - 1, pdMS_TO_TICKS(100));
    } else if(config.DebPort == DEBUG_USB) {
#ifdef SOC_USB_SERIAL_JTAG_SUPPORTED
      package_length = usb_serial_jtag_read_bytes(data, (DEBUG_BUFFER_SIZE - 1), pdMS_TO_TICKS(100));
#endif
    }
#if defined(SATRACK)
    uart_write_bytes(1, data, package_length);
#else
    /* Нет данных — отдаём квант времени планировщику */
    if(package_length <= 0) {
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }

    /* Недостаточно или подозрительно много */
    if(package_length < 12 || package_length >= (int) DEBUG_BUFFER_SIZE) {
      if(config.DebPort == DEBUG_UART) uart_flush_input(DEBUG_PORT_NUM);
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }

    /* Закрываем пакет и быстрая начальная проверка */
    data[package_length] = '\0';
    if(data[0] != SOH || data[package_length - 1] != EOT) {
      data[0] = '\0';
      if(config.DebPort == DEBUG_UART) uart_flush_input(DEBUG_PORT_NUM);
      vTaskDelay(pdMS_TO_TICKS(5));
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Missing Frame Delimiters");
      continue;
    }

    /* Подготовка переменных */
    char*  header      = NULL;
    char*  argument    = NULL;
    char*  value       = NULL;
    cJSON* decodedJson = NULL;

    /* Поиск разделителей */
    char* header_start = (char*) (data + 1);
    char* us_pos       = strchr(header_start, US);
    if(!us_pos) goto cleanup;

    char* arg_start = us_pos + 1;
    char* stx_pos   = strchr(arg_start, STX);
    if(!stx_pos) goto cleanup;

    char* val_start = stx_pos + 1;
    char* etx_pos   = strchr(val_start, ETX);
    if(!etx_pos) goto cleanup;

    char* crc_start = etx_pos + 1;
    char* eot_pos   = strchr(crc_start, EOT);
    if(!eot_pos || (eot_pos != (char*) (data + package_length - 1))) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "EOT Position Invalid");
      goto cleanup;
    }

    /* Выделяем под строки (минимально нужно для downstream API) */
    size_t header_len = (size_t) (us_pos - header_start);
    size_t arg_len    = (size_t) (stx_pos - arg_start);
    size_t val_len    = (size_t) (etx_pos - val_start);
    size_t crc_len    = (size_t) (eot_pos - crc_start);

    if(header_len == 0 || arg_len == 0 || crc_len == 0) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Empty Segment");
      goto cleanup;
    }

    header = strndup(header_start, header_len);
    if(!header) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Header Allocation");
      goto cleanup;
    }

    argument = strndup(arg_start, arg_len);
    if(!argument) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Argument Allocation");
      goto cleanup;
    }

    value = strndup(val_start, val_len);
    if(!value) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Value Allocation");
      goto cleanup;
    }

    char* crc_str = strndup(crc_start, crc_len);
    if(!crc_str) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "CRC Allocation");
      goto cleanup;
    }
    uint8_t crc8 = (uint8_t) strtol(crc_str, NULL, 16);
    free(crc_str);

    // Опционально: сброс WDT перед тяжёлой работой
    // esp_task_wdt_reset();

    /* CRC входных данных: header+argument+value */
    size_t concat_len = header_len + arg_len + val_len;
    if(concat_len > DEBUG_BUFFER_SIZE - 1) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Concat too big");
      goto cleanup;
    }

    char* concat = (char*) malloc(concat_len + 1);
    if(!concat) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Concat Allocation");
      goto cleanup;
    }
    memcpy(concat, header_start, header_len);
    memcpy(concat + header_len, arg_start, arg_len);
    memcpy(concat + header_len + arg_len, val_start, val_len);
    concat[concat_len] = '\0';
    uint8_t calc_crc   = get_crc_8((const uint8_t*) concat, concat_len, true);
    free(concat);

    if(crc8 != calc_crc) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "CRC Not Match");
      goto cleanup;
    }

    // DEBUG_PRINT(LOG_DEBUG, "Debug Port Incoming Data", "%s | %s | %s", header, argument, value);

    decodedJson = cJSON_Parse(value);
    if(!decodedJson) goto cleanup;
    if(!cJSON_IsObject(decodedJson)) {
      DEBUG_PRINT(LOG_ERROR, "Task RX Debug", "Error JSON Structure");
      goto cleanup;
    }
    const char* dev_sn    = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(decodedJson, "DevSN"));
    const char* module_sn = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(decodedJson, "ModuleSN"));

    char sn[41]; /* Буфер для серийного номера */
    if(!dev_sn || !module_sn) {
      if(module_sn) snprintf(sn, sizeof(sn), "%s", module_sn);
      else if(dev_sn) snprintf(sn, sizeof(sn), "%s", dev_sn);
      else snprintf(sn, sizeof(sn), "%s", config.DevSN);
    }

    if(strcmp(header, "GET") == 0) {
      ParserGET(sn, DEBUG_PORT, argument, value);
    } else if(strcmp(header, "SET") == 0) {
      ParserSET(sn, DEBUG_PORT, argument, value);
    } else if(strcmp(header, "OK!") == 0) {
      ParserOK(sn, DEBUG_PORT, argument, value);
    } else if(strcmp(header, "ER!") == 0) {
      ParserER(sn, DEBUG_PORT, argument, value);
    } else {
      DEBUG_PRINT(LOG_ERROR, "Header", "Don't Exist");
    }

  /* Освобождение памяти */
  cleanup:
    if(decodedJson) cJSON_Delete(decodedJson);

    if(header) {
      free(header);
      header = NULL;
    }
    if(argument) {
      free(argument);
      argument = NULL;
    }
    if(value) {
      free(value);
      value = NULL;
    }
#endif
    data[0] = '\0';
    if(config.DebPort == DEBUG_UART) uart_flush_input(DEBUG_PORT_NUM);
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  DEBUG_PRINT(LOG_ERROR, "RX Debug Port", "Task Stopped");
  free(data);
  vTaskDelete(NULL);
}


/*******************************************/
static void Task_TX_Debug_Port(void* arg) {
  while(1) {
#if defined(CONFIG_USE_IMU)

    // DEBUG_PRINT(LOG_DEBUG, "Angles", "R: %.1f°, P: %.1f°, Y: %.1f°", config.Device_00_00_000_00.attitude.values.roll / 10.0f,
    //             config.Device_00_00_000_00.attitude.values.pitch / 10.0f, config.Device_00_00_000_00.attitude.values.yaw / 10.0f);

#endif
    vTaskDelay(pdMS_TO_TICKS(200));
  }

  DEBUG_PRINT(LOG_ERROR, "Magn", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
static void Deinit_Specific_Port(debug_port_t port) {
  if(port == DEBUG_UART) {
    uart_driver_delete(DEBUG_PORT_NUM);
    DEBUG_PRINT(LOG_DEBUG, "Debug Port", "UART Driver Unloaded");
  }
#if defined(SOC_USB_SERIAL_JTAG_SUPPORTED)
  else if(port == DEBUG_USB) {
    usb_serial_jtag_driver_uninstall();
    DEBUG_PRINT(LOG_DEBUG, "Debug Port", "USB Driver Unloaded");
  }
#endif
}

/* Инициализация отладочного порта UART */
void Init_Debug_Port(uint8_t priority, size_t task_size, debug_port_t new_port) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0 || new_port < 0 || new_port > 2) {
    vTaskDelay(pdMS_TO_TICKS(30000));
    esp_restart();
  }

  if(new_port == DEBUG_NONE) return;
  config.DebPort = new_port;

  /* Останавливаем текущую задачу */
  if(debug_task_handle != NULL) {
    vTaskSuspend(debug_task_handle);
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  /* Освобождаем порт только если он был инициализирован */
  Deinit_Specific_Port(current_active_port);
  current_active_port = DEBUG_NONE;
  vTaskDelay(pdMS_TO_TICKS(50));

  /* Инициализируем USB порт */
#if defined(SOC_USB_SERIAL_JTAG_SUPPORTED)
  if(config.DebPort == DEBUG_USB) {
    usb_serial_jtag_driver_config_t usb_serial_jtag_config = {
        .rx_buffer_size = DEBUG_BUFFER_SIZE,
        .tx_buffer_size = DEBUG_BUFFER_SIZE,
    };

    if(usb_serial_jtag_driver_install(&usb_serial_jtag_config) != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "Init Debug Port", "USB initialization failed");
      return;
    }
    if(debug_task_handle != NULL) vTaskResume(debug_task_handle);
  } else
#endif
  {
    if(uart_driver_install(DEBUG_PORT_NUM, DEBUG_BUFFER_SIZE, 0, 0, NULL, 0) != ESP_OK) fatal_error("Init Debug Port", "UART Driver Install Failed");
    uart_config_t uart_config = {
        .baud_rate  = 115200,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    if(uart_param_config(DEBUG_PORT_NUM, &uart_config) != ESP_OK ||
       uart_set_pin(DEBUG_PORT_NUM, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
      uart_driver_delete(DEBUG_PORT_NUM);
      fatal_error("Init Debug Port", "UART Configuration Failed");
    }
    if(debug_task_handle != NULL) vTaskResume(debug_task_handle);
  }

  current_active_port = config.DebPort;

  /* Создаем задачу */
  if(debug_task_handle == NULL) {
    if(xTaskCreate(Task_RX_Debug_Port, "Task RX Debug", task_size, NULL, priority, &debug_task_handle) != pdPASS) {
      Deinit_Specific_Port(current_active_port);
      current_active_port = DEBUG_NONE;
      fatal_error("Init Debug Port", "Task Creation Failed");
    }
  }

  /* Создаем задачу */
  if(xTaskCreate(Task_TX_Debug_Port, "Task TX Debug", task_size, NULL, priority, NULL) != pdPASS) {
    Deinit_Specific_Port(current_active_port);
    current_active_port = DEBUG_NONE;
    fatal_error("Init Debug Port", "Task Creation Failed");
  }
  /* Вывод данных по чипу */
  // esp_chip_info_t chip_info;
  // esp_chip_info(&chip_info);
  // uint32_t flash_size;
  // if(esp_flash_get_size(NULL, &flash_size) != ESP_OK) fatal_error("Get Flash Size", "");
  // DEBUG_PRINT(LOG_INFO, "Chip Info", "Chip: %s | Core(s): %d | %s Flash: %" PRIu32 "MB | %s%s%s%s", CONFIG_IDF_TARGET, chip_info.cores,
  //             (chip_info.features & CHIP_FEATURE_EMB_FLASH) ? "Embedded" : "External", flash_size / (uint32_t) (1024 * 1024),
  //             (chip_info.features & CHIP_FEATURE_WIFI_BGN) ? "WiFi/" : "", (chip_info.features & CHIP_FEATURE_BT) ? "BT/" : "",
  //             (chip_info.features & CHIP_FEATURE_BLE) ? "BLE/" : "", (chip_info.features & CHIP_FEATURE_IEEE802154) ? "802.15.4 (Zigbee/Thread)" : "");

  DEBUG_PRINT(LOG_INFO, "Init Debug Port", config.DebPort == DEBUG_USB ? "USB" : "UART");
}