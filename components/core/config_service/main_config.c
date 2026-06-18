/* components/core/config_service/main_config.c */


#include <nvs_flash.h>

#include "common.h"
#include "config_service.h"
#include "esp_err.h"
#include "file_system.h"
#include "wifi_service.h"

/* ********************************************************** */
/* Настройки компонента */
main_cfg_t mcfg = {0};

extern const char* DEV_ID;
extern const char* SERVER_DOMAIN;
extern uint32_t    DEV_FW;

/* ********************************************************** */
/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) {
  SC_LOG_D("Reset Default Config", "");
  char serial_number[41];
  generate_serial_number(serial_number, sizeof(serial_number), DEV_ID);
  char device_name[16];
  generate_device_name(device_name, sizeof(device_name));
  char host_name[19];
  generate_host_name(host_name, sizeof(host_name));

  strlcpy(mcfg.DevSN, serial_number, sizeof(mcfg.DevSN));
  strlcpy(mcfg.DevName, device_name, sizeof(mcfg.DevName));
  mcfg.DevBusID   = generate_dev_bus_id(serial_number);

  mcfg.SCLogLevel = LOG_LEVEL_INFO;
  mcfg.WSLogLevel = LOG_LEVEL_INFO;
  memset(mcfg.DebColor, 5, sizeof(mcfg.DebColor));

  memset(mcfg.CatModID, 0, sizeof(mcfg.CatModID));
  memset(mcfg.ModSN, 0, sizeof(mcfg.ModSN));
  mcfg.ModFW = 1;
  memset(mcfg.PathFW, 0, sizeof(mcfg.PathFW));

  strlcpy(mcfg.HostName, host_name, sizeof(mcfg.HostName));
  strlcpy(mcfg.SrvDomain, SERVER_DOMAIN, sizeof(mcfg.SrvDomain));

  mcfg.ModCnt = 0;
  memset(&mcfg.ModList, 0, sizeof(mcfg.ModList));
  mcfg.TrgBusID = 0xFF;


  strlcpy(mcfg.WebUser, "admin", sizeof(mcfg.WebUser));
  memset(mcfg.WebPsw, 0, sizeof(mcfg.WebPsw));

  mcfg.WiFiMode  = WIFI_MODE_AP;
  mcfg.CapPortal = 1;

  strlcpy(mcfg.StaSSID, "PAS-Net", sizeof(mcfg.StaSSID));
  strlcpy(mcfg.StaPSK, "MCMega2005!", sizeof(mcfg.StaPSK));
  mcfg.IPMode = WIFI_STA_IP_DYNAMIC;
  memset(mcfg.StaIP, 0, sizeof(mcfg.StaIP));
  memset(mcfg.StaMS, 0, sizeof(mcfg.StaMS));
  memset(mcfg.StaGW, 0, sizeof(mcfg.StaGW));

  strlcpy(mcfg.ApSSID, device_name, sizeof(mcfg.ApSSID));
  memset(mcfg.ApPSK, 0, sizeof(mcfg.ApPSK));
  strlcpy(mcfg.ApIP, "192.168.108.1", sizeof(mcfg.ApIP));
  strlcpy(mcfg.ApMS, "255.255.255.0", sizeof(mcfg.ApMS));
  strlcpy(mcfg.ApGW, "192.168.108.1", sizeof(mcfg.ApGW));
}

