/* components/core/api_service/api_get.c */
#include "api_service.h"

/* Проверка работоспособности приложения (добавить JSON с системными данными о состоянии приложения) */
void CheckApp(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  print_iface(source_request, meta_data, NULL, LOG_INFO, "System", "Got File System Info");
}

/* Получить состояние сервера (статус HTTP сервера и подключения к базе данных) */
void ServerCheck(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  HTTP_Get_ServerStatus();
}

/* Проверка соединения по WebSocket */
void CheckWS(iface_t source_request, meta_data_t* meta_data, void* data) {}

/* Возвращаем список найденных точек доступа */
void APList(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  GetAPsList_Async(source_request);
}

/* Возвращаем информацию о файловой системе и содержимом */
void FSInfo(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  meta_data->h_code = H_OK;
  JSON* fs_info     = File_System_Info();
  if(fs_info) {
    JSON* response = JSON_CreateObject();
    if(response) {
      JSON_AddItemToObject(response, "CFG.FSInfo", fs_info);
      print_iface(source_request, meta_data, response, LOG_INFO, "System", "Got File System Info");
      JSON_Delete(response);
    } else JSON_Delete(fs_info);
  } else SC_LOG_E("API GET FSInfo", "");
}

/* Возвращаем список найденных устройств на шинах */
void ModuleList(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  JSON* module_list = GetModuleList(ALL_MODULES, "CFG.ModList", 0);
  if(module_list) {
    print_iface(source_request, meta_data, module_list, LOG_INFO, "System", "Got Module List");
    JSON_Delete(module_list);
  } else SC_LOG_E("API GET ModuleList", "");
}

/* Краткая информация о модуле */
void ModuleInfo(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(meta_data->h_code == H_GET) {
    if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
    JSON* module_info = GetModuleList(IFACE_ROOT_MODULE, "CFG.ModInfo", 0);
    if(module_info) {
      print_iface(source_request, meta_data, module_info, LOG_INFO, "System", "Got Module Info");
      JSON_Delete(module_info);
    } else SC_LOG_E("API GET ModInfo", "");
  } else if(meta_data->h_code == H_OK) {
    if(meta_data->format == CBOR_FORMAT) {
      /* Распаковываем CBOR в структуру */
      mod_list_t new_mod = {0};
      if(UnpackCBORModInfo((cbor_t*) data, meta_data->len, &new_mod)) {
        /* Добавляем в глобальный список */
        update_module_list(new_mod.ModIface, NULL, new_mod.ModSN, new_mod.ModName, new_mod.ModFW, new_mod.ModBindKey);
        SC_LOG_I("ModuleInfo", "Added module %s (bus:%d)", new_mod.ModName, new_mod.ModBusID);
      } else SC_LOG_E("ModuleInfo", "Failed to unpack CBOR module info");
    } else {
      JSON* root = JSON_Parse((const char*) data);
      if(!root) return SC_LOG_E("API GET ModInfo", "JSON Not Valid");
      JSON* ModIface   = JSON_GetObjectItem(root, "ModIface");
      JSON* ModBusID   = JSON_GetObjectItem(root, "ModBusID");
      JSON* ModSN      = JSON_GetObjectItem(root, "ModSN");
      JSON* ModName    = JSON_GetObjectItem(root, "ModName");
      JSON* ModFW      = JSON_GetObjectItem(root, "ModFW");
      JSON* ModBindKey = JSON_GetObjectItem(root, "ModBindKey");
      if(!JSON_IsType(ModIface, JSON_CHECK_NUMBER) || !JSON_IsType(ModBusID, JSON_CHECK_NUMBER) || !JSON_IsType(ModSN, JSON_CHECK_STRING) ||
         !JSON_IsType(ModName, JSON_CHECK_STRING) || !JSON_IsType(ModFW, JSON_CHECK_NUMBER) || !JSON_IsType(ModBindKey, JSON_CHECK_STRING)) {
        SC_LOG_E("API GET ModInfo", "JSON Content Not Correct");
        if(root) JSON_Delete(root);
        return;
      }
      update_module_list(ModIface->value_num, NULL, ModSN->value_str, ModName->value_str, ModFW->value_num, ModBindKey->value_str);
      if(root) JSON_Delete(root);
    }
  }
}

/* Возвращаем настройки текущего устройства */
void ModuleConfig(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(meta_data->h_code == H_GET) {
    if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
    JSON* full_config = Get_Dev_Config(NULL);
    if(full_config) {
      meta_data->h_code = H_OK;
      print_iface(source_request, meta_data, full_config, LOG_INFO, "System", "Got Module Config");
      JSON_Delete(full_config);
    } else SC_LOG_E("API GET ModCfg", "");
  } else if(meta_data->h_code == H_OK) {
    /* Просто вызываем weak функцию, которую переопределит конкретный проект */
    OnModuleConfigReceived(source_request, meta_data, data);
  }
}
