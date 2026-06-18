/* components/core/gp_out/gp_out.c */

#include "gp_out.h"

#include <freertos/FreeRTOS.h>
#include <string.h>

#include "common.h"
#include "config_service.h"
#include "dictionary.h"
#include "http_service.h"
#include "system_console.h"


/* ********************************************************** */
#define TASK_PERIOD_MS 100 /* Период опроса, ms */

/* Внутренняя структура состояния выхода */
typedef struct {
  gpio_num_t pin;
  char*      state_key;       /* Ключ состояния */
  char*      delay_key;       /* Ключ таймаута */
  uint8_t    active_level;    /* Уровень активного состояния */
  bool       is_active;       /* Текущее состояние */
  TickType_t deactivate_time; /* Время смены состояния */
} gpo_channel_t;

/* Контекст модуля */
static struct {
  gpo_channel_t* channels;      /* Параметры канала */
  size_t         channel_count; /* Количество каналов */
  TaskHandle_t   task_handle;   /* Хендлер задачи */
  nvs_entry_t*   entries;       /* Динамический массив записей для регистрации */
  gpo_config_t*  base_configs;  /* Сохраняем исходную конфигурацию для default */
} ctx = {0};

/* ********************************************************** */
/* Сбор и возврат всех переменных GPO в JSON объект */
static JSON* Get_Config(void) {
  if(!ctx.entries) return NULL;
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;
  for(size_t i = 0; ctx.entries[i].key != NULL; i++) {
    if(ctx.entries[i].type == NVS_TYPE_U8) {
      uint8_t value = *(uint8_t*) ctx.entries[i].value;
      JSON_AddNumberToObject(root, ctx.entries[i].key, value);
    } else if(ctx.entries[i].type == NVS_TYPE_U32) {
      uint32_t value = *(uint32_t*) ctx.entries[i].value;
      JSON_AddNumberToObject(root, ctx.entries[i].key, value);
    }
  }
  return root;
}

/* ********************************************************** */
/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) {
  SC_LOG_D("GPO Reset Config", "");
  if(!ctx.base_configs || !ctx.channels) return;
  for(size_t i = 0; i < ctx.channel_count; i++) {
    uint8_t*  state = (uint8_t*) GetConfigParam(ctx.channels[i].state_key);
    uint32_t* delay = (uint32_t*) GetConfigParam(ctx.channels[i].delay_key);
    if(state) *state = ctx.base_configs[i].default_state;
    if(delay) *delay = ctx.base_configs[i].default_delay;
    SC_LOG_D("GPO Reset Config", "Channel %s, State: %d, Delay: %d", ctx.channels[i].state_key, ctx.base_configs[i].default_state,
             ctx.base_configs[i].default_delay);
  }
}

/* ********************************************************** */
/* Отправка уведомления при изменении состояния */
static void gpo_state_updated(void) {
  JSON* changes = JSON_CreateObject();
  if(changes) {
    for(size_t i = 0; i < ctx.channel_count; i++) {
      uint8_t* state = (uint8_t*) GetConfigParam(ctx.channels[i].state_key);
      if(state) JSON_AddNumberToObject(changes, ctx.channels[i].state_key, *state);
    }
    meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
    WS_Send(&meta_data, changes, LOG_INFO, "GPO", "State Changed");
    JSON_Delete(changes);
  }
}

