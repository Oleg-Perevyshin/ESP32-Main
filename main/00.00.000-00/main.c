/* main/00.00.000-00/main.c */
#include <driver/gpio.h>

#include "api_service.h"
#include "config_service.h"
#include "file_system.h"
#include "http_service.h"
#include "status_led.h"
#include "system_console.h"
#include "update_service.h"
#include "wifi_service.h"


/* ********************************************************** */
/* Главные параметры продукта */
static const config_params_t cfg = {
    .cat_dev_id              = "00.00.000-00",
    .dev_fw                  = 1,
    .model_description       = "POE-Device for IoT",
    .server_domain           = "cloud.poe-gw.keenetic.pro",
    .manufacturer            = "DevCloud",
    .manufacturer_url        = "https://cloud.poe-gw.keenetic.pro/",
    .device_url              = "https://cloud.poe-gw.keenetic.pro/products/00.00.000-00",
    .system_user             = "system_root",
    .system_password         = "system_password",
    .server_certificate_path = "/storage/Certificate.pem",
    .backup_config_path      = "/storage/BackupConfig.json",
};

/* Инициализация устройства */
void app_main(void) {
  vTaskDelay(pdMS_TO_TICKS(2500));       /* Стартовая задержка перед запуском приложения */
  Init_DefaultEventLoop();               /* Создаём системный цикл событий */

  Init_SC_Tx(SC_IFACE_UART);             /* Инициализация системной консоли (передатчик) */
  Init_SC_Rx(SC_IFACE_UART, 11, 4096);   /* Инициализация системной консоли (приемник) */

  Init_Status_Led(GPIO_NUM_13, 1, true); /* Инициализация светодиода СТАТУС */

  Init_Config_Service(&cfg);             /* Инициализация сервиса конфигураций и регистрация общих настроек */

  Init_API_EventGroup();                 /* Создание группы событий для API */
  Init_File_System();                    /* Инициализация файловой системы */
  Init_WiFi_Service(5, 5120);            /* Инициализация WiFi */
  Init_UDP_Service(8, 4096);             /* Инициализация сервиса UDP */
  Init_HTTP_Server(6, 2048);             /* Инициализация HTTP сервера */
  Init_HTTP_Client();                    /* Инициализация HTTP клиента и Web Socket */
  Init_Update_Service();                 /* Инициализация OTA менеджера */

  SC_LOG_I("App Started", "");
}
