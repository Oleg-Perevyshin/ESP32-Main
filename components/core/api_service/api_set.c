/* components/core/api_service/api_set.c */
#include <mbedtls/base64.h>

#include "api_service.h"
#include "file_system.h"
#include "update_service.h"


#define CHUNK_SIZE       4096
#define FILE_BUFFER_SIZE 4096
#define MAX_FILENAME_LEN 32

static FILE*   file             = NULL;
static char    path[32]         = {0};
static size_t  upload_file_size = 0;
static size_t  bytes_received   = 0;
static uint8_t progress_5       = 0;

extern EventGroupHandle_t group;
static TaskHandle_t       upload_service_wait_handle = NULL;
extern const char*        BACKUP_CONFIG_PATH;

static bool is_valid_filename(const char* fname) {
  if(!fname || strlen(fname) == 0 || strlen(fname) >= MAX_FILENAME_LEN) {
    SC_LOG_W("is_valid_filename", "Incorrect Filename Len");
    return false;
  }
  static const char forbidden_chars[] = "\\/:*?\"<>|";
  for(const char* p = fname; *p; p++) {
    for(const char* fc = forbidden_chars; *fc; fc++) {
      if(*p == *fc) {
        SC_LOG_W("is_valid_filename", "Incorrect Filename");
        return false;
      }
    }
  }
  return true;
}

void UploadStart(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(!meta_data || !data) return SC_LOG_E("UploadStart", "Invalid Parameters");
  const char* value = (const char*) data;
  JSON*       root  = GetRootData(value);
  if(!root) return UploadError(source_request, meta_data, "UploadStart | Invalid JSON");

  progress_5           = 0;
  meta_data->h_code    = H_ER;
  JSON* current_id     = JSON_GetObjectItem(root, "CurrentID");
  JSON* file_name      = JSON_GetObjectItem(root, "FileName");
  JSON* file_extension = JSON_GetObjectItem(root, "FileExtension");
  JSON* file_size      = JSON_GetObjectItem(root, "FileSize");
  if(!JSON_IsType(current_id, JSON_CHECK_NUMBER)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Invalid Current ID");
  }
  if(!JSON_IsType(file_name, JSON_CHECK_STRING) || !is_valid_filename(file_name->value_str)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Invalid File Name");
  }
  if(!JSON_IsType(file_extension, JSON_CHECK_STRING)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Invalid File Extension");
  }
  int written = snprintf(path, sizeof(path), "/storage/%s", file_name->value_str);
  if(written >= sizeof(path)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Path Too Long");
  }
  if(strcmp(file_extension->value_str, "bin") != 0 && strcmp(file_extension->value_str, "txt") != 0 && strcmp(file_extension->value_str, "md") != 0 &&
     strcmp(file_extension->value_str, "pem") != 0) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Incorrect Extension");
  }
  Delete_File(path, false);
  if(file) fclose(file);
  file = fopen(path, "wb");
  if(!file) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Failed Open File");
  }
  setvbuf(file, NULL, _IOFBF, FILE_BUFFER_SIZE);

  if(!JSON_IsType(file_size, JSON_CHECK_NUMBER)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Invalid File Size");
  }
  upload_file_size = file_size->value_num;
  bytes_received   = 0;
  if(upload_file_size > 0) SC_LOG_D("UploadStart", "File: %s, Size: %zu", file_name->value_str, upload_file_size);

  /* Проверяем свободное место */
  fs_size_info_t fs_size_info = {0};
  FS_Size_Info(&fs_size_info);
  if(fs_size_info.free_bytes <= upload_file_size) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Not Enough Space In FS");
  }

  JSON* response = JSON_CreateObject();
  if(!response) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadStart | Failed Create JSON");
  }
  JSON_AddNumberToObject(response, "CurrentID", current_id->value_num);
  JSON_AddNumberToObject(response, "ChunkSize", CHUNK_SIZE);
  struct tm time_info;
  if(WiFi_Get_Local_Time(&time_info) == ESP_OK) {
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
    Option options[1] = {
        {.name = "Upload Progress", .timestamp = time_str, .type = TYPE_NUMBER, .int_value = 0},
    };
    create_json_data(response, "CFG.UlProg", options, sizeof(options) / sizeof(options[0]));
  }
  meta_data->h_code = H_OK;
  print_iface(source_request, meta_data, response, LOG_INFO, "System", "Upload Started");
  JSON_Delete(response);
  JSON_Delete(root);
  time_waiting_async(source_request, meta_data, 10000, group, SET_UPLOAD_PROCESS, &upload_service_wait_handle, "wait_upl_set", UploadError);
}

