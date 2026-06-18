/* components/core/common/dictionary.h */
#pragma once
#include <stddef.h>
#include <stdint.h>


/* ********************************************************** */
/* Режимы работы */
typedef enum {
  FAILED_MODE_TASK            = 0,
  DISABLED_MODE_TASK          = 1, /* Модуль выключен */
  NORMAL_MODE_TASK            = 2, /* Стандартный режим работы */
  SERVICE_MODE_TASK           = 3, /* Режим для настройки и сервиса */
  UPDATE_MODE_TASK            = 4, /* Режим обновления прошивки */
  SINGLE_MODE_TASK            = 5,
  CONTINUOUS_MODE_TASK        = 6,
  MOTOR_ANGLE_MODE            = 7,
  MOTOR_ANGULAR_VELOCITY_MODE = 8,
} module_mode_t;

/* ********************************************************** */
/* Интерфейсы вывода данных */
typedef enum {
  IFACE_NOWHERE        = 0,        /* Вывод в никуда */
  IFACE_ROOT_MODULE    = (1 << 0), /* 0b0000000001 - Текущий модуль */
  IFACE_SC             = (1 << 1), /* 0b0000000010 - Отладочный UART */
  IFACE_MAIN_PORT_1    = (1 << 2), /* 0b0000000100 - Основной UART 1 */
  IFACE_MAIN_PORT_2    = (1 << 3), /* 0b0000001000 - Основной UART 2 */
  IFACE_CAN_PORT       = (1 << 4), /* 0b0000010000 - CAN порт */
  IFACE_CANFD_PORT     = 6,        /* CANFD порт */
  IFACE_NETWORK_MODULE = (1 << 6), /* 0b0001000000 - Сетевой модуль */
  IFACE_WS             = (1 << 7), /* 0b0010000000 - WebSocket сервер */
  IFACE_LORA           = (1 << 8), /* 0b0100000000 - LoRa порт */
  ALL_MODULES          = 0xFFFF,   /* Все модули на всех портах (все биты) */
} iface_t;

/* ********************************************************** */
/* Типы форматов данных передаваемых между переферией и API */
typedef enum {
  CBOR_FORMAT = 0,
  JSON_FORMAT = 1,
} formats_t;

/* Вспомогательные данные для отправки данных*/
typedef struct {
  uint8_t     h_code;    /* Код заголовка */
  uint16_t    a_code;    /* Код аргумента */
  const char* module_sn; /* Серийный номер */
  uint8_t     format;    /* Формат данных */
  size_t      len;       /* Длина данных */
  uint8_t     TrgBusID;
  uint8_t     RetBusID;
} meta_data_t;

/* Биты группы уведомления */
typedef enum {
  SET_UPLOAD_PROCESS    = 0b0000000001,
  SET_UPLOAD_COMPLETED  = 0b0000000010,
  OK_UPLOAD_START       = 0b0000000100,
  OK_UPLOAD_PROCESS     = 0b0000001000,
  OK_UPLOAD_COMPLETED   = 0b0000010000,
  SET_UPGRADE_PROCESS   = 0b0000100000,
  SET_UPGRADE_COMPLETED = 0b0001000000,
  OK_UPGRADE_START      = 0b0010000000,
  OK_UPGRADE_PROCESS    = 0b0100000000,
  OK_UPGRADE_COMPLETED  = 0b1000000000,
} group_bits_t;

typedef enum {
  F_NO_ACCESS  = 0b0000000,
  F_GET_ACCESS = 0b0000001,
  F_SET_ACCESS = 0b0000010,
  F_OK_ACCESS  = 0b0000100,
  F_ER_ACCESS  = 0b0001000
} access_headers_t;

