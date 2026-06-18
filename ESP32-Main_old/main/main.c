/* main/main.c */
#include "main.h"

#include <esp_event.h>
#include <esp_log.h>
#include <sdkconfig.h>

/* Подключаем компоненты проекта */
#include "../components/common/common.h"
#include "../components/core/file_storage/file_storage.h"
#include "../components/core/http_client/http_client.h"
#include "../components/core/http_server/http_server.h"
#include "../components/core/led_status/led_status.h"
#include "../components/core/nvs_storage/nvs_storage.h"
#include "../components/core/ota_manager/ota_manager.h"
#include "../components/core/resource_monitor/resource_monitor.h"
#include "../components/core/system_console/system_console.h"
#include "../components/core/udp_manager/udp_manager.h"
#include "../components/core/wifi_manager/wifi_manager.h"
#include "../components/interfaces/interfaces.h"
#include "../components/modules/display.h"
#include "../components/modules/ext_storage.h"
#include "../components/modules/gnss.h"
#include "../components/modules/imu.h"
#include "../components/modules/lora.h"
#include "../components/modules/magnetometer.h"
#include "../components/modules/relay.h"

/* Глобальная структура базовых настроек модуля */
main_config_t config = {0};

extern TaskHandle_t gnss_task_handle;
extern nvs_entry_t  imu_entries[];
extern nvs_entry_t  magn_entries[];

/* ------------------ Базовый массив ------------------ */
static nvs_entry_t base_entries[] = {
    {"DevRun", &config.DevRun, NVS_TYPE_U32, sizeof(config.DevRun), NULL},
    {"DevID", config.DevID, NVS_TYPE_STR, sizeof(config.DevID), NULL},
    {"DevSN", config.DevSN, NVS_TYPE_STR, sizeof(config.DevSN), NULL},
    {"DevModuleID", &config.DevModuleID, NVS_TYPE_U8, sizeof(config.DevModuleID), NULL},
    {"NewDevID", config.NewDevID, NVS_TYPE_STR, sizeof(config.NewDevID), NULL},
    {"NewDevFW", &config.NewDevFW, NVS_TYPE_U32, sizeof(config.NewDevFW), NULL},
    {"ModuleSN", config.ModuleSN, NVS_TYPE_STR, sizeof(config.ModuleSN), NULL},
    {"ModuleFW", &config.ModuleFW, NVS_TYPE_U32, sizeof(config.ModuleFW), NULL},
    {"CrcFW", &config.CrcFW, NVS_TYPE_U32, sizeof(config.CrcFW), NULL},
    {"DevName", config.DevName, NVS_TYPE_STR, sizeof(config.DevName), NULL},

    {"HostName", config.HostName, NVS_TYPE_STR, sizeof(config.HostName), NULL},
    {"DevTag", config.DevTag, NVS_TYPE_STR, sizeof(config.DevTag), NULL},
    {"WiFiMode", &config.WiFiMode, NVS_TYPE_U8, sizeof(config.WiFiMode), NULL},
    {"CapPortal", &config.CapPortal, NVS_TYPE_U8, sizeof(config.CapPortal), NULL},

    {"DebPort", &config.DebPort, NVS_TYPE_U8, sizeof(config.DebPort), NULL},
    {"DebLevel", &config.DebLevel, NVS_TYPE_U8, sizeof(config.DebLevel), NULL},
    {"DebColor", (uint8_t*) &config.DebColor, NVS_TYPE_BLOB, sizeof(config.DebColor), NULL},

    {"WebUser", config.WebUser, NVS_TYPE_STR, sizeof(config.WebUser), NULL},
    {"WebPsw", config.WebPsw, NVS_TYPE_STR, sizeof(config.WebPsw), NULL},

    {"StaSSID", config.StaSSID, NVS_TYPE_STR, sizeof(config.StaSSID), NULL},
    {"StaPSK", config.StaPSK, NVS_TYPE_STR, sizeof(config.StaPSK), NULL},
    {"IPMode", &config.IPMode, NVS_TYPE_U8, sizeof(config.IPMode), NULL},
    {"StaIP", config.StaIP, NVS_TYPE_STR, sizeof(config.StaIP), NULL},
    {"StaMS", config.StaMS, NVS_TYPE_STR, sizeof(config.StaMS), NULL},
    {"StaGW", config.StaGW, NVS_TYPE_STR, sizeof(config.StaGW), NULL},

    {"ApSSID", config.ApSSID, NVS_TYPE_STR, sizeof(config.ApSSID), NULL},
    {"ApPSK", config.ApPSK, NVS_TYPE_STR, sizeof(config.ApPSK), NULL},
    {"ApIP", config.ApIP, NVS_TYPE_STR, sizeof(config.ApIP), NULL},
    {"ApMS", config.ApMS, NVS_TYPE_STR, sizeof(config.ApMS), NULL},
    {"ApGW", config.ApGW, NVS_TYPE_STR, sizeof(config.ApGW), NULL},

    {"FSTotal", &config.FSTotal, NVS_TYPE_U8, sizeof(config.FSTotal), NULL},
    {"FSUsed", &config.FSUsed, NVS_TYPE_U8, sizeof(config.FSUsed), NULL},
    {"FSFree", &config.FSFree, NVS_TYPE_U8, sizeof(config.FSFree), NULL},
    {"FileCount", &config.FileCount, NVS_TYPE_U8, sizeof(config.FileCount), NULL},
    {"FSList", &config.FSList, NVS_TYPE_BLOB, sizeof(config.FSList), NULL},

    {"ModuleCount", &config.ModuleCount, NVS_TYPE_U8, sizeof(config.ModuleCount), NULL},
    {"ModuleList", &config.ModuleList, NVS_TYPE_BLOB, sizeof(config.ModuleList), NULL},

    /* Идентификаторы для работы в байтовом режиме с удаленными модуляи */
    {"ModuleID", &config.ModuleID, NVS_TYPE_U8, sizeof(config.ModuleID), NULL},
    {"TargetID", &config.TargetID, NVS_TYPE_U8, sizeof(config.TargetID), NULL},

    {NULL, NULL, 0, 0, NULL} /* Завершающий элемент */
};