/* Задача управления выходами */
static void gpo_control_task(void* arg) {
  (void) arg;
  TickType_t last_wake_time = xTaskGetTickCount();
  while(1) {
    TickType_t now = xTaskGetTickCount();
    for(size_t i = 0; i < ctx.channel_count; i++) {
      gpo_channel_t* ch        = &ctx.channels[i];
      uint8_t*       state_ptr = (uint8_t*) GetConfigParam(ch->state_key);
      uint32_t*      delay_ptr = (uint32_t*) GetConfigParam(ch->delay_key);
      if(!state_ptr || !delay_ptr) continue;
      uint8_t  target_state = *state_ptr;
      uint32_t delay_sec    = *delay_ptr;

      /* Включение */
      if(target_state == 1 && !ch->is_active) {
        SC_LOG_D("GPO", "'%s' On", ch->state_key);
        gpio_set_level(ch->pin, ch->active_level);
        ch->is_active = true;
        if(delay_sec > 0) ch->deactivate_time = now + pdMS_TO_TICKS(delay_sec * 1000);
        gpo_state_updated();
      }

      /* Таймаут */
      if(target_state == 1 && ch->is_active && ch->deactivate_time > 0 && now >= ch->deactivate_time) {
        SC_LOG_D("GPO", "'%s' Off", ch->state_key);
        gpio_set_level(ch->pin, !ch->active_level);
        ch->is_active       = false;
        ch->deactivate_time = 0;
        *state_ptr          = 0; /* Сохраняем в структуру потому что изменение по таймауту */
        gpo_state_updated();
      }

      /* Выключение по команде */
      if(target_state == 0 && ch->is_active) {
        SC_LOG_D("GPO", "'%s' Off", ch->state_key);
        gpio_set_level(ch->pin, !ch->active_level);
        ch->is_active       = false;
        ch->deactivate_time = 0;
        gpo_state_updated();
      }
    }
    vTaskDelayUntil(&last_wake_time, pdMS_TO_TICKS(TASK_PERIOD_MS));
  }

  SC_LOG_E("GPO Task", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация компонента */
void Init_GPO_Config(const char* group_name, const gpo_config_t* configs) {
  if(!group_name || !configs) Fatal_Error("Init GPO", "Invalid Input Params");

  /* Подсчитываем количество выходов */
  size_t count = 0;
  while(configs[count].pin != GPIO_NUM_NC) count++;
  if(count == 0) return;

  /* Сохраняем базовую конфигурацию для default */
  ctx.base_configs = (gpo_config_t*) calloc(count + 1, sizeof(gpo_config_t));
  if(!ctx.base_configs) Fatal_Error("Init GPO", "Memory Failed");
  memcpy(ctx.base_configs, configs, count * sizeof(gpo_config_t));
  memcpy(&ctx.base_configs[count], &configs[count], sizeof(gpo_config_t));

  /* Создаем каналы */
  ctx.channels = (gpo_channel_t*) calloc(count, sizeof(gpo_channel_t));
  if(!ctx.channels) {
    free(ctx.base_configs);
    Fatal_Error("Init GPO", "Memory Failed");
  }

  /* Создаем записи для конфигурации (2 записи на канал + терминатор) */
  size_t entry_count = count * 2;
  ctx.entries        = (nvs_entry_t*) calloc(entry_count + 1, sizeof(nvs_entry_t));
  if(!ctx.entries) {
    free(ctx.channels);
    free(ctx.base_configs);
    Fatal_Error("Init GPO", "Entries Allocation Failed");
  }

  /* Заполняем структуры */
  for(size_t i = 0; i < count; i++) {
    const gpo_config_t* cfg      = &configs[i];
    gpo_channel_t*      ch       = &ctx.channels[i];
    size_t              base_len = strlen(cfg->config_key);

    /* Создаем ключи */
    ch->state_key                = malloc(base_len + 1);
    ch->delay_key                = malloc(base_len + 4);
    if(!ch->state_key || !ch->delay_key) Fatal_Error("Init GPO", "Memory Failed");


    strcpy(ch->state_key, cfg->config_key);
    strcpy(ch->delay_key, cfg->config_key);
    strcat(ch->delay_key, "Del");

    ch->pin             = cfg->pin;
    ch->active_level    = cfg->active_level;
    ch->is_active       = false;
    ch->deactivate_time = 0;

    /* Инициализация GPIO */
    gpio_reset_pin(cfg->pin);
    gpio_set_direction(cfg->pin, GPIO_MODE_OUTPUT);
    gpio_set_level(cfg->pin, !cfg->active_level);

    /* Создаем переменные в куче */
    uint8_t*  state_var = (uint8_t*) malloc(sizeof(uint8_t));
    uint32_t* delay_var = (uint32_t*) malloc(sizeof(uint32_t));
    if(!state_var || !delay_var) Fatal_Error("Init GPO", "Memory Failed");

    /* Устанавливаем значения по умолчанию */
    *state_var                     = cfg->default_state;
    *delay_var                     = cfg->default_delay;

    /* Создаем запись для состояния */
    size_t idx                     = i * 2;
    ctx.entries[idx].key           = ch->state_key;
    ctx.entries[idx].value         = state_var;
    ctx.entries[idx].type          = NVS_TYPE_U8;
    ctx.entries[idx].size          = sizeof(uint8_t);
    ctx.entries[idx].in_nvs        = false;
    ctx.entries[idx].on_update     = NULL;

    /* Создаем запись для таймаута */
    ctx.entries[idx + 1].key       = ch->delay_key;
    ctx.entries[idx + 1].value     = delay_var;
    ctx.entries[idx + 1].type      = NVS_TYPE_U32;
    ctx.entries[idx + 1].size      = sizeof(uint32_t);
    ctx.entries[idx + 1].in_nvs    = false;
    ctx.entries[idx + 1].on_update = NULL;
  }

  ctx.channel_count = count;

  /* Регистрация группы */
  nvs_group_t group = {
      .name           = group_name,
      .section_config = ctx.entries,
      .on_load        = NULL,
      .on_save        = NULL,
      .on_missing     = Reset_Config,
      .config_getter  = Get_Config,
  };

  esp_err_t err = Config_Group_Registrar(&group);
  if(err != ESP_OK) {
    /* Очистка при ошибке */
    for(size_t i = 0; i < count; i++) {
      free(ctx.channels[i].state_key);
      free(ctx.channels[i].delay_key);
      size_t idx = i * 2;
      free((void*) ctx.entries[idx].value);
      free((void*) ctx.entries[idx + 1].value);
    }
    free(ctx.channels);
    free(ctx.entries);
    free(ctx.base_configs);
    Fatal_Error("Init GPO", "Registrar Failed");
  }

  /* Загружаем конфигурацию из NVS */
  err = Config_Load_NVS(group_name);
  if(err != ESP_OK) SC_LOG_W("Init GPO", "Config Load Failed, Using Defaults");

  /* Создаем задачу управления и регистрируем функцию генерации JSON конфига */
  if(xTaskCreate(gpo_control_task, "GPO Task", 4096, NULL, 5, &ctx.task_handle) != pdPASS) Fatal_Error("Init GPO", "Task Failed");
}