/* ********************************************************** */
/* Записи NVS */
static nvs_entry_t config_entries[] = {
    {"CFG.RunCnt", &mcfg.RunCnt, NVS_TYPE_U32, sizeof(mcfg.RunCnt), true, NULL},
    {"CFG.DevSN", &mcfg.DevSN, NVS_TYPE_STR, sizeof(mcfg.DevSN), true, NULL},
    {"CFG.DevName", &mcfg.DevName, NVS_TYPE_STR, sizeof(mcfg.DevName), true, NULL},
    {"CFG.DevBusID", &mcfg.DevBusID, NVS_TYPE_U8, sizeof(mcfg.DevBusID), true, NULL},

    {"CFG.SCLogLevel", &mcfg.SCLogLevel, NVS_TYPE_U8, sizeof(mcfg.SCLogLevel), true, SC_Callback_LogLevel_Changed},
    {"CFG.WSLogLevel", &mcfg.WSLogLevel, NVS_TYPE_U8, sizeof(mcfg.WSLogLevel), true, NULL},
    {"CFG.DebColor", &mcfg.DebColor, NVS_TYPE_BLOB, sizeof(mcfg.DebColor), true, NULL},

    {"CFG.UpgModID", &mcfg.CatModID, NVS_TYPE_STR, sizeof(mcfg.CatModID), false, NULL},
    {"CFG.UpgModSN", &mcfg.ModSN, NVS_TYPE_STR, sizeof(mcfg.ModSN), false, NULL},
    {"CFG.UpgModFW", &mcfg.ModFW, NVS_TYPE_U32, sizeof(mcfg.ModFW), false, NULL},
    {"CFG.UpgPathFW", &mcfg.PathFW, NVS_TYPE_STR, sizeof(mcfg.PathFW), false, NULL},


    {"CFG.HostName", &mcfg.HostName, NVS_TYPE_STR, sizeof(mcfg.HostName), true, NULL},
    {"CFG.SrvDomain", &mcfg.SrvDomain, NVS_TYPE_STR, sizeof(mcfg.SrvDomain), true, NULL},

    {"CFG.ModCnt", &mcfg.ModCnt, NVS_TYPE_U8, sizeof(mcfg.ModCnt), true, NULL},
    {"CFG.ModList", &mcfg.ModList, NVS_TYPE_BLOB, sizeof(mcfg.ModList), true, NULL},
    {"CFG.TrgBusID", &mcfg.TrgBusID, NVS_TYPE_U8, sizeof(mcfg.TrgBusID), false, NULL},

    {"CFG.WebUser", &mcfg.WebUser, NVS_TYPE_STR, sizeof(mcfg.WebUser), true, NULL},
    {"CFG.WebPsw", &mcfg.WebPsw, NVS_TYPE_STR, sizeof(mcfg.WebPsw), true, NULL},

    {"CFG.WiFiMode", &mcfg.WiFiMode, NVS_TYPE_U8, sizeof(mcfg.WiFiMode), true, WiFi_Callback_Mode_Changed},
    {"CFG.CapPortal", &mcfg.CapPortal, NVS_TYPE_U8, sizeof(mcfg.CapPortal), true, NULL},

    {"CFG.StaSSID", &mcfg.StaSSID, NVS_TYPE_STR, sizeof(mcfg.StaSSID), true, NULL},
    {"CFG.StaPSK", &mcfg.StaPSK, NVS_TYPE_STR, sizeof(mcfg.StaPSK), true, NULL},
    {"CFG.IPMode", &mcfg.IPMode, NVS_TYPE_U8, sizeof(mcfg.IPMode), true, NULL},
    {"CFG.StaIP", &mcfg.StaIP, NVS_TYPE_STR, sizeof(mcfg.StaIP), true, NULL},
    {"CFG.StaMS", &mcfg.StaMS, NVS_TYPE_STR, sizeof(mcfg.StaMS), true, NULL},
    {"CFG.StaGW", &mcfg.StaGW, NVS_TYPE_STR, sizeof(mcfg.StaGW), true, NULL},

    {"CFG.ApSSID", &mcfg.ApSSID, NVS_TYPE_STR, sizeof(mcfg.ApSSID), true, NULL},
    {"CFG.ApPSK", &mcfg.ApPSK, NVS_TYPE_STR, sizeof(mcfg.ApPSK), true, NULL},
    {"CFG.ApIP", &mcfg.ApIP, NVS_TYPE_STR, sizeof(mcfg.ApIP), true, NULL},
    {"CFG.ApMS", &mcfg.ApMS, NVS_TYPE_STR, sizeof(mcfg.ApMS), true, NULL},
    {"CFG.ApGW", &mcfg.ApGW, NVS_TYPE_STR, sizeof(mcfg.ApGW), true, NULL},
    {NULL, NULL, 0, 0, false, NULL},
};