void UploadProcess(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(!meta_data || !data || meta_data->h_code != H_SET) return SC_LOG_E("UploadProcess", "Invalid Parameters");
  bit_set(group, SET_UPLOAD_PROCESS);
  if(!file) return UploadError(source_request, meta_data, "UploadProcess | No active upload");
  JSON* root = GetRootData((const char*) data);
  if(!root) return UploadError(source_request, meta_data, "UploadProcess | Failed JSON Parse");
  JSON* chunk_index = JSON_GetObjectItem(root, "ChunkIndex");
  JSON* json_data   = JSON_GetObjectItem(root, "Data");
  JSON* current_id  = JSON_GetObjectItem(root, "CurrentID");
  if(!JSON_IsType(chunk_index, JSON_CHECK_NUMBER) || !JSON_IsType(json_data, JSON_CHECK_STRING) || !JSON_IsType(current_id, JSON_CHECK_NUMBER)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadProcess | Invalid JSON Structure");
  }
  const char* base64_data = json_data->value_str;
  size_t      base64_len  = strlen(base64_data);
  size_t      decoded_len = 0;
  int         result      = mbedtls_base64_decode(NULL, 0, &decoded_len, (const unsigned char*) base64_data, base64_len);
  if(result != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadProcess | Failed Base64 Size");
  }
  if(bytes_received + decoded_len > upload_file_size) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadProcess | File Size Exceeded");
  }
  uint8_t* decoded_buffer = (uint8_t*) malloc(decoded_len);
  if(!decoded_buffer) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadProcess | Failed Memory Allocation");
  }
  size_t actual_decoded_len = 0;
  result                    = mbedtls_base64_decode(decoded_buffer, decoded_len, &actual_decoded_len, (const unsigned char*) base64_data, base64_len);
  if(result != 0) {
    free(decoded_buffer);
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadProcess | Base64 Decode Error");
  }
  size_t bytes_written = fwrite(decoded_buffer, 1, actual_decoded_len, file);
  free(decoded_buffer);
  if(bytes_written != actual_decoded_len || ferror(file)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadProcess | Write Error");
  }
  fflush(file);
  bytes_received += bytes_written;

  JSON* response = JSON_CreateObject();
  if(!response) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadProcess | Failed Create JSON Object");
  }
  JSON_AddNumberToObject(response, "ChunkIndex", chunk_index->value_num);
  JSON_AddNumberToObject(response, "Received", bytes_received);
  JSON_AddNumberToObject(response, "Total", upload_file_size);
  JSON_AddNumberToObject(response, "CurrentID", current_id->value_num);
  uint8_t progress_step = ((bytes_received * 100) / upload_file_size / 5) * 5;
  if(progress_step != progress_5) {
    progress_5 = progress_step;
    struct tm time_info;
    if(WiFi_Get_Local_Time(&time_info) == ESP_OK) {
      char time_str[32];
      strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
      Option options[1] = {
          {.name = "Upload Progress", .timestamp = time_str, .type = TYPE_NUMBER, .int_value = progress_step},
      };
      create_json_data(response, "CFG.UlProg", options, sizeof(options) / sizeof(options[0]));
    }
  }

  meta_data->h_code = H_OK;
  print_iface(source_request, meta_data, response, LOG_INFO, "System", "Upload Process");
  JSON_Delete(response);
  EventBits_t next_bits = (bytes_received >= upload_file_size) ? SET_UPLOAD_COMPLETED : SET_UPLOAD_PROCESS;
  if(root) JSON_Delete(root);
  time_waiting_async(source_request, meta_data, 10000, group, next_bits, &upload_service_wait_handle, "wait_upl", UploadError);
}

