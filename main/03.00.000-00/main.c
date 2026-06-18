/* main/03.00.000-00/main.c */
#include <esp_event.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include "BMP580.h"
#include "SCD41.h"
#include "SGP41.h"
#include "Template.h"
#include "api_service.h"
#include "config_service.h"
#include "file_system.h"
#include "gp_out.h"
#include "http_service.h"
#include "i2c_service.h"
#include "system_console.h"
#include "update_service.h"
#include "wifi_service.h"


/* ********************************************************** */
/* Интеграция содержимого файлов в прошивку */
extern const char web_ui_yaml_gz_start[] asm("_binary_web_ui_yaml_gz_start");
extern const char web_ui_yaml_gz_end[] asm("_binary_web_ui_yaml_gz_end");

/* ********************************************************** */
/* Определяем конфигурацию выходов */
static const gpo_config_t gpo_configs[] = {
    {.pin = GPIO_NUM_5, .config_key = "GPO.R1", .active_level = 0, .default_state = 0, .default_delay = 0},
    {.pin = GPIO_NUM_2, .config_key = "GPO.R2", .active_level = 1, .default_state = 0, .default_delay = 0},
    {GPIO_NUM_NC, NULL, 0, 0, 0}, /* Терминатор */
};

/* ********************************************************** */
/* Задача измерения качества воздуха */
static void app_task(void* pvParameters) {
  while(1) {
    SC_LOG_I("Air Quality", "CO2: %u ppm | T: %d.%01d°C | RH: %u.%01u%% | VOC: %u (%s) | NOx: %u (%s)", scd41_data.co2_ppm,
             scd41_data.temp_celsius / 10,      /* целая часть температуры */
             abs(scd41_data.temp_celsius % 10), /* десятая часть температуры */
             scd41_data.hum_percent / 10,       /* целая часть влажности */
             scd41_data.hum_percent % 10,       /* десятая часть влажности */
             sgp41_data.voc_index, sgp41_data.voc_quality, sgp41_data.nox_index, sgp41_data.nox_quality);
    vTaskDelay(pdMS_TO_TICKS(10000));
  }

  SC_LOG_E("App Task", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Главные параметры продукта */
static const config_params_t cfg = {
    .cat_dev_id              = "03.00.000-00",
    .dev_fw                  = 1,
    .model_description       = "POE-Device for IoT",
    .server_domain           = "cloud.poe-gw.keenetic.pro",
    .manufacturer            = "DevCloud",
    .manufacturer_url        = "https://cloud.poe-gw.keenetic.pro/",
    .device_url              = "https://cloud.poe-gw.keenetic.pro/products/03.00.000-00",
    .system_user             = "system_root",
    .system_password         = "system_password",
    .server_certificate_path = "/storage/Certificate.pem",
    .backup_config_path      = "/storage/BackupConfig.json",
};

/* Инициализация устройства */
void app_main(void) {
  vTaskDelay(pdMS_TO_TICKS(2500));                                       /* Стартовая задержка перед запуском приложения */
  Init_DefaultEventLoop();                                               /* Создаём системный цикл событий */

  Init_SC_Tx(SC_IFACE_UART);                                             /* Инициализация системной консоли (передатчик) */
  Init_SC_Rx(SC_IFACE_UART, 11, 4096);                                   /* Инициализация системной консоли (приемник) */

  Init_Status_Led(GPIO_NUM_13, 1, true);                                 /* Инициализация светодиода СТАТУС */

  Init_Config_Service(&cfg);                                             /* Инициализация сервиса конфигураций и регистрация общих настроек */
  Init_GPO_Config("GPO", gpo_configs);                                   /* Регистрация конфигуоации GP-Out */
  Init_SGP41_Config("SGP41");                                            /* Регистрация конфигуоации SGP41 */
  Init_SCD41_Config("SCD41");                                            /* Регистрация конфигуоации SCD41 */
  Init_BMP580_Config("BMP580");                                          /* Регистрация конфигуоации BMP580 */

  Init_API_EventGroup();                                                 /* Создание группы событий для API */
  Init_File_System();                                                    /* Инициализация файловой системы */
  Init_WiFi_Service(5, 5120);                                            /* Инициализация WiFi */
  Init_UDP_Service(8, 4096);                                             /* Инициализация сервиса UDP */
  Init_HTTP_Server(6, 2048);                                             /* Инициализация HTTP сервера */
  Init_HTTP_Client();                                                    /* Инициализация HTTP клиента и Web Socket */
  Init_Update_Service();                                                 /* Инициализация OTA менеджера */

  Init_I2C_Service(I2C_NUM_0, "I2C0", GPIO_NUM_21, GPIO_NUM_22, 100000); /* Инициализация шины I2C */
  Register_SGP41(I2C_NUM_0, "SGP41", 0x59, 400000);                      /* Регистрация SGP41 */
  Register_SCD41(I2C_NUM_0, "SCD41", 0x62, 400000);                      /* Регистрация SCD41 */
  Register_BMP580(I2C_NUM_0, "BMP580", 0x47, 400000);                    /* Регистрация BMP580 */

  Init_SGP41();                                                          /* Инициализация SGP41 */
  Init_SCD41();                                                          /* Инициализация SCD41 */
  Init_BMP580();                                                         /* Инициализация BMP580 */

  /* ********************************************************** */
  /* Создаем задачу приложения */
  if(xTaskCreate(app_task, "App Task", 2048, NULL, 10, NULL) != pdPASS) Fatal_Error("Init App Task", "Failed Creation Task");
  SC_LOG_I("App Started", "");
}
