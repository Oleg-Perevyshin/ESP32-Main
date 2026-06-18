/* main/02.00.000-00/main.c */
/* База LoRa с 2 реле на базе модуля ESP32C3_SX1262 */
#include <esp_event.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include "ESP32C3_SX1262.h"
#include "api_service.h"
#include "config_service.h"
#include "ext_modules.h"
#include "file_system.h"
#include "gp_out.h"
#include "http_service.h"
#include "module_service.h"
#include "spi_service.h"
#include "status_led.h"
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
    {.pin = GPIO_NUM_1, .config_key = "GPO.R1", .active_level = 1, .default_state = 0, .default_delay = 0},
    {.pin = GPIO_NUM_2, .config_key = "GPO.R2", .active_level = 1, .default_state = 0, .default_delay = 0},
    {GPIO_NUM_NC, NULL, 0, 0, 0}, /* Терминатор */
};

extern main_cfg_t mcfg;
extern lora_cfg_t lora_cfg;

/* ********************************************************** */
/* Команды для работы с LoRa модулем */
void ModuleCapture(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  JSON* root = GetRootData((const char*) data);
  if(!root) return SC_LOG_W("ModuleCapture", "Failed Parse JSON");
  JSON* target_bus_id = JSON_GetObjectItem(root, "ModBusID");
  if(JSON_IsType(target_bus_id, JSON_CHECK_NUMBER)) {
    mcfg.TrgBusID = (uint8_t) target_bus_id->value_num;
    SC_LOG_D("ModuleCapture", "ModBusID: %d", mcfg.TrgBusID);
    lora_cfg.Mode = LORA_CAPTURE_MODE_TASK;
  }
  JSON_Delete(root);
}

/* ********************************************************** */
/* Главная задача */
static void app_task(void* pvParameters) {
  static uint8_t rx_data[255];
  static uint8_t tx_data[255];
  static uint8_t rx_len        = 0;
  static uint8_t tx_len        = 0;
  static uint8_t query_counter = 0;
  while(1) {
    /* Обработка полученных данных от LoRa */
    rx_len = LoRa_Rx_Data(rx_data, sizeof(rx_data));
    if(rx_len > 0) Print_HEX("Main Task Rx", rx_data, rx_len);

    /* Отправка пакетов "ЗАХВАТ" mcfg.TrgBusID или всем */
    if(lora_cfg.Mode == LORA_CAPTURE_MODE_TASK) {
      /* Отправка пакетов на захват */
      static TickType_t last_time = 0;
      TickType_t        now_time  = xTaskGetTickCount();
      if((now_time - last_time) >= pdMS_TO_TICKS(1000)) {
        protocol_command_t cmd = {
            .target_bus_id = mcfg.TrgBusID == 0x00 ? mcfg.TrgBusID = 0xFF : mcfg.TrgBusID,
            .return_bus_id = mcfg.DevBusID,
            .ha            = MAKE_HA(H_GET, A_MODULE_CAPTURE),
            .params        = NULL,
        };
        tx_len = Module_BuildBroadcastPacket(&cmd, 0, tx_data, sizeof(tx_data));
        if(tx_len > 0 && LoRa_Tx_Data(tx_data, tx_len) == ESP_OK) Print_HEX("Main Task Capture Tx", tx_data, tx_len);
        else SC_LOG_W("Main Task Capture Tx", "Send Failed, Will Retry");
        last_time = now_time;
        query_counter++;
      }
      if(query_counter >= 5) {
        query_counter = 0;
        mcfg.TrgBusID = 0xFF;
        lora_cfg.Mode = LORA_NORMAL_MODE_TASK;
        JSON* changed = Get_Dev_Config("LORA");
        if(changed) {
          meta_data_t meta = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
          WS_Send(&meta, changed, LOG_INFO, "LORA", "Normal Mode Started");
          JSON_Delete(changed);
        } else SC_LOG_E("Main Task Capture Tx", "Failed Create JSON Object");
      }
    }

    if(lora_cfg.Mode == LORA_NORMAL_MODE_TASK || lora_cfg.Mode == LORA_SERVICE_MODE_TASK) { /* Отправка пакетов для этих режимов */
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }

  SC_LOG_E("App Task", "Task Stopped");
  vTaskDelete(NULL);
}


/* ********************************************************** */
/* Главные параметры продукта */
static const config_params_t cfg = {
    .cat_dev_id              = "02.00.000-00",
    .dev_fw                  = 1,
    .model_description       = "POE-Device for IoT",
    .server_domain           = "cloud.poe-gw.keenetic.pro",
    .manufacturer            = "DevCloud",
    .manufacturer_url        = "https://cloud.poe-gw.keenetic.pro/",
    .device_url              = "https://cloud.poe-gw.keenetic.pro/products/02.00.000-00",
    .system_user             = "system_root",
    .system_password         = "system_password",
    .server_certificate_path = "/storage/Certificate.pem",
    .backup_config_path      = "/storage/BackupConfig.json",
};

/* Инициализация устройства */
void app_main(void) {
  vTaskDelay(pdMS_TO_TICKS(2500));                                            /* Стартовая задержка перед запуском приложения */
  Init_DefaultEventLoop();                                                    /* Создаём системный цикл событий */

  Init_SC_Tx(SC_IFACE_UART);                                                  /* Инициализация системной консоли (передатчик) */
  Init_SC_Rx(SC_IFACE_UART, 11, 4096);                                        /* Инициализация системной консоли (приемник) */

  Init_Status_Led(GPIO_NUM_0, 1, true);                                       /* Инициализация светодиода СТАТУС */

  Init_Config_Service(&cfg);                                                  /* Инициализация сервиса конфигураций и регистрация общих настроек */
  Init_GPO_Config("GPO", gpo_configs);                                        /* Регистрация конфигурации GP-Out */
  Init_ESP32C3_SX1262_Config("LORA");                                         /* Регистрация конфигурации ESP32C3_SX1262 */

  Init_API_EventGroup();                                                      /* Создание группы событий для API */
  Init_File_System();                                                         /* Инициализация файловой системы */
  Init_WiFi_Service(5, 5120);                                                 /* Инициализация WiFi */
  Init_UDP_Service(8, 4096);                                                  /* Инициализация сервиса UDP */
  Init_HTTP_Server(6, 2048);                                                  /* Инициализация HTTP сервера */
  Init_HTTP_Client();                                                         /* Инициализация HTTP клиента и Web Socket */
  Init_Update_Service();                                                      /* Инициализация OTA менеджера */

  Init_SPI_Service(SPI2_HOST, "SPI 2", GPIO_NUM_7, GPIO_NUM_6, GPIO_NUM_10);  /* Инициализация сервиса SPI (HOST, Name, MOSI, MISO, SCK) */
  Register_ESP32C3_SX1262_SPI(SPI2_HOST, GPIO_NUM_8, GPIO_NUM_5, GPIO_NUM_4); /* Регистрация и инициализация ESP32C3_SX1262 */

  Init_Ext_Modules("ExtMods");                                                /* Инициализация вируальных внешних модулей */

  /* ********************************************************** */
  /* Создаем задачу приложения */
  if(xTaskCreate(app_task, "App Task", 2048, NULL, 10, NULL) != pdPASS) Fatal_Error("Init App Task", "Failed Creation Task");
  SC_LOG_I("App Started", "");
}