config_group_t config_group[] = {
    {"Base", base_entries},
#if defined(CONFIG_USE_ICM42688)
    {"IMU", imu_entries},
#endif

#if defined(CONFIG_USE_RM3100)
    {"Magnetometer", magn_entries},
#endif

    {NULL, NULL} /* Завершающий элемент */
};


/* ********************************************************** */
/* Основная функция запуска всех сервисов проекта */
void app_main(void) {
  /* Стартовая задержка перед запуском приложения */
  vTaskDelay(pdMS_TO_TICKS(500));

  esp_err_t err = esp_event_loop_create_default();
  if(err != ESP_OK) {
    while(1) vTaskDelay(pdMS_TO_TICKS(1000));
  }

  /* Инициализация API менеджера */
  Init_API_Manager(5, 6 * 1024);

  /* Инициализация NVS хналилища */
  Init_NVS(7, 4 * 1024);

  /* Инициализация порта отладки (приоритет 5) */
  // Init_Debug_Port(5, 6 * 1024, config.DebPort);
  Init_Debug_Port(5, 6 * 1024, DEBUG_UART);
  flag_nvs_task = NVS_SAVE_CONFIG_TASK;

  /* Инициализация монитора ресурсов */
#if defined(CONFIG_USE_RESOURCE_MONITOR)
  Init_Resource_Monitor();
#endif

/* Инициализация светодиода Статус */
#if CONFIG_USE_STATUS_LED_MODE == 0   /* Disabled LED */
  DEBUG_PRINT(LOG_INFO, "Init Status Led", "Status Led Disabled");
#elif CONFIG_USE_STATUS_LED_MODE == 1 /* Simple LED */
  Init_Status_Led(13, 2 * 1024, false);
#elif CONFIG_USE_STATUS_LED_MODE == 2 /* SMART LED */
  Init_Status_Led(13, 2 * 1024, true);
#endif

/* Инициализация файловой системы */
#if CONFIG_USE_FILE_SYSTEM
  Init_File_System();
#endif

/* Инициализация WiFi */
#if defined(CONFIG_USE_WIFI_MANAGER)
  Init_WiFi_Manager(5, 5 * 1024);
#endif

/* Инициализация UDP менеджера */
#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_UDP_MANAGER)
  Init_UDP_Manager(6, 4 * 1024);
#endif

  /* Инициализация HTTP Сервера */
#if defined(CONFIG_USE_HTTP_SERVER)
  Init_HTTP_Server(5, 2 * 1024);
#endif

  /* Инициализация OTA менеджера */
#if defined(CONFIG_USE_OTA_MANAGER)
  Init_OTA_Manager(15, 4 * 1024);
#endif

  /* Инициализация HTTP Клиента */
#if defined(CONFIG_USE_HTTP_CLIENT)
  Init_HTTP_Client(5, 6 * 1024);
#endif

/* Инициализация дисплея */
#if defined(CONFIG_USE_DISPLAY)
  Init_Display(10, 8 * 1024);
#endif

/* Инициализация GNSS модуля */
#if defined(CONFIG_USE_GNSS)
  Init_GNSS(5, 3 * 1024);
#endif

/* Инициализация I2C интерфейса */
#if defined(CONFIG_USE_I2C_HOST_0) || defined(CONFIG_USE_I2C_HOST_1)
  Init_I2C_Bus(15, 5 * 1024);
#endif

/* Инициализация SPI интерфейса */
#if defined(CONFIG_USE_SPI_HOST_2) || defined(CONFIG_USE_SPI_HOST_3)
  Init_SPI_Bus(15, 6 * 1024);
#endif

/* Инициализация блока реле */
#if CONFIG_USE_RELAY
  Init_Relay(15, 4 * 1024);
#endif

#if defined(DEV_00_00_000_00)
  Init_Orientation(15, 4 * 1024);
#endif

  Update_ModuleList();

  /* Приложение успешно загрузилось */
  DEBUG_PRINT(LOG_INFO, "App Started", "");
}