void UploadComplete(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(!meta_data || meta_data->h_code != H_SET) return SC_LOG_E("UploadComplete", "Invalid Parameters");
  bit_set(group, SET_UPLOAD_COMPLETED);

  JSON* root = GetRootData((const char*) data);
  if(!root) return UploadError(source_request, meta_data, "UploadCompleted | Failed JSON Parse");

  if(!file) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadCompleted | No Active Upload");
  }
  fclose(file);
  file         = NULL;
  JSON* crc_32 = JSON_GetObjectItem(root, "CRC32");
  if(!JSON_IsType(crc_32, JSON_CHECK_NUMBER)) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadCompleted | Invalid CRC In JSON");
  }
  uint32_t crc_received   = (uint32_t) crc_32->value_num;
  uint32_t crc_calculated = get_crc32file_espidf(path);

  JSON* response          = JSON_CreateObject();
  if(!response) {
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadCompleted | Failed Create Response");
  }

  if(crc_received != crc_calculated) {
    JSON_AddStringToObject(response, "Error", "CRC Mismatch");
    SC_LOG_W("UploadComplete", "CRC Mismatch: 0x%08X != 0x%08X", crc_received, crc_calculated);
    JSON_Delete(response);
    JSON_Delete(root);
    return UploadError(source_request, meta_data, "UploadCompleted | CRC Mismatch");
  }

  struct tm time_info;
  if(WiFi_Get_Local_Time(&time_info) == ESP_OK) {
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
    Option options[1] = {
        {.name = "Upload Progress", .timestamp = time_str, .type = TYPE_NUMBER, .int_value = 100},
    };
    create_json_data(response, "CFG.UlProg", options, sizeof(options) / sizeof(options[0]));
  }
  JSON* fs_info = File_System_Info();
  if(fs_info) JSON_AddItemToObject(response, "CFG.FSInfo", fs_info);
  meta_data->h_code = H_OK;
  meta_data->a_code = A_DATA;
  print_iface(source_request, meta_data, response, LOG_INFO, "System", "Upload Completed");
  SC_LOG_D("UploadComplete", "File %s Uploaded, Size: %u bytes", path, bytes_received);

  memset(path, 0, sizeof(path));
  bytes_received   = 0;
  upload_file_size = 0;
  JSON_Delete(response);
  JSON_Delete(root);
}

void UploadError(iface_t source_request, meta_data_t* meta_data, void* data) {
  const char* message = (const char*) data;
  if(message == NULL) { message = "Timeout Upload File"; }
  if(file) fclose(file);
  file             = NULL;
  bytes_received   = 0;
  upload_file_size = 0;
  JSON* response   = JSON_CreateObject();
  if(!response) return SC_LOG_E("Upload", "Timeout Upload File. Failed Create JSON Object");
  JSON* fs_info = Delete_File(path, true);
  memset(path, 0, sizeof(path));
  if(fs_info) JSON_AddItemToObject(response, "CFG.FSInfo", fs_info);
  meta_data->h_code = H_ER;
  meta_data->a_code = A_DATA;
  print_iface(source_request, meta_data, response, LOG_ERROR, "System", message);
  if(response) JSON_Delete(response);
  return SC_LOG_E("Upload", message);
}

/* Перезагрузить устройство */
void Restart(iface_t source_request, meta_data_t* meta_data, void* data) { Restart_Device(); }

/* Сбросить настройки по умолчанию */
void DefaultConfig(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  const char* value = (const char*) data;
  JSON*       root  = GetRootData(value);
  if(!root) return SC_LOG_W("API SET DefCfg", "Failed Parse JSON");
  JSON* target_config = JSON_GetObjectItem(root, "Target");
  if(JSON_IsType(target_config, JSON_CHECK_STRING)) Config_Reset_Default(target_config->value_str);
  else SC_LOG_E("API SET DefCfg", "");
  JSON_Delete(root);
}

/* Создать файл Backup с настройками */
void CreateBackup(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  JSON* config_json = Get_Dev_Config(NULL);
  if(!config_json) return SC_LOG_W("API SET CreateBackup", "Failed Parse JSON");
  char* config_json_str = JSON_Print(config_json);
  JSON_Delete(config_json);
  if(!config_json_str) return SC_LOG_E("API SET CreateBackup", "Print basic_config Failed");
  JSON* backup = Write_File(BACKUP_CONFIG_PATH, config_json_str, strlen(config_json_str));
  free((void*) config_json_str);
  if(backup == NULL) return SC_LOG_E("API SET CreateBackup", "Failed Write File");
  else JSON_Delete(backup);
}

