/* main/00.00.000-00/ext_modules.c */
#include "ext_modules.h"

#include <esp_err.h>

#include "config_service.h"
#include "dictionary.h"
#include "module_service.h"

/* ********************************************************** */
ext_mod_cfg_t ext_mod_cfg = {0};

/* Настройки компонента */
static char    bind_keys[MAX_EXT_MODULES][16];
static uint8_t bind_keys_count       = 0;

/* Переменные виртуальных устройств */
static nvs_entry_t virtual_entries[] = {
    {"Roll.Mode", &ext_mod_cfg.motor_roll.mode, NVS_TYPE_U8, sizeof(ext_mod_cfg.motor_roll.mode), false, NULL},
    {"Roll.Pos", &ext_mod_cfg.motor_roll.pos, NVS_TYPE_BLOB, sizeof(ext_mod_cfg.motor_roll.pos), false, NULL},
    {"Roll.PID", &ext_mod_cfg.motor_roll.pid, NVS_TYPE_BLOB, sizeof(ext_mod_cfg.motor_roll.pid), true, NULL},

    {"Pitch.Mode", &ext_mod_cfg.motor_pitch.mode, NVS_TYPE_U8, sizeof(ext_mod_cfg.motor_pitch.mode), false, NULL},
    {"Pitch.Pos", &ext_mod_cfg.motor_pitch.pos, NVS_TYPE_BLOB, sizeof(ext_mod_cfg.motor_pitch.pos), false, NULL},
    {"Pitch.PID", &ext_mod_cfg.motor_pitch.pid, NVS_TYPE_BLOB, sizeof(ext_mod_cfg.motor_pitch.pid), true, NULL},

    {"Yaw.Mode", &ext_mod_cfg.motor_yaw.mode, NVS_TYPE_U8, sizeof(ext_mod_cfg.motor_yaw.mode), false, NULL},
    {"Yaw.Pos", &ext_mod_cfg.motor_yaw.pos, NVS_TYPE_BLOB, sizeof(ext_mod_cfg.motor_yaw.pos), false, NULL},
    {"Yaw.PID", &ext_mod_cfg.motor_yaw.pid, NVS_TYPE_BLOB, sizeof(ext_mod_cfg.motor_yaw.pid), true, NULL},

    {"IMU.X", &ext_mod_cfg.imu.orientation[0], NVS_TYPE_I16, sizeof(ext_mod_cfg.imu.orientation[0]), false, NULL},
    {"IMU.Y", &ext_mod_cfg.imu.orientation[1], NVS_TYPE_I16, sizeof(ext_mod_cfg.imu.orientation[1]), false, NULL},
    {"IMU.Z", &ext_mod_cfg.imu.orientation[2], NVS_TYPE_I16, sizeof(ext_mod_cfg.imu.orientation[2]), false, NULL},
    {"IMU.OfsX", &ext_mod_cfg.imu.offset[0], NVS_TYPE_I16, sizeof(ext_mod_cfg.imu.offset[0]), true, NULL},
    {"IMU.OfsY", &ext_mod_cfg.imu.offset[1], NVS_TYPE_I16, sizeof(ext_mod_cfg.imu.offset[1]), true, NULL},
    {"IMU.OfsZ", &ext_mod_cfg.imu.offset[2], NVS_TYPE_I16, sizeof(ext_mod_cfg.imu.offset[2]), true, NULL},
    {NULL, NULL, 0, 0, false, NULL},
};

static void Reset_Config(void) {
  SC_LOG_D("Reset Template Config", "");
  motion_data_t default_roll = {
      .mode        = 1,
      .pos         = 0,
      .pid         = {1.0f, 0.1f, 0.025f},
      .initialized = false,
      .RunCnt      = 0,
      .DevSN       = {0},
      .DevName     = {0},
      .SCLogLevel  = 0,
      .CatDevID    = {0},
      .DevFW       = 0,
      .BusDevID    = 0,
      .TrgBusID    = 0,
  };
  motion_data_t default_pitch = {.mode = 2, .pos = 45, .pid = {1.25f, 0.15f, 0.05f}, .initialized = false};
  motion_data_t default_yaw   = {.mode = 3, .pos = 90, .pid = {1.5f, 0.2f, 0.075f}, .initialized = false};
  memcpy(&ext_mod_cfg.motor_roll, &default_roll, sizeof(motion_data_t));
  memcpy(&ext_mod_cfg.motor_pitch, &default_pitch, sizeof(motion_data_t));
  memcpy(&ext_mod_cfg.motor_yaw, &default_yaw, sizeof(motion_data_t));
}

