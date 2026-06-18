/* components/modules/gnss.c */
#include "gnss.h"

#if defined(CONFIG_USE_GNSS)

#include <driver/gpio.h>
#include <driver/uart.h>
#include <driver/usb_serial_jtag.h>
#include <freertos/FreeRTOS.h>
#include <string.h>

#include "../common/common.h"
#include "../core/system_console/system_console.h"

#if defined(CONFIG_USE_TAU951M_P2)
#include "../drivers/TAU951M-P2/driver.h"
#endif

/* ********************************************************** */
/* Настройки отладочного порта UART GNSS */
#define GNSS_BUFFER_SIZE (2048)
#define GNSS_PORT_NUM    1 /* Номер UART порта для GNSS модуля */

/* ********************************************************** */
/* Пины модуля GNSS */
#define GNSS_TX_PIN      17 /* Номер вывода TX */
#define GNSS_RX_PIN      18 /* Номер вывода RX */
#define GNSS_RESET       16 /* Номер вывода PRRSTX */
#define GNSS_BOOT        15 /* Номер вывода PRTRG */

/* Глобальные переменные для управления состоянием */
TaskHandle_t gnss_task_handle = NULL;

gnss_data_t gnss_data         = {0};
/* Callback функция для обновления глобальной структуры GNSS данных */
static void gnss_data_callback(gnss_data_t* data, void* user_data) {
  if(data && user_data) {
    gnss_data_t* target_data = (gnss_data_t*) user_data;
    memcpy(target_data, data, sizeof(gnss_data_t));
  }
}

/* Глобальная конфигурация драйвера */
static tau951m_driver_config_t g_gnss_config = {
    .uart_port     = GNSS_PORT_NUM,
    .baud_rate     = 115200,
    .data_callback = gnss_data_callback,
    .user_data     = &gnss_data,
};

/* ********************************************************** */
/* Функции для управления модулем */
tau951m_error_t         gnss_reconfigure_messages(uint8_t msg_id, uint8_t rate) { return tau951m_driver_configure_nmea(msg_id, rate); }
tau951m_error_t         gnss_request_position(void) { return tau951m_driver_request_nav_data(); }
tau951m_error_t         gnss_reset_module(void) { return tau951m_driver_reset(); }
tau951m_driver_stats_t* gnss_get_stats(void) { return tau951m_driver_get_stats(); }
tau951m_driver_status_t gnss_get_status(void) { return tau951m_driver_get_status(); }

/* ********************************************************** */
/* Получение и обработка данных GNSS */
static void Task_RX_GNSS(void* arg) {
  gpio_reset_pin(GNSS_BOOT);
  gpio_reset_pin(GNSS_RESET);
  gpio_set_direction(GNSS_RESET, GPIO_MODE_OUTPUT);
  gpio_set_level(GNSS_RESET, 0);
  vTaskDelay(pdMS_TO_TICKS(100));
  gpio_set_level(GNSS_RESET, 1);
  vTaskDelay(pdMS_TO_TICKS(100));
  gpio_set_direction(GNSS_BOOT, GPIO_MODE_OUTPUT);
  gpio_set_level(GNSS_BOOT, 1);

  /* Инициализация драйвера TAU951M-P2 */
  tau951m_error_t driver_result = tau951m_driver_init(&g_gnss_config);
  if(driver_result != TAU951M_OK) {
    DEBUG_PRINT(LOG_ERROR, "Task_RX_GNSS", "Initialize TAU951M Driver: %d", driver_result);
    vTaskDelete(NULL);
    return;
  }

  /* Запуск драйвера и конфигурация модуля */
  driver_result = tau951m_driver_start();
  if(driver_result != TAU951M_OK) {
    DEBUG_PRINT(LOG_ERROR, "Task_RX_GNSS", "Start TAU951M Driver: %d", driver_result);
    tau951m_driver_deinit();
    vTaskDelete(NULL);
    return;
  }

  uint8_t* data = (uint8_t*) malloc(GNSS_BUFFER_SIZE);
  if(!data) {
    DEBUG_PRINT(LOG_ERROR, "Task_RX_GNSS", "Memory allocation failed");
    tau951m_driver_deinit();
    vTaskDelete(NULL);
    return;
  }

  DEBUG_PRINT(LOG_INFO, "Task_RX_GNSS", "TAU951M-P2 Driver Started");

  gnss_reconfigure_messages(TAU951M_MSG_GGA, 1);                                                           /* Изменение частоты GGA сообщений на 1 Гц */
  gnss_request_position();                                                                                 /* Запрос текущей позиции */
  if(gnss_get_status() == TAU951M_STATUS_READY) DEBUG_PRINT(LOG_DEBUG, "Example", "GNSS module is ready"); /* Проверка статуса */

  while(1) {
    /* Читаем и обрабатываем данные */
    int package_length = uart_read_bytes(GNSS_PORT_NUM, data, GNSS_BUFFER_SIZE - 1, pdMS_TO_TICKS(10));
    if(package_length > 0) tau951m_driver_process_data(data, package_length);
    if(gnss_data.fix_state != TAU951M_STATUS_NO_FIX) {
      // api_manager_send_gnss_data(&gnss_data);
    }

    // /* Периодическая статистика */
    // static uint32_t stats_counter = 0;
    // if(++stats_counter >= 250) { /* 250 × 10ms = 2500 мс */
    //   stats_counter                 = 0;

    //   tau951m_driver_stats_t* stats = tau951m_driver_get_stats();
    //   DEBUG_PRINT(LOG_DEBUG, "GNSS Stats", "Total: %d, NMEA: %d, Binary: %d, Errors: %d", stats->total_messages, stats->nmea_messages,
    //   stats->binary_messages,
    //               stats->parse_errors + stats->checksum_errors);

    //   DEBUG_PRINT(LOG_DEBUG, "GNSS Data",
    //               "Fix: %d | Sat: %d | Lat: %.7f° Lon: %.7f° Alt: %.1fm | Speed: %.1fkm/h Heading: %.1f° | PDOP: %.2f HDOP: %.2f VDOP: %.2f",
    //               gnss_data.fix_state, gnss_data.sat_in_use, gnss_data.lat / 10000000.0, gnss_data.lon / 10000000.0, gnss_data.alt / 100.0,
    //               gnss_data.speed / 10.0, gnss_data.heading / 100.0, gnss_data.pdop / 100.0, gnss_data.hdop / 100.0, gnss_data.vdop / 100.0);
    // }

    vTaskDelay(pdMS_TO_TICKS(10));
  }

  free(data);
  tau951m_driver_deinit();
  DEBUG_PRINT(LOG_ERROR, "RX GNSS", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация GNSS модуля */
void Init_GNSS(uint8_t priority, size_t task_size) {
  vTaskDelay(pdMS_TO_TICKS(25));

  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) {
    DEBUG_PRINT(LOG_ERROR, "Init GNSS", "Invalid Input Data");
    vTaskDelay(pdMS_TO_TICKS(30000));
    esp_restart();
  }

  /* Создаем задачу */
  if(xTaskCreate(Task_RX_GNSS, "Task_RX_GNSS", task_size, NULL, priority, &gnss_task_handle) != pdPASS) {
    uart_driver_delete(GNSS_PORT_NUM);
    fatal_error("Init GNSS", "Task Creation Failed");
  }

  DEBUG_PRINT(LOG_INFO, "Init GNSS", "");
}

#endif