// /* Глобальная структура описания ключей, значений и их типов для базовых настроек модуля */
// nvs_entry_t nvs_entries[] = {

// #if defined(CONFIG_USE_LORA)
//     /* Настройки локального модуля */
//     {"LoRaR1", &config.LoRaR1, NVS_TYPE_U8, sizeof(config.LoRaR1), NULL},
//     {"LoRaR1Del", &config.LoRaR1Del, NVS_TYPE_U8, sizeof(config.LoRaR1Del), NULL},
//     {"LoRaR2", &config.LoRaR2, NVS_TYPE_U8, sizeof(config.LoRaR2), NULL},
//     {"LoRaR2Del", &config.LoRaR2Del, NVS_TYPE_U8, sizeof(config.LoRaR2Del), NULL},
//     {"LoRaMode", &config.LoRaMode, NVS_TYPE_U8, sizeof(config.LoRaMode), NULL},
//     {"LoRaFRQ", &config.LoRaFRQ, NVS_TYPE_U16, sizeof(config.LoRaFRQ), NULL},
//     {"LoRaTxP", &config.LoRaTxP, NVS_TYPE_U8, sizeof(config.LoRaTxP), NULL},
//     {"LoRaBW", &config.LoRaBW, NVS_TYPE_U8, sizeof(config.LoRaBW), NULL},
//     {"LoRaSF", &config.LoRaSF, NVS_TYPE_U8, sizeof(config.LoRaSF), NULL},
// #endif

// #if defined(CONFIG_USE_RM3100) && defined(CONFIG_USE_RM3100)
//     /* Настройки магнитометра RM3100 */
//     {"RM3100_Action", &config.Device_00_00_000_00.FilterSettings.action, NVS_TYPE_U32,
//     sizeof(config.Device_00_00_000_00.FilterSettings.action), NULL},
//     {"RM3100_Setting", &config.Device_00_00_000_00.FilterSettings.settings, NVS_TYPE_U32,
//     sizeof(config.Device_00_00_000_00.FilterSettings.settings), NULL},
//     {"RM3100AxisXSettings", &config.Device_00_00_000_00.FilterSettings.axisxsettings, NVS_TYPE_U32,
//     sizeof(config.Device_00_00_000_00.FilterSettings.axisxsettings), NULL},
//     {"RM3100AxisYSettings", &config.Device_00_00_000_00.FilterSettings.axisysettings, NVS_TYPE_U32,
//     sizeof(config.Device_00_00_000_00.FilterSettings.axisysettings), NULL},
//     {"RM3100AxisZSettings", &config.Device_00_00_000_00.FilterSettings.axiszsettings, NVS_TYPE_U32,
//     sizeof(config.Device_00_00_000_00.FilterSettings.axiszsettings), NULL},
// #endif

//     {NULL, NULL, 0, 0, NULL} /* Завершающий элемент для правильной работы с ключами */
// };