/* ********************************************************** */
/* Возвращаем объект с настройками модуля */
static JSON* Get_Config(void) {
  /* Создаем объект для настроек */
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;

  /* Добавляем данные из структуры в объект для настроек */
  JSON_AddStringToObject(root, "CFG.DevID", DEV_ID);
  JSON_AddNumberToObject(root, "CFG.DevFW", DEV_FW);

  JSON_AddNumberToObject(root, "CFG.RunCnt", mcfg.RunCnt);
  JSON_AddStringToObject(root, "CFG.DevSN", mcfg.DevSN);
  JSON_AddStringToObject(root, "CFG.DevName", mcfg.DevName);
  JSON_AddNumberToObject(root, "CFG.DevBusID", mcfg.DevBusID);

  JSON_AddNumberToObject(root, "CFG.SCLogLevel", mcfg.SCLogLevel);
  JSON_AddNumberToObject(root, "CFG.WSLogLevel", mcfg.WSLogLevel);
  JSON* color_array = JSON_CreateArray();
  if(color_array) {
    for(int i = 0; i < 3; i++) JSON_AddItemToArray(color_array, JSON_CreateNumber(mcfg.DebColor[i]));
    JSON_AddItemToObject(root, "CFG.DebColor", color_array);
  }

  JSON_AddStringToObject(root, "CFG.UpgModID", mcfg.CatModID);
  JSON_AddStringToObject(root, "CFG.UpgModSN", mcfg.ModSN);
  JSON_AddNumberToObject(root, "CFG.UpgModFW", mcfg.ModFW);

  JSON_AddStringToObject(root, "CFG.HostName", mcfg.HostName);
  JSON_AddStringToObject(root, "CFG.SrvDomain", mcfg.SrvDomain);

  JSON_AddNumberToObject(root, "CFG.ModCnt", mcfg.ModCnt);
  JSON* modules_array = GetModuleList(ALL_MODULES, NULL, 0);
  if(modules_array) JSON_AddItemToObject(root, "CFG.ModList", modules_array);
  JSON_AddNumberToObject(root, "CFG.TrgBusID", mcfg.TrgBusID);

  JSON_AddStringToObject(root, "CFG.WebUser", mcfg.WebUser);
  JSON_AddStringToObject(root, "CFG.WebPsw", mcfg.WebPsw);

  JSON_AddNumberToObject(root, "CFG.WiFiMode", mcfg.WiFiMode);
  JSON_AddNumberToObject(root, "CFG.CapPortal", mcfg.CapPortal);

  JSON_AddStringToObject(root, "CFG.StaSSID", mcfg.StaSSID);
  JSON_AddStringToObject(root, "CFG.StaPSK", mcfg.StaPSK);
  JSON_AddNumberToObject(root, "CFG.IPMode", mcfg.IPMode);
  JSON_AddStringToObject(root, "CFG.StaIP", mcfg.StaIP);
  JSON_AddStringToObject(root, "CFG.StaMS", mcfg.StaMS);
  JSON_AddStringToObject(root, "CFG.StaGW", mcfg.StaGW);

  JSON_AddStringToObject(root, "CFG.ApSSID", mcfg.ApSSID);
  JSON_AddStringToObject(root, "CFG.ApPSK", mcfg.ApPSK);
  JSON_AddStringToObject(root, "CFG.ApIP", mcfg.ApIP);
  JSON_AddStringToObject(root, "CFG.ApMS", mcfg.ApMS);
  JSON_AddStringToObject(root, "CFG.ApGW", mcfg.ApGW);

  JSON* fs_info = File_System_Info();
  if(fs_info) JSON_AddItemToObject(root, "CFG.FSInfo", fs_info);
  return root;
}

/* ********************************************************** */
/* Функция регистрации конфигурации */
void Init_Main_Config() {
  const nvs_group_t group = {
      .name           = "CFG",
      .section_config = config_entries,
      .on_load        = NULL,
      .on_save        = NULL,
      .on_missing     = Reset_Config,
      .config_getter  = Get_Config,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err != ESP_OK) return SC_LOG_E("Register CFG", "Err: %s", esp_err_to_name(err));

  /* Загружаем конфигурацию */
  err = Config_Load_NVS("CFG");
  if(err != ESP_OK) SC_LOG_E("Register CFG", "Load Failed, Code: %s", esp_err_to_name(err));

  char serial_number[41];
  generate_serial_number(serial_number, sizeof(serial_number), DEV_ID);
  strlcpy(mcfg.DevSN, serial_number, sizeof(mcfg.DevSN));
  strlcpy(mcfg.ModList[0].ModSN, serial_number, sizeof(mcfg.ModList[0].ModSN));
  mcfg.ModList[0].ModIface = IFACE_ROOT_MODULE;
  mcfg.ModList[0].ModBusID = generate_dev_bus_id(serial_number);
  strlcpy(mcfg.ModList[0].ModIP, mcfg.StaIP, sizeof(mcfg.ModList[0].ModIP));
  strlcpy(mcfg.ModList[0].ModName, mcfg.DevName, sizeof(mcfg.ModList[0].ModName));
  mcfg.ModList[0].ModFW = DEV_FW;
  mcfg.ModCnt           = 1;
  mcfg.RunCnt++;
  err = Config_Save_NVS("CFG");
  if(err != ESP_OK) SC_LOG_E("Register CFG", "Save Failed: %s", esp_err_to_name(err));
  SC_LOG_I("Init Main", "");
}
