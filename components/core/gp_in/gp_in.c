/* components/core/gp_in/gp_in.c */
#include "gp_in.h"

// #include <esp_adc/adc_cali.h>
// #include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#include <freertos/FreeRTOS.h>
// #include <hal/adc_types.h>
#include <string.h>

#include "common.h"
#include "config_service.h"
#include "dictionary.h"
#include "http_service.h"
#include "soc/adc_channel.h"
#include "system_console.h"


#define DEBOUNCE_DELAY_MS 50  /* 50 ms дебаунс для цифровых входов */
#define TASK_PERIOD_MS    100 /* Период опроса, ms */

typedef struct {
  gpio_num_t    pin;
  char*         state_key; /* Ключ состояния */
  uint8_t       input_type;
  uint8_t       pull_mode;
  uint16_t      adc_atten;
  uint8_t       last_raw_value;   /* Для цифровых: 0/1, для аналоговых: старший байт raw */
  uint32_t      last_change_time; /* Для дебаунса (только digital) */
  uint8_t       debounced_state;  /* Стабильное состояние (только digital) */
  adc_channel_t adc_channel;      /* Преобразованный канал ADC (только analog) */
  adc_unit_t    adc_unit;
} gpi_channel_t;

static struct {
  gpi_channel_t*            channels;
  size_t                    channel_count;
  TaskHandle_t              task_handle;
  nvs_entry_t*              entries;
  gpi_config_t*             base_configs;
  adc_oneshot_unit_handle_t adc1_handle;
  adc_oneshot_unit_handle_t adc2_handle;
  adc_cali_handle_t         cali_handle;
} ctx = {0};

/* ********************************************************** */
/* Преобразование GPIO в ADC канал и unit */
static bool gpio_to_adc_channel(gpio_num_t pin, adc_unit_t* unit, adc_channel_t* channel) {
  switch(pin) {
    /* ADC1 */
    case GPIO_NUM_36:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_0;
      return true;
    case GPIO_NUM_37:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_1;
      return true;
    case GPIO_NUM_38:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_2;
      return true;
    case GPIO_NUM_39:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_3;
      return true;
    case GPIO_NUM_32:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_4;
      return true;
    case GPIO_NUM_33:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_5;
      return true;
    case GPIO_NUM_34:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_6;
      return true;
    case GPIO_NUM_35:
      *unit    = ADC_UNIT_1;
      *channel = ADC_CHANNEL_7;
      return true;
    /* ADC2 */
    case GPIO_NUM_4:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_0;
      return true;
    case GPIO_NUM_0:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_1;
      return true;
    case GPIO_NUM_2:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_2;
      return true;
    case GPIO_NUM_15:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_3;
      return true;
    case GPIO_NUM_13:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_4;
      return true;
    case GPIO_NUM_12:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_5;
      return true;
    case GPIO_NUM_14:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_6;
      return true;
    case GPIO_NUM_27:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_7;
      return true;
    case GPIO_NUM_25:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_8;
      return true;
    case GPIO_NUM_26:
      *unit    = ADC_UNIT_2;
      *channel = ADC_CHANNEL_9;
      return true;
    default: return false;
  }
}

/* Инициализация ADC для канала */
static void init_adc_channel(gpi_channel_t* ch) {
  if(ch->input_type != ANALOG) return;

  adc_oneshot_unit_handle_t*  handle      = NULL;
  adc_oneshot_unit_init_cfg_t init_config = {0};

  if(ch->adc_unit == ADC_UNIT_1) {
    if(!ctx.adc1_handle) {
      init_config.unit_id = ADC_UNIT_1;
      adc_oneshot_new_unit(&init_config, &ctx.adc1_handle);
    }
    handle = &ctx.adc1_handle;
  } else {
    if(!ctx.adc2_handle) {
      init_config.unit_id  = ADC_UNIT_2;
      init_config.ulp_mode = ADC_ULP_MODE_DISABLE;
      adc_oneshot_new_unit(&init_config, &ctx.adc2_handle);
    }
    handle = &ctx.adc2_handle;
  }

  adc_oneshot_chan_cfg_t config = {
      .atten    = (adc_atten_t) ch->adc_atten,
      .bitwidth = ADC_BITWIDTH_DEFAULT,
  };
  adc_oneshot_config_channel(*handle, ch->adc_channel, &config);
}

