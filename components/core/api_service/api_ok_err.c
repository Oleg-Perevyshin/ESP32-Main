/* components/core/api_service/api_ok_err.c */
#include <string.h>

#include "api_service.h"



// void UpgradeStart(iface_t source_request, meta_data_t* meta_data, void* data) { bit_set(OK_UPGRADE_START_BIT); }
// void UpgradeProcess(iface_t source_request, meta_data_t* meta_data, void* data) { bit_set(OK_UPGRADE_PROCESS_BIT); }
// void UpgradeCompleted(iface_t source_request, meta_data_t* meta_data, void* data) { bit_set(OK_UPGRADE_COMPLETED_BIT); }
// void UpgradeError(iface_t source_request, meta_data_t* meta_data, void* data) {}

/* Устройство присоединилось к группе на сервере */
void JoinDevice(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  const char* value = (const char*) data;
  JSON*       root  = GetRootData(value);
  if(!root) return SC_LOG_W("API SET JoinDev", "Failed Parse JSON");
  JSON* dev_sn = JSON_GetObjectItem(root, "DevSN");
  if(JSON_IsType(dev_sn, JSON_CHECK_STRING)) {
    char* dev_sn_str = dev_sn->value_str;
    if(strcmp(dev_sn_str, mcfg.DevSN) == 0) {
      SC_LOG_D("API SET JoinDev", "Device Connected");
      print_iface(source_request, meta_data, NULL, LOG_INFO, "System", "Device Connected");
    } else SC_LOG_W("JoinGroup", "Not Enough Data");
  }
  JSON_Delete(root);
}
