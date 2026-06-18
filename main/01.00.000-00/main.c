/* main/01.00.000-00/main.c */
#include <esp_event.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include "api_service.h"
#include "config_service.h"
#include "dictionary.h"
#include "ext_modules.h"
#include "file_system.h"
#include "gp_in.h"
#include "gp_out.h"
#include "http_service.h"
#include "module_service.h"
#include "status_led.h"
#include "system_console.h"
#include "update_service.h"
#include "wifi_service.h"


/* ********************************************************** */
/* Интеграция содержимого файлов в прошивку */
extern const char web_ui_yaml_gz_start[] asm("_binary_web_ui_yaml_gz_start");
extern const char web_ui_yaml_gz_end[] asm("_binary_web_ui_yaml_gz_end");

/* Внешние глобальные конфиги */
extern main_cfg_t mcfg;

/* ********************************************************** */
/* Конфигурация выходов */
static const gpo_config_t gpo_configs[] = {
    {.pin = GPIO_NUM_5, .config_key = "GPO.R1", .active_level = 0, .default_state = 0, .default_delay = 0},
    {GPIO_NUM_NC, NULL, 0, 0, 0}, /* Терминатор */
};

/* Настройка входов */
static const gpi_config_t gpi_configs[] = {
    {.pin = GPIO_NUM_34, .config_key = "GPI.D1", .input_type = DIGITAL, .pull_mode = PULL_DOWN, 0},
    {.pin = GPIO_NUM_35, .config_key = "GPI.A1", .input_type = ANALOG, .pull_mode = PULL_DOWN, .adc_atten = ADC_ATTEN_DB_12},
    {GPIO_NUM_NC, NULL, 0, 0, 0},
};

/* ********************************************************** */
/* Отправка команд на моторы */
static void send_motion_commands(void) {
  uint8_t              buffer[256];
  protocol_command_t   cmds[3];
  size_t               cmd_count = 0;
  extern main_cfg_t    mcfg;
  extern ext_mod_cfg_t ext_mod_cfg;
  ext_mod_cfg.motor_roll.mode  = generate_random_int(0, 2);
  ext_mod_cfg.motor_roll.pos   = generate_random_int(-1800, 1800);
  ext_mod_cfg.motor_pitch.mode = generate_random_int(0, 2);
  ext_mod_cfg.motor_pitch.pos  = generate_random_int(-1800, 1800);
  ext_mod_cfg.motor_yaw.mode   = generate_random_int(0, 2);
  ext_mod_cfg.motor_yaw.pos    = generate_random_int(-1800, 1800);
  for(int i = 0; i < mcfg.ModCnt && cmd_count < MAX_EXT_MODULES; i++) {
    mod_list_t* mod = &mcfg.ModList[i];
    if(mod->ModBindKey[0] == '\0') continue;
    motion_data_t* motor_data = Module_FindInstance(mod->ModBindKey);
    if(!motor_data) continue;
    cmds[cmd_count].return_bus_id = mod->ModBusID;
    cmds[cmd_count].ha            = MAKE_HA(H_SET, A_MOTION_POSITION);
    cmds[cmd_count].params        = motor_data;
    cmd_count++;
  }
  if(cmd_count == 0) return SC_LOG_W("send_motion_commands", "Motors Not Found");
  size_t len = Module_BuildPacket(cmds, cmd_count, buffer, sizeof(buffer));
  if(len > 0) {
    // SC_LOG_D("send_motion_commands", "Build Packet: %lld µs", build_end - build_start);
    Print_HEX("send_motion_commands", buffer, len);
  }
}

/* ********************************************************** */
/* Задача приложения */
static void test_task(void* pvParameters) {
  /* Тест DATA => JSON => CBOR => JSON */
  // JSON* root = test_gen_json();
  // if(!root) vTaskDelete(NULL);
  // size_t   cbor_len;
  // uint8_t* cbor_data = test_json2cbor(root, &cbor_len);
  // if(!cbor_data) {
  //   JSON_Delete(root);
  //   vTaskDelete(NULL);
  // }
  // test_cbor2json(cbor_data, cbor_len);
  // if(cbor_data) free(cbor_data);
  // if(root) JSON_Delete(root);

  // uint8_t buffer[256];
  // size_t  len = test_encode_poe_cbor(buffer, sizeof(buffer));
  // Protocol_ParsePacket(buffer, len);
  // send_motion_commands();

  while(1) {
    // send_motion_commands();
    vTaskDelay(pdMS_TO_TICKS(10000));
  }
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Главные параметры продукта */
static const config_params_t cfg = {
    .cat_dev_id              = "01.00.000-00",
    .dev_fw                  = 1,
    .model_description       = "POE-Device for IoT",
    .server_domain           = "cloud.poe-gw.keenetic.pro",
    .manufacturer            = "DevCloud",
    .manufacturer_url        = "https://cloud.poe-gw.keenetic.pro/",
    .device_url              = "https://cloud.poe-gw.keenetic.pro/products/01.00.000-00",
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
  Init_GPI_Config("GPI", gpi_configs);   /* Регистрация конфигурации GP-In */
  Init_GPO_Config("GPO", gpo_configs);   /* Регистрация конфигурации GP-Out */

  Init_API_EventGroup();                 /* Создание группы событий для API */
  Init_File_System();                    /* Инициализация файловой системы */
  Init_WiFi_Service(5, 5120);            /* Инициализация WiFi */
  Init_UDP_Service(8, 4096);             /* Инициализация сервиса UDP */
  Init_HTTP_Server(6, 2048);             /* Инициализация HTTP сервера */
  Init_HTTP_Client();                    /* Инициализация HTTP клиента и Web Socket */
  Init_Update_Service();                 /* Инициализация OTA менеджера */

  Init_Ext_Modules("ExtMods");           /* Инициализация вируальных внешних модулей */

  /* Создаем задачу приложения */
  if(xTaskCreate(test_task, "Test Task", 2048, NULL, 10, NULL) != pdPASS) Fatal_Error("Init App Task", "Failed Creation Task");
  SC_LOG_I("App Started", "");
}