void EmptyHeader(iface_t source_request, meta_data_t* meta_data, void* data);
void EmptyArgument(iface_t source_request, meta_data_t* meta_data, void* data);
void Restart(iface_t source_request, meta_data_t* meta_data, void* data);
void DefaultConfig(iface_t source_request, meta_data_t* meta_data, void* data);
void CreateBackup(iface_t source_request, meta_data_t* meta_data, void* data);
void DownloadModuleFW(iface_t source_request, meta_data_t* meta_data, void* data);
void UpgradeSelf(iface_t source_request, meta_data_t* meta_data, void* data);
void DeleteFile(iface_t source_request, meta_data_t* meta_data, void* data);
void CheckApp(iface_t source_request, meta_data_t* meta_data, void* data);
void CheckWS(iface_t source_request, meta_data_t* meta_data, void* data);
void APList(iface_t source_request, meta_data_t* meta_data, void* data);
void FSInfo(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleList(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleCapture(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleInfo(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleMode(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleConfig(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleTelemetry(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleSrteam_1(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleSrteam_2(iface_t source_request, meta_data_t* meta_data, void* data);
void ModuleSrteam_3(iface_t source_request, meta_data_t* meta_data, void* data);
void Bootloader(iface_t source_request, meta_data_t* meta_data, void* data);
void UpgradeStart(iface_t source_request, meta_data_t* meta_data, void* data);
void UpgradeProcess(iface_t source_request, meta_data_t* meta_data, void* data);
void UpgradeCompleted(iface_t source_request, meta_data_t* meta_data, void* data);
void UpgradeError(iface_t source_request, meta_data_t* meta_data, void* data);
void UploadStart(iface_t source_request, meta_data_t* meta_data, void* data);
void UploadProcess(iface_t source_request, meta_data_t* meta_data, void* data);
void UploadComplete(iface_t source_request, meta_data_t* meta_data, void* data);
void UploadError(iface_t source_request, meta_data_t* meta_data, void* data);
void ServerCheck(iface_t source_request, meta_data_t* meta_data, void* data);
void Data(iface_t source_request, meta_data_t* meta_data, void* data);
void ClearNVS(iface_t source_request, meta_data_t* meta_data, void* data);
void BindModKey(iface_t source_request, meta_data_t* meta_data, void* data);
void Save(iface_t source_request, meta_data_t* meta_data, void* data);
void NoSave(iface_t source_request, meta_data_t* meta_data, void* data);
void JoinDevice(iface_t source_request, meta_data_t* meta_data, void* data);
void MotorInit(iface_t source_request, meta_data_t* meta_data, void* data);
void AccCalibInit(iface_t source_request, meta_data_t* meta_data, void* data);
void MagnCalibInit(iface_t source_request, meta_data_t* meta_data, void* data);

/* Структура данных в словаре */
typedef struct {
  const char* arg_str; /* Строковое представление */
  uint16_t    code;    /* Соответствующий код (заголовок 0..3, аргумент 0..1023) */
  void (*functionPtr)(iface_t source_request, meta_data_t* meta_data, void* data);
  uint8_t flag;
} dictionary_mapping_t;

/* Словарь Заголовков */
typedef enum {
  H_GET = 0,
  H_SET = 1,
  H_OK  = 2,
  H_ER  = 3,
} api_header_t;
static const dictionary_mapping_t header_map[] = {
    {"GET", H_GET, EmptyHeader, F_NO_ACCESS}, {"SET", H_SET, EmptyHeader, F_NO_ACCESS}, {"OK!", H_OK, EmptyHeader, F_NO_ACCESS},
    {"ER!", H_ER, EmptyHeader, F_NO_ACCESS},  {NULL, 0, EmptyHeader, F_NO_ACCESS},
};

/* Словарь Аргументов, 0 зарезервирован как остутствие аргумента */
typedef enum {
  /* Служебные команды */
  A_EMPTY                 = 0,
  A_RESTART               = 1,
  A_DEF_CONFIG            = 2,
  A_BACKUP                = 3,
  A_DL_MOD_FW             = 4,
  A_UPG_SELF              = 5,
  A_DEL_FILE              = 6,
  A_CHK_APP               = 7,
  A_SRV_CHK               = 9,
  A_CLR_NVS               = 10,
  A_BIND_MOD_KEY          = 11,
  A_DATA                  = 12,
  A_SAVE                  = 13,
  A_NOSAVE                = 14,

  /* Локальная сеть */
  A_CHK_WS                = 20,
  A_AP_LIST               = 21,
  A_FS_INFO               = 23,
  A_JOIN_DEV              = 27,

  /* Модули в рамках изделия */
  A_MODULE_LIST           = 30,
  A_MODULE_CAPTURE        = 31,
  A_MODULE_INFO           = 32,
  A_MODULE_MODE           = 33,
  A_MODULE_CFG            = 34,
  A_MODULE_TELE           = 35,
  A_MODULE_STR1           = 36,
  A_MODULE_STR2           = 37,
  A_MODULE_STR3           = 38,

  /* Обновление прошивки */
  A_BOOTLDR               = 60,
  A_UPG_START             = 61,
  A_UPG_PROC              = 62,
  A_UPG_DONE              = 63,
  A_UPG_ERR               = 64,

  /* Получить файл из WEB */
  A_UPLD_START            = 70,
  A_UPLD_PROC             = 71,
  A_UPLD_DONE             = 72,
  A_UPLD_ERR              = 73,

  /* Вернуть файл */
  A_DWN_START             = 80,
  A_DWN_PROC              = 81,
  A_DWN_DONE              = 82,
  A_DWN_ERR               = 83,

  /* Работа с модулями перемещения (оси подвесов, линейные перемещения, серво приводы и подобные) */
  A_MOTION_INIT           = 100,
  A_MOTION_MODE           = 101,
  A_MOTION_POSITION       = 102,
  A_MOTION_PID            = 103,

  /* Работа с модулями LoRa */

  /* Работа с модулями ориентации (IMU, магентометры, GNSS и подобные) */
  A_ORIENTATION_OFFSET    = 150,
  A_ORIENTATION_ACC_CALIB = 151,
  A_ORIENTATION_MAG_CALIB = 152,
} api_argument_t;
static const dictionary_mapping_t argument_map[] = {
    /* Служебные команды */
    {"Restart", A_RESTART, Restart, F_SET_ACCESS},
    {"DefCfg", A_DEF_CONFIG, DefaultConfig, F_SET_ACCESS},
    {"CreateBackup", A_BACKUP, CreateBackup, F_SET_ACCESS},
    {"DlModFW", A_DL_MOD_FW, DownloadModuleFW, F_SET_ACCESS},
    // {"UpgSelf", A_UPG_SELF, UpgradeSelf, F_SET_ACCESS},
    {"DelFile", A_DEL_FILE, DeleteFile, F_SET_ACCESS},
    {"CheckApp", A_CHK_APP, CheckApp, F_GET_ACCESS},
    {"CheckSrv", A_SRV_CHK, ServerCheck, F_GET_ACCESS},
    {"ClearNVS", A_CLR_NVS, ClearNVS, F_SET_ACCESS},
    {"BindModKey", A_BIND_MOD_KEY, BindModKey, F_SET_ACCESS},
    {"Data", A_DATA, Data, F_NO_ACCESS},
    {"Save", A_SAVE, Save, F_NO_ACCESS},
    {"NoSave", A_NOSAVE, NoSave, F_NO_ACCESS},

    /* Локальная сеть */
    {"CheckWS", A_CHK_WS, CheckWS, F_GET_ACCESS},
    {"APList", A_AP_LIST, APList, F_GET_ACCESS},
    {"FSInfo", A_FS_INFO, FSInfo, F_GET_ACCESS},
    {"JoinDev", A_JOIN_DEV, JoinDevice, F_OK_ACCESS},

    /* Модули в рамках изделия */
    {"ModList", A_MODULE_LIST, ModuleList, F_GET_ACCESS},
    {"ModCP", A_MODULE_CAPTURE, ModuleCapture, F_SET_ACCESS | F_OK_ACCESS},
    {"ModInfo", A_MODULE_INFO, ModuleInfo, F_GET_ACCESS | F_OK_ACCESS},
    {"ModMode", A_MODULE_MODE, ModuleMode, F_GET_ACCESS | F_SET_ACCESS | F_OK_ACCESS},
    {"ModCfg", A_MODULE_CFG, ModuleConfig, F_GET_ACCESS | F_OK_ACCESS},
    {"ModTele", A_MODULE_TELE, ModuleTelemetry, F_NO_ACCESS},
    {"ModSrteam_1", A_MODULE_STR1, ModuleSrteam_1, F_NO_ACCESS},
    {"ModSrteam_2", A_MODULE_STR2, ModuleSrteam_2, F_NO_ACCESS},
    {"ModSrteam_3", A_MODULE_STR3, ModuleSrteam_3, F_NO_ACCESS},

    /* Обновление прошивки */
    {"Bootloader", A_BOOTLDR, Bootloader, F_SET_ACCESS},
    {"UpgStart", A_UPG_START, UpgradeStart, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"UpgProcess", A_UPG_PROC, UpgradeProcess, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"UpgDone", A_UPG_DONE, UpgradeCompleted, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"UpgErr", A_UPG_ERR, UpgradeError, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},

    /* Получить файл из WEB */
    {"UploadStart", A_UPLD_START, UploadStart, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"UploadProcess", A_UPLD_PROC, UploadProcess, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"UploadComplete", A_UPLD_DONE, UploadComplete, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"UploadError", A_UPLD_ERR, UploadError, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},

    /* Вернуть файл */
    // {"DownloadStart", A_DWN_START, DownloadStart, F_OK_ACCESS | F_ER_ACCESS},
    // {"DownloadProcess", A_DWN_PROC, DownloadProcess, F_OK_ACCESS | F_ER_ACCESS},
    // {"DownloadCompleted", A_DWN_DONE, DownloadCompleted, F_OK_ACCESS | F_ER_ACCESS},
    // {"DownloadError", A_DWN_ERR, DownloadError, F_OK_ACCESS},

    /* Работа с модулями движения (оси подвесов, линейные перемещения, серво приводы и подобные) */
    {"MotInit", A_MOTION_INIT, MotorInit, F_GET_ACCESS | F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"MotMode", A_MOTION_MODE, NULL, F_GET_ACCESS | F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"MotPos", A_MOTION_POSITION, NULL, F_GET_ACCESS | F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"MotPID", A_MOTION_PID, NULL, F_GET_ACCESS | F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},

    /* Работа с модулями ориентации (IMU, магентометры, GNSS и подобные) */
    {"OrOfs", A_ORIENTATION_OFFSET, NULL, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"OrAccCal", A_ORIENTATION_ACC_CALIB, AccCalibInit, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},
    {"OrMagnCal", A_ORIENTATION_MAG_CALIB, MagnCalibInit, F_SET_ACCESS | F_OK_ACCESS | F_ER_ACCESS},

    {NULL, 0, EmptyArgument, F_NO_ACCESS},
};
