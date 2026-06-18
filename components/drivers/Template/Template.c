/* components/drivers/Template/Template.c */
#include "Template.h"

#include <string.h>

#include "config_service.h"
#include "system_console.h"


/* ********************************************************** */
/* Настройки компонента */
template_cfg_t template = {0};

/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) {
  SC_LOG_D("Reset Template Config", "");
  template.count = 0;
  /* ... */
}

/* Записи NVS */
static nvs_entry_t config_entries[] = {
    {"TMP.Count", &template.count, NVS_TYPE_U32, sizeof(template.count), NULL},
    /* ... */
    {NULL, NULL, 0, 0, true, NULL},
};

/* Возвращаем объект с настройками модуля (для встраивания JSON в родительский объект) */
static JSON* Get_Config(void) {
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;
  JSON_AddNumberToObject(root, "TMP.Count", template.count);
  /* ... */
  return root;
}

/* ********************************************************** */
/* Функция регистрации конфигурации */
void Init_Template_Config(const char* group_name) {
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = config_entries,
      .on_load        = NULL,
      .on_save        = NULL,
      .on_missing     = Reset_Config,
      .config_getter  = Get_Config,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err != ESP_OK) return SC_LOG_E("Register Template", "Err: %s", esp_err_to_name(err));

  /* Загружаем конфигурацию */
  err = Config_Load_NVS(group_name);
  if(err != ESP_OK) SC_LOG_E("Register Template", "Load Failed, Code: %s", esp_err_to_name(err));
}