/* Получить прошивку */
void DownloadModuleFW(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  const char* value = (const char*) data;
  JSON*       root  = GetRootData(value);
  if(!root) return SC_LOG_W("API SET DlModFW", "Failed Parse JSON");
  JSON* new_dev_sn = JSON_GetObjectItem(root, "ModSN");
  JSON* new_dev_fw = JSON_GetObjectItem(root, "VerFW");
  if(JSON_IsType(new_dev_sn, JSON_CHECK_STRING) && JSON_IsType(new_dev_fw, JSON_CHECK_NUMBER)) {
    if(get_cat_dev_id_by_sn(mcfg.CatModID, sizeof(mcfg.CatModID), new_dev_sn->value_str)) {
      strlcpy(mcfg.ModSN, new_dev_sn->value_str, sizeof(mcfg.ModSN));
      mcfg.ModFW = new_dev_fw->value_num;
      SC_LOG_I("DlModFW", "UpgModID: %s, UpgModSN: %s, UpgModFW: %d", mcfg.CatModID, mcfg.ModSN, mcfg.ModFW);
      HTTP_Download_Firmware();
    }
  } else SC_LOG_W("DlModFW", "UpgModID: %s, UpgModSN: %s, UpgModFW: %d", mcfg.CatModID, mcfg.ModSN, mcfg.ModFW);
  JSON_Delete(root);
}

/* Удалить файл из файловой системы указанному пути */
void DeleteFile(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  const char* value = (const char*) data;
  JSON*       root  = GetRootData(value);
  if(!root) return SC_LOG_W("API SET DelFile", "Failed Parse JSON");
  JSON* path_to_file = JSON_GetObjectItem(root, "Path");
  if(JSON_IsType(path_to_file, JSON_CHECK_STRING)) {
    JSON* fs_info = Delete_File(path_to_file->value_str, true);
    if(fs_info) {
      JSON* object      = JSON_CreateObject();
      meta_data->h_code = H_OK;
      JSON_AddItemToObject(object, "CFG.FSInfo", fs_info);
      print_iface(source_request, meta_data, object, LOG_INFO, "System", "Update File System Info");
      if(object) JSON_Delete(object);
    } else {
      meta_data->h_code = H_ER;
      print_iface(source_request, meta_data, fs_info, LOG_ERROR, "System", "File System Info");
      SC_LOG_D("API SET DelFile", "File Not Found");
    }
  }
  if(root) JSON_Delete(root);
}

/* Очистка раздела NVS */
void ClearNVS(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(source_request == IFACE_WS) meta_data->a_code = A_DATA;
  const char* value = (const char*) data;
  JSON*       root  = GetRootData(value);
  if(!root) return SC_LOG_W("API SET ClearNVS", "Failed Parse JSON");
  JSON* target_nvs = JSON_GetObjectItem(root, "Target");
  if(JSON_IsType(target_nvs, JSON_CHECK_STRING)) Config_ClearNVS(target_nvs->value_str);
  JSON_Delete(root);
}

/* Режим работы модуля */
void ModuleMode(iface_t source_request, meta_data_t* meta_data, void* data) {}

/* Прошивки изделия по FDCAN */
// void Bootloader(iface_t source_request, meta_data_t* meta_data, void* data) { /* Ждем ответ с размером чанка*/
//   /* Запрос размера чанка*/
//   mcfg.TrgBusID = get_bus_id_by_sn(meta_data->module_sn);
//   DEBUG_PRINT(LOG_INFO, "FDCAN_SET_UpgradeStart", "ModSN: %s | TargetID: %d", config.ModSN, config.TargetID);
//   // Готовим 4 байта версии прошивки (little‑endian)
//   uint32_t fw_version       = config.ModFW;
//   uint32_t fw_size          = Get_File_Size(mcfg.PathFW);
//   uint8_t  meta_firmware[8] = {(uint8_t) (fw_version & 0xFF),         (uint8_t) ((fw_version >> 8) & 0xFF), (uint8_t) ((fw_version >> 16) &
//   0xFF),
//                                (uint8_t) ((fw_version >> 24) & 0xFF), (uint8_t) (fw_size & 0xFF),           (uint8_t) ((fw_size >> 8) & 0xFF),
//                                (uint8_t) ((fw_size >> 16) & 0xFF),    (uint8_t) ((fw_size >> 24) & 0xFF)};

//   prepare_can_identifier("SET", "UpgStart", config.TargetID, config.DevModuleID);
//   can_print("SET", "UpgStart", meta_firmware, sizeof(meta_firmware));
//   print_iface(IFACE_CANFD_PORT, meta_data, );
//   if(time_waiting(10000, OK_UPGRADE_START_BIT) != ESP_OK) { ; };

//   /* Отправка прошивки */
//   while(true) {
//     if(time_waiting(1000, OK_UPGRADE_PROCESS_BIT) != ESP_OK) { ; };
//   }

//   /* Завершение прошивки и отправка CRC */
//   if(time_waiting(1000, OK_UPGRADE_COMPLETED_BIT) != ESP_OK) { ; };
// }