/* Возвращаем настройки модулей с ключами привязки */
static JSON* Get_Config(void) {
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;
  JSON_AddNumberToObject(root, "Roll.Mode", ext_mod_cfg.motor_roll.mode);
  JSON_AddNumberToObject(root, "Roll.Angle", ext_mod_cfg.motor_roll.pos);
  JSON_AddNumberToObject(root, "Roll.P", ext_mod_cfg.motor_roll.pid[0]);
  JSON_AddNumberToObject(root, "Roll.I", ext_mod_cfg.motor_roll.pid[1]);
  JSON_AddNumberToObject(root, "Roll.D", ext_mod_cfg.motor_roll.pid[2]);
  JSON_AddNumberToObject(root, "Roll.RunCnt", ext_mod_cfg.motor_roll.RunCnt);
  JSON_AddStringToObject(root, "Roll.DevSN", ext_mod_cfg.motor_roll.DevSN);
  JSON_AddStringToObject(root, "Roll.DevName", ext_mod_cfg.motor_roll.DevName);
  JSON_AddNumberToObject(root, "Roll.SCLogLevel", ext_mod_cfg.motor_roll.SCLogLevel);
  JSON_AddStringToObject(root, "Roll.DevID", ext_mod_cfg.motor_roll.CatDevID);
  JSON_AddNumberToObject(root, "Roll.DevFW", ext_mod_cfg.motor_roll.DevFW);
  JSON_AddNumberToObject(root, "Roll.RetBusID", ext_mod_cfg.motor_roll.BusDevID);
  JSON_AddNumberToObject(root, "Roll.TrgBusID", ext_mod_cfg.motor_roll.TrgBusID);

  JSON_AddNumberToObject(root, "Pitch.Mode", ext_mod_cfg.motor_pitch.mode);
  JSON_AddNumberToObject(root, "Pitch.Angle", ext_mod_cfg.motor_pitch.pos);
  JSON_AddNumberToObject(root, "Pitch.P", ext_mod_cfg.motor_pitch.pid[0]);
  JSON_AddNumberToObject(root, "Pitch.I", ext_mod_cfg.motor_pitch.pid[1]);
  JSON_AddNumberToObject(root, "Pitch.D", ext_mod_cfg.motor_pitch.pid[2]);

  JSON_AddNumberToObject(root, "Yaw.Mode", ext_mod_cfg.motor_yaw.mode);
  JSON_AddNumberToObject(root, "Yaw.Angle", ext_mod_cfg.motor_yaw.pos);
  JSON_AddNumberToObject(root, "Yaw.P", ext_mod_cfg.motor_yaw.pid[0]);
  JSON_AddNumberToObject(root, "Yaw.I", ext_mod_cfg.motor_yaw.pid[1]);
  JSON_AddNumberToObject(root, "Yaw.D", ext_mod_cfg.motor_yaw.pid[2]);

  JSON_AddNumberToObject(root, "IMU.OfsX", ext_mod_cfg.imu.offset[0]);
  JSON_AddNumberToObject(root, "IMU.OfsY", ext_mod_cfg.imu.offset[1]);
  JSON_AddNumberToObject(root, "IMU.OfsZ", ext_mod_cfg.imu.offset[2]);

  JSON* bind_array = JSON_CreateArray();
  if(!bind_array) {
    JSON_Delete(root);
    return NULL;
  }
  for(size_t i = 0; i < bind_keys_count; i++) {
    JSON* bind_obj = JSON_CreateObject();
    if(!bind_obj) continue;
    char id_str[32];
    snprintf(id_str, sizeof(id_str), "bindkey-%zu", i + 1);
    JSON_AddStringToObject(bind_obj, "id", id_str);
    JSON_AddStringToObject(bind_obj, "name", bind_keys[i]);
    JSON_AddStringToObject(bind_obj, "value", bind_keys[i]);
    JSON_AddStringToObject(bind_obj, "class", "");
    JSON_AddItemToArray(bind_array, bind_obj);
  }
  JSON_AddItemToObject(root, "ModBindKey-S", bind_array);
  return root;
}

