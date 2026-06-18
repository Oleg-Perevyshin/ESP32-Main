/* main/02.00.000-00/ext_modules.c */
#include "ext_modules.h"

#include <esp_err.h>
#include <stddef.h>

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
    {"LS1.Mode", &ext_mod_cfg.s1.mode, NVS_TYPE_U8, sizeof(ext_mod_cfg.s1.mode), false, NULL},
    {"LS2.Mode", &ext_mod_cfg.s2.mode, NVS_TYPE_U8, sizeof(ext_mod_cfg.s2.mode), false, NULL},
    {NULL, NULL, 0, 0, false, NULL},
};

static void Reset_Config(void) {
  /* Сделать сброс значений */
  SC_LOG_D("Reset Template Config", "");
}

/* Возвращаем настройки модулей с ключами привязки */
static JSON* Get_Config(void) {
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;
  JSON_AddNumberToObject(root, "S1.Mode", ext_mod_cfg.s1.mode);

  JSON_AddNumberToObject(root, "S2.Mode", ext_mod_cfg.s2.mode);

  /* Добавляем пустую привязку и все остальные */
  JSON* bind_array = JSON_CreateArray();
  if(!bind_array) {
    if(root) JSON_Delete(root);
    return NULL;
  }
  JSON* empty_bind_obj = JSON_CreateObject();
  if(empty_bind_obj) {
    JSON_AddStringToObject(empty_bind_obj, "id", "bindkey-empty");
    JSON_AddStringToObject(empty_bind_obj, "name", "---");
    JSON_AddStringToObject(empty_bind_obj, "value", "");
    JSON_AddStringToObject(empty_bind_obj, "class", "");
    JSON_AddItemToArray(bind_array, empty_bind_obj);
  } else SC_LOG_W("Get Config", "Failed Create Empty Bind Object");
  for(uint8_t i = 0; i < bind_keys_count; i++) {
    JSON* bind_obj = JSON_CreateObject();
    if(!bind_obj) {
      SC_LOG_W("Get Config", "Failed Create Object For BindKey '%s'", bind_keys[i]);
      continue;
    }
    char id_str[16];
    snprintf(id_str, sizeof(id_str), "bindkey-%d", i + 1);
    JSON_AddStringToObject(bind_obj, "id", id_str);
    JSON_AddStringToObject(bind_obj, "name", bind_keys[i]);
    JSON_AddStringToObject(bind_obj, "value", bind_keys[i]);
    JSON_AddStringToObject(bind_obj, "class", "");
    JSON_AddItemToArray(bind_array, bind_obj);
  }
  JSON_AddItemToObject(root, "ModBindKey-S", bind_array);
  return root;
}

/* Привязки для датчиков (одинаковые для S1, S2) */
static const ms_bind_entry_t SENSOR_BINDINGS[] = {
    BIND("02.10.000-00", MAKE_HA(H_GET, A_MODULE_CAPTURE), 0, lora_module_info_t, ModuleSN, PT_STR),

    BIND("02.10.000-00", MAKE_HA(H_GET, A_MODULE_INFO), 0, lora_module_info_t, ModuleSN, PT_STR),
    BIND("02.10.000-00", MAKE_HA(H_GET, A_MODULE_INFO), 1, lora_module_info_t, ModuleName, PT_STR),
    BIND("02.10.000-00", MAKE_HA(H_GET, A_MODULE_INFO), 2, lora_module_info_t, ModuleFW, PT_U32),

    BIND("02.10.000-00", MAKE_HA(H_SET, A_MODULE_MODE), 0, lora_sensor_t, mode, PT_U8),

    BIND("02.10.000-00", MAKE_HA(H_SET, A_MODULE_CFG), 0, lora_sensor_t, mode, PT_U8),

    {.CatDevID = NULL}, /* терминатор */
};

/* Массив описателей всех модулей */
static const module_descriptor_t MODULE_DESCRIPTORS[] = {
    {.name = "S1", .data = &ext_mod_cfg.s1, .data_size = sizeof(lora_sensor_t), .bindings = SENSOR_BINDINGS},
    {.name = "S2", .data = &ext_mod_cfg.s2, .data_size = sizeof(lora_sensor_t), .bindings = SENSOR_BINDINGS},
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