/* Получение значения ADC */
static int read_adc(gpi_channel_t* ch) {
  int raw = 0;
  if(ch->adc_unit == ADC_UNIT_1) adc_oneshot_read(ctx.adc1_handle, ch->adc_channel, &raw);
  else adc_oneshot_read(ctx.adc2_handle, ch->adc_channel, &raw);
  return raw;
}

/* ********************************************************** */
/* Получение JSON конфигурации */
static JSON* Get_Config(void) {
  if(!ctx.entries) return NULL;
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;
  for(size_t i = 0; ctx.entries[i].key != NULL; i++) {
    if(ctx.entries[i].type == NVS_TYPE_U8) {
      uint8_t value = *(uint8_t*) ctx.entries[i].value;
      JSON_AddNumberToObject(root, ctx.entries[i].key, value);
    }
  }
  return root;
}

/* ********************************************************** */
/* Сброс настроек по умолчанию */
static void Reset_Config(void) {
  SC_LOG_D("GPI Reset Config", "");
  if(!ctx.base_configs || !ctx.channels) return;
  for(size_t i = 0; i < ctx.channel_count; i++) {
    uint8_t* state = (uint8_t*) GetConfigParam(ctx.channels[i].state_key);
    if(state) *state = 0;
    SC_LOG_D("GPI Reset Config", "Channel %s Init 0", ctx.channels[i].state_key);
  }
}

/* ********************************************************** */
/* Отправка уведомления при изменении состояния */
static void gpi_state_updated(void) {
  JSON* changes = JSON_CreateObject();
  if(changes) {
    for(size_t i = 0; i < ctx.channel_count; i++) {
      uint8_t* state = (uint8_t*) GetConfigParam(ctx.channels[i].state_key);
      if(state) JSON_AddNumberToObject(changes, ctx.channels[i].state_key, *state);
    }
    meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
    WS_Send(&meta_data, changes, LOG_INFO, "GPI", "State Changed");
    JSON_Delete(changes);
  }
}