/* Привязки для моторов (одинаковые для Roll, Pitch, Yaw) */
static const ms_bind_entry_t MOTOR_BINDINGS[] = {
    /* Для CatDevID 20.00.000-00 */
    BIND("20.00.000-00", MAKE_HA(H_SET, A_MOTION_POSITION), 0, motion_data_t, mode, PT_U8),
    BIND("20.00.000-00", MAKE_HA(H_SET, A_MOTION_POSITION), 1, motion_data_t, pos, PT_F),
    BIND("20.00.000-00", MAKE_HA(H_GET, A_MOTION_PID), 0, motion_data_t, pid[0], PT_F),
    BIND("20.00.000-00", MAKE_HA(H_GET, A_MOTION_PID), 1, motion_data_t, pid[1], PT_F),
    BIND("20.00.000-00", MAKE_HA(H_GET, A_MOTION_PID), 2, motion_data_t, pid[2], PT_F),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 0, motion_data_t, RunCnt, PT_U32),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 1, motion_data_t, DevSN, PT_STR),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 2, motion_data_t, DevName, PT_STR),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 3, motion_data_t, SCLogLevel, PT_U8),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 4, motion_data_t, CatDevID, PT_STR),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 5, motion_data_t, DevFW, PT_U32),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 6, motion_data_t, BusDevID, PT_U8),
    BIND("20.00.000-00", MAKE_HA(H_OK, A_MODULE_CFG), 7, motion_data_t, TrgBusID, PT_U8),
    {.CatDevID = NULL} /* терминатор */
};

/* Привязки для IMU */
static const ms_bind_entry_t IMU_BINDINGS[] = {
    /* Для CatDevID 10.00.000-00 */
    BIND("10.00.000-00", MAKE_HA(H_SET, A_MOTION_POSITION), 0, imu_data_t, orientation[0], PT_I16),
    BIND("10.00.000-00", MAKE_HA(H_SET, A_MOTION_POSITION), 1, imu_data_t, orientation[1], PT_I16),
    BIND("10.00.000-00", MAKE_HA(H_SET, A_MOTION_POSITION), 2, imu_data_t, orientation[2], PT_I16),
    BIND("10.00.000-00", MAKE_HA(H_GET, A_MOTION_PID), 0, imu_data_t, orientation[0], PT_I16),
    BIND("10.00.000-00", MAKE_HA(H_GET, A_MOTION_PID), 1, imu_data_t, orientation[1], PT_I16),
    BIND("10.00.000-00", MAKE_HA(H_GET, A_MOTION_PID), 2, imu_data_t, orientation[2], PT_I16),
    {.CatDevID = NULL} /* терминатор */
};

/* Массив описателей всех модулей */
static const module_descriptor_t MODULE_DESCRIPTORS[] = {
    {.name = "Roll", .data = &ext_mod_cfg.motor_roll, .data_size = sizeof(motion_data_t), .bindings = MOTOR_BINDINGS},
    {.name = "Pitch", .data = &ext_mod_cfg.motor_pitch, .data_size = sizeof(motion_data_t), .bindings = MOTOR_BINDINGS},
    {.name = "Yaw", .data = &ext_mod_cfg.motor_yaw, .data_size = sizeof(motion_data_t), .bindings = MOTOR_BINDINGS},
    {.name = "IMU", .data = &ext_mod_cfg.imu, .data_size = sizeof(imu_data_t), .bindings = IMU_BINDINGS},
    {NULL, NULL, 0, NULL} /* терминатор */
};

/* ********************************************************** */
void Init_Ext_Modules(const char* group_name) {
  /* Регистрируем все переменные внешних модулей через config_service */
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = virtual_entries,
      .on_load        = NULL,
      .on_save        = NULL,
      .on_missing     = Reset_Config,
      .config_getter  = Get_Config,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err == ESP_OK) {
    err = Config_Load_NVS(group_name);
    if(err != ESP_OK) SC_LOG_E("%s Config", "Load Failed, Code: %s", group_name, esp_err_to_name(err));
  }

  /* Ищем уникальные ключи из MODULE_DESCRIPTORS и валидация размеров */
  bind_keys_count = 0;
  for(size_t i = 0; i < MAX_EXT_MODULES; i++) {
    if(MODULE_DESCRIPTORS[i].name == NULL) break;
    const char* name  = MODULE_DESCRIPTORS[i].name;
    bool        found = false;
    for(size_t j = 0; j < bind_keys_count; j++) {
      if(strcmp(bind_keys[j], name) == 0) {
        found = true;
        break;
      }
    }
    if(!found && bind_keys_count < MAX_EXT_MODULES) {
      strlcpy(bind_keys[bind_keys_count], name, sizeof(bind_keys[0]));
      bind_keys_count++;
    }
    for(const ms_bind_entry_t* b = MODULE_DESCRIPTORS[i].bindings; b && b->CatDevID != NULL; b++) {
      if(b->offset >= MODULE_DESCRIPTORS[i].data_size) {
        SC_LOG_E("Ext Modules", "Binding error in %s: offset %d > size %d", name, b->offset, MODULE_DESCRIPTORS[i].data_size);
        return;
      }
    }
  }

  /* Инициализируем сервис и регистрируем виртуальные модули */
  Init_Module_Service(MODULE_DESCRIPTORS);
}
