/* components/core/api_service/api_service.c */
#include "api_service.h"

__weak void OnModuleConfigReceived(iface_t source_request, meta_data_t* meta_data, void* data) {
  SC_LOG_W("OnModuleConfigReceived", "No specific config receiver implemented");
}

__weak void JoinDevice(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void EmptyHeader(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void EmptyArgument(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void Restart(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void DefaultConfig(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void CreateBackup(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void DownloadModuleFW(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UpgradeSelf(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void DeleteFile(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void CheckApp(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void CheckWS(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void APList(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void FSInfo(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleList(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleCapture(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleInfo(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleMode(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleConfig(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleTelemetry(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleSrteam_1(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleSrteam_2(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ModuleSrteam_3(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void Bootloader(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UpgradeStart(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UpgradeProcess(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UpgradeCompleted(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UpgradeError(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UploadStart(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UploadProcess(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UploadComplete(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void UploadError(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ServerCheck(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void Data(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void ClearNVS(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void BindModKey(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void Save(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void NoSave(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void MotorInit(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void AccCalibInit(iface_t source_request, meta_data_t* meta_data, void* data) {}
__weak void MagnCalibInit(iface_t source_request, meta_data_t* meta_data, void* data) {}

EventGroupHandle_t group;

static void MessageForward(meta_data_t* meta_data, const char* data) {
  iface_t module_port = IFACE_NOWHERE;
  for(uint8_t i = 0; i < mcfg.ModCnt; i++) {
    if(strcmp(mcfg.ModList[i].ModSN, meta_data->module_sn) == 0) {
      meta_data->TrgBusID = mcfg.ModList[i].ModBusID;
      meta_data->RetBusID = mcfg.DevBusID;
      module_port         = mcfg.ModList[i].ModIface;
    }
  }
  JSON* root = GetRootData(data);
  if(!root) return SC_LOG_E("Message Forward", "JSON Parse is NULL");
  print_iface(module_port, meta_data, root, LOG_INFO, "", "");
  if(root) JSON_Delete(root);
}

/* ********************************************************** */
/* Структура параметров для задачи ожидания */
typedef struct {
  EventGroupHandle_t group;
  iface_t            source_request;
  meta_data_t        meta_data;
  TickType_t         timeout;
  EventBits_t        bits;
  void (*callback)(iface_t source_request, meta_data_t* meta_data, void* data);
  TaskHandle_t* task_handle;
} wait_task_params_t;

/* Универсальная задача ожидания */
static void wait_task(void* pvParameters) {
  wait_task_params_t* params = (wait_task_params_t*) pvParameters;
  if(params->task_handle != NULL) *params->task_handle = xTaskGetCurrentTaskHandle();
  EventBits_t uxBits = xEventGroupWaitBits(params->group, params->bits, pdTRUE, pdFALSE, pdMS_TO_TICKS(params->timeout));
  esp_err_t   result = (uxBits & params->bits) ? ESP_OK : ESP_FAIL;
  if(result == ESP_FAIL && params->callback) { params->callback(params->source_request, &(params->meta_data), NULL); }
  if(params->task_handle != NULL) *params->task_handle = NULL;
  free((void*) params->meta_data.module_sn);
  free(params);
  vTaskDelete(NULL);
}

void time_waiting_async(iface_t source_request, meta_data_t* meta_data, TickType_t timeout, EventGroupHandle_t group, EventBits_t bits,
                        TaskHandle_t* task_handle, const char* task_name,
                        void (*callback)(iface_t source_request, meta_data_t* meta_data, void* data)) {
  if(!group) return SC_LOG_E("time_waiting_async", "Event Group Not Initialized");
  if(task_handle != NULL && *task_handle != NULL) {
    eTaskState state = eTaskGetState(*task_handle);
    if(state != eDeleted && state != eInvalid) {
      vTaskDelete(*task_handle);
      SC_LOG_W("time_waiting_async", "Previous task '%s' deleted", task_name);
    }
    *task_handle = NULL;
  }
  wait_task_params_t* params = calloc(1, sizeof(wait_task_params_t));
  if(params == NULL) return SC_LOG_E("time_waiting_async", "Memory Allocation Failed");
  params->group               = group;
  params->meta_data           = *meta_data;
  params->meta_data.module_sn = strdup(meta_data->module_sn);
  params->source_request      = source_request;
  params->timeout             = timeout;
  params->bits                = bits;
  params->callback            = callback;
  params->task_handle         = task_handle;
  if(xTaskCreate(wait_task, task_name, 4096, (void*) params, 5, task_handle) != pdPASS) {
    free((void*) params->meta_data.module_sn);
    free(params);
    SC_LOG_E("time_waiting_async", "Failed Create Task");
  }
}

/* Функция отмены ожидания */
void cancel_wait_task(TaskHandle_t* task_handle) {
  if(task_handle == NULL || *task_handle == NULL) return;
  eTaskState state = eTaskGetState(*task_handle);
  if(state != eDeleted && state != eInvalid) {
    vTaskDelete(*task_handle);
    SC_LOG_D("cancel_wait_task", "Task Deleted");
  }
  *task_handle = NULL;
}

void bit_set(EventGroupHandle_t group, EventBits_t bits) {
  if(!group) {
    SC_LOG_E("bit_set", "Event Group Not Initialized");
    return;
  }
  xEventGroupSetBits(group, bits);
}

/* ********************************************************** */
/* Обработчики запросов GET */
void Parser_GET(iface_t source_request, meta_data_t* meta_data, void* data) {
  // SC_LOG_D("Parser GET", "Source: %d | ModSN: %s | A: %d | V: %s", source_request, meta_data->module_sn, meta_data->a_code, data);
  if(meta_data->a_code == 0) return SC_LOG_W("Parser GET", "Unknown Argument");
  if(is_packet_for_us(meta_data->module_sn)) {
    for(size_t i = 0; argument_map[i].arg_str != NULL; i++) {
      if(argument_map[i].code == meta_data->a_code && argument_map[i].flag & F_GET_ACCESS)
        argument_map[i].functionPtr(source_request, meta_data, (void*) data);
    }
  } else MessageForward(meta_data, (const char*) data);
}

/* Обработчики запросов SET */
void Parser_SET(iface_t source_request, meta_data_t* meta_data, void* data) {
  // SC_LOG_D("Parser SET", "Source: %d | ModSN: %s | A: %d | V: %s", source_request, meta_data->module_sn, meta_data->a_code, data);
  if(meta_data->a_code == 0) return SC_LOG_W("Parser SET", "Unknown Argument");
  if(meta_data->a_code == A_BIND_MOD_KEY) return BindModKey(source_request, meta_data, data);
  if(meta_data->a_code == A_UPG_SELF) return UpgradeSelf(source_request, meta_data, data);
  if(is_packet_for_us(meta_data->module_sn)) {
    for(size_t i = 0; argument_map[i].arg_str != NULL; i++) {
      if(argument_map[i].code == meta_data->a_code && argument_map[i].flag & F_SET_ACCESS) {
        argument_map[i].functionPtr(source_request, meta_data, (void*) data);
        return;
      }
    }
    JSON* root = GetRootData(data);
    if(!root) return SC_LOG_E("Parser GET", "JSON Parse is NULL");
    JSON* changed = JSON_CreateObject();
    if(!changed) {
      if(root) JSON_Delete(root);
      return SC_LOG_E("Parser SET", "Failed Create JSON Object");
    }
    if(meta_data->a_code == A_SAVE) Config_Set(root, changed, true);
    else if(meta_data->a_code == A_NOSAVE) Config_Set(root, changed, false);
    meta_data->h_code = H_OK;
    if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
    print_iface(source_request, meta_data, changed, LOG_INFO, "System", "Config Changed");
    if(changed) JSON_Delete(changed);
    if(root) JSON_Delete(root);
  } else MessageForward(meta_data, (const char*) data);
}

/* Обработчики запросов OK! */
void Parser_OK(iface_t source_request, meta_data_t* meta_data, void* data) {
  // SC_LOG_D("Parser OK!", "Source: %d | ModSN: %s | A: %d | V: %s", source_request, meta_data->module_sn, meta_data->a_code, (const char*) data);
  if(meta_data->a_code == 0) return SC_LOG_W("Parser OK!", "Unknown Argument");
  if(is_packet_for_us(meta_data->module_sn)) {
    for(size_t i = 0; argument_map[i].arg_str != NULL; i++) {
      if(argument_map[i].code == meta_data->a_code && argument_map[i].flag & F_OK_ACCESS) {
        argument_map[i].functionPtr(source_request, meta_data, (void*) data);
        return;
      }
    }
  } else MessageForward(meta_data, (const char*) data);
}

/* Обработчики запросов ER! */
void Parser_ER(iface_t source_request, meta_data_t* meta_data, void* data) {
  // SC_LOG_D("Parser ER!", "Source: %d | ModSN: %s | Argument: %d | Value: %s", source_request, meta_data->module_sn, meta_data->a_code, data);
  if(meta_data->a_code == 0) return SC_LOG_W("Parser ER!", "Unknown Argument");
  if(is_packet_for_us(meta_data->module_sn)) {
    for(size_t i = 0; argument_map[i].arg_str != NULL; i++) {
      if(argument_map[i].code == meta_data->a_code && argument_map[i].flag & F_ER_ACCESS)
        argument_map[i].functionPtr(source_request, meta_data, (void*) data);
    }
  } else MessageForward(meta_data, (const char*) data);
}

/* ********************************************************** */
/* Инициализация группы событий API */
void Init_API_EventGroup() {
  if(!group) group = xEventGroupCreate();
  return SC_LOG_I("Init API EventGroup", "");
}