/* ********************************************************** */
/* Задача управления входами */
static void gpi_control_task(void* arg) {
  (void) arg;
  TickType_t last_wake_time = xTaskGetTickCount();
  while(1) {
    TickType_t now = xTaskGetTickCount();
    for(size_t i = 0; i < ctx.channel_count; i++) {
      gpi_channel_t* ch        = &ctx.channels[i];
      uint8_t*       state_ptr = (uint8_t*) GetConfigParam(ch->state_key);
      if(!state_ptr) continue;
      uint8_t current_value = 0;
      if(ch->input_type == DIGITAL) {
        int     raw_level = gpio_get_level(ch->pin);
        uint8_t raw_state = (raw_level == 1) ? 1 : 0;
        if(raw_state != ch->last_raw_value) {
          ch->last_raw_value   = raw_state;
          ch->last_change_time = now;
        }

        if((now - ch->last_change_time) >= pdMS_TO_TICKS(DEBOUNCE_DELAY_MS)) current_value = ch->last_raw_value;
        else current_value = ch->debounced_state;

        if(current_value != ch->debounced_state) {
          ch->debounced_state = current_value;
          if(*state_ptr != current_value) {
            *state_ptr = current_value;
            SC_LOG_D("GPI", "'%s' Changed to %d", ch->state_key, current_value);
            gpi_state_updated();
          }
        }
      } else {
        int raw_adc   = read_adc(ch);
        current_value = (uint8_t) (raw_adc >> 4); /* 12-bit -> 8-bit */
        if(*state_ptr != current_value) {
          *state_ptr = current_value;
          SC_LOG_D("GPI", "'%s' ADC: %d -> %d", ch->state_key, raw_adc, current_value);
          gpi_state_updated();
        }
      }
    }
    vTaskDelayUntil(&last_wake_time, pdMS_TO_TICKS(TASK_PERIOD_MS));
  }

  SC_LOG_E("GPI Task", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Инициализация компонента */
void Init_GPI_Config(const char* group_name, const gpi_config_t* configs) {
  if(!group_name || !configs) Fatal_Error("Init GPI", "Invalid Input");

  size_t count = 0;
  while(configs[count].pin != GPIO_NUM_NC) count++;
  if(count == 0) return;

  ctx.base_configs = (gpi_config_t*) calloc(count + 1, sizeof(gpi_config_t));
  if(!ctx.base_configs) Fatal_Error("Init GPI", "Memory Failed");
  memcpy(ctx.base_configs, configs, (count + 1) * sizeof(gpi_config_t));

  ctx.channels = (gpi_channel_t*) calloc(count, sizeof(gpi_channel_t));
  if(!ctx.channels) {
    free(ctx.base_configs);
    Fatal_Error("Init GPI", "Memory Failed");
  }

  ctx.entries = (nvs_entry_t*) calloc(count + 1, sizeof(nvs_entry_t));
  if(!ctx.entries) {
    free(ctx.channels);
    free(ctx.base_configs);
    Fatal_Error("Init GPI", "Entries Failed");
  }

  for(size_t i = 0; i < count; i++) {
    const gpi_config_t* cfg      = &configs[i];
    gpi_channel_t*      ch       = &ctx.channels[i];
    size_t              base_len = strlen(cfg->config_key);

    ch->state_key                = malloc(base_len + 1);
    if(!ch->state_key) Fatal_Error("Init GPI", "Memory Failed");
    strcpy(ch->state_key, cfg->config_key);

    ch->pin              = cfg->pin;
    ch->input_type       = cfg->input_type;
    ch->pull_mode        = cfg->pull_mode;
    ch->adc_atten        = cfg->adc_atten;
    ch->last_raw_value   = 0;
    ch->last_change_time = 0;
    ch->debounced_state  = 0;

    gpio_reset_pin(cfg->pin);
    if(cfg->input_type == DIGITAL) {
      gpio_set_direction(cfg->pin, GPIO_MODE_INPUT);
      if(cfg->pull_mode == PULL_UP) gpio_set_pull_mode(cfg->pin, GPIO_PULLUP_ONLY);
      else if(cfg->pull_mode == PULL_DOWN) gpio_set_pull_mode(cfg->pin, GPIO_PULLDOWN_ONLY);
      else if(cfg->pull_mode == PULL_UPDOWN) gpio_set_pull_mode(cfg->pin, GPIO_PULLUP_PULLDOWN);
      else gpio_set_pull_mode(cfg->pin, GPIO_FLOATING);
    } else {
      gpio_set_direction(cfg->pin, GPIO_MODE_DISABLE);
      if(!gpio_to_adc_channel(cfg->pin, &ch->adc_unit, &ch->adc_channel)) { Fatal_Error("Init GPI", "Invalid ADC pin"); }
      init_adc_channel(ch);
    }

    uint8_t* state_var = (uint8_t*) malloc(sizeof(uint8_t));
    if(!state_var) Fatal_Error("Init GPI", "Memory Failed");
    ctx.entries[i].key       = ch->state_key;
    ctx.entries[i].value     = state_var;
    ctx.entries[i].type      = NVS_TYPE_U8;
    ctx.entries[i].size      = sizeof(uint8_t);
    ctx.entries[i].in_nvs    = false;
    ctx.entries[i].on_update = NULL;
  }

  ctx.channel_count = count;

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
    for(size_t i = 0; i < count; i++) {
      free(ctx.channels[i].state_key);
      free((void*) ctx.entries[i].value);
    }
    free(ctx.channels);
    free(ctx.entries);
    free(ctx.base_configs);
    Fatal_Error("Init GPI", "Registrar Failed");
  }

  err = Config_Load_NVS(group_name);
  if(err != ESP_OK) SC_LOG_W("Init GPI", "Config Load Failed, Using Defaults");

  if(xTaskCreate(gpi_control_task, "GPI Task", 4096, NULL, 5, &ctx.task_handle) != pdPASS) Fatal_Error("Init GPI", "Task Failed");
}
