/* components/core/update_service/update_service.c */
#include "update_service.h"

#include <esp_err.h>
#include <esp_littlefs.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <sys/stat.h>

#include "api_service.h"
#include "common.h"
#include "config_service.h"
#include "file_system.h"
#include "http_service.h"
#include "system_console.h"

/* ********************************************************** */
#define UPGRADE_TASK_STACK 8192
#define OTA_BUFFER_SIZE    4096

/* Прототипы */
static void Start_SelfUpgrade(const char* firmware_path);


/* ********************************************************** */
/* Дескриптор задачи и флаги */
static TaskHandle_t      ota_task_handle          = NULL;
static SemaphoreHandle_t ota_mutex                = NULL;
static bool              upgrade_in_progress      = false;

/* Переменная для работы с обновлением прошивки */
static FILE*    firmware_file                     = NULL;
static size_t   firmware_payload                  = 0;
static size_t   firmware_offset                   = 0;
static size_t   firmware_total_len                = 0;
static uint8_t  firmware_progress_percent         = 0;
static uint32_t firmware_frame_index              = 0;
static uint32_t firmware_er_upgrade_retry_counter = 0;

TaskHandle_t       xUpgrade                       = NULL;
EventGroupHandle_t upgrade_group;
static uint8_t     progress_5                  = 0;

static TaskHandle_t update_service_wait_handle = NULL;


typedef struct {
  iface_t     source_request; /* Интерфейс источника */
  meta_data_t meta_data;      /* Метаданные запроса */
} upgrade_task_params_t;

static void firmware_upgrade_task(void* pvParameters) {
  upgrade_task_params_t* params         = (upgrade_task_params_t*) pvParameters;
  iface_t                source_request = params->source_request;
  meta_data_t            meta_data      = params->meta_data;
  free(params);
  while(true) {
    EventBits_t bits = xEventGroupWaitBits(upgrade_group, SET_UPGRADE_PROCESS | SET_UPGRADE_COMPLETED, pdTRUE, pdFALSE, portMAX_DELAY);
    if(bits & SET_UPGRADE_PROCESS) {
      if(!firmware_file) {
        SC_LOG_E("UpgProcess", "No open firmware file");
        UpgradeError(source_request, &meta_data, NULL);
        continue;
      }
      if(firmware_offset >= firmware_total_len) {
        uint32_t calc_crc32  = get_crc32file_espidf(mcfg.PathFW);
        uint8_t  crc_buf[4]  = {(uint8_t) (calc_crc32 & 0xFF), (uint8_t) ((calc_crc32 >> 8) & 0xFF), (uint8_t) ((calc_crc32 >> 16) & 0xFF),
                                (uint8_t) ((calc_crc32 >> 24) & 0xFF)};
        JSON*    base64_json = encode_to_base64_json(crc_buf, sizeof(crc_buf));
        if(!base64_json) {
          SC_LOG_E("UpgDone", "Base64 encoding failed");
          UpgradeError(source_request, &meta_data, NULL);
          continue;
        }
        meta_data.h_code = H_SET;
        meta_data.a_code = 63;
        time_waiting_async(source_request, &meta_data, 10000, upgrade_group, OK_UPGRADE_COMPLETED, &update_service_wait_handle, "wait_upg_compl",
                           UpgradeError);
        print_iface(source_request, &meta_data, base64_json, LOG_INFO, "System", "UpgDone");
        if(base64_json) JSON_Delete(base64_json);
        break;
      }
      size_t remaining     = firmware_total_len - firmware_offset;
      size_t chunk_size    = (remaining < firmware_payload) ? remaining : firmware_payload;
      chunk_size           = (chunk_size > 256) ? 256 : chunk_size;
      uint8_t fw_data[256] = {0};
      if(chunk_size > sizeof(fw_data)) chunk_size = sizeof(fw_data);
      fseek(firmware_file, firmware_offset, SEEK_SET);
      size_t read_bytes = fread(fw_data, 1, chunk_size, firmware_file);
      if(read_bytes != chunk_size) {
        SC_LOG_E("UpgProcess", "File read error at offset %lu", firmware_offset);
        meta_data.h_code = H_ER;
        meta_data.a_code = A_DATA;
        WS_Send(&meta_data, NULL, LOG_ERROR, "System", "UpgProcess | File Read Error");
        UpgradeError(source_request, &meta_data, NULL);
        continue;
      }
      uint8_t tx_frame[260] = {0};
      tx_frame[0]           = (uint8_t) (firmware_frame_index >> 0);
      tx_frame[1]           = (uint8_t) (firmware_frame_index >> 8);
      tx_frame[2]           = (uint8_t) (firmware_frame_index >> 16);
      tx_frame[3]           = (uint8_t) (firmware_frame_index >> 24);
      memcpy(&tx_frame[4], fw_data, chunk_size);
      JSON* base64_json = encode_to_base64_json(tx_frame, 4 + chunk_size);
      if(!base64_json) {
        SC_LOG_E("UpgProcess", "Base64 encoding failed");
        meta_data.h_code = H_ER;
        meta_data.a_code = A_DATA;
        WS_Send(&meta_data, NULL, LOG_ERROR, "System", "UpgProcess | Base64 Encoding Failed");
        UpgradeError(source_request, &meta_data, NULL);
        continue;
      }
      uint8_t progress_step = ((firmware_offset * 100) / firmware_total_len / 5) * 5;
      if(progress_step != progress_5) {
        progress_5 = progress_step;
        struct tm time_info;
        if(WiFi_Get_Local_Time(&time_info) == ESP_OK) {
          char time_str[32];
          strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
          Option options[1] = {
              {.name = "Firmware Progress", .timestamp = time_str, .type = TYPE_NUMBER, .int_value = progress_step, .info = "Upgrading..."},
          };
          JSON* upload_process = JSON_CreateObject();
          create_json_data(upload_process, "ProgressFW", options, sizeof(options) / sizeof(options[0]));
          meta_data.module_sn = mcfg.DevSN;
          meta_data.h_code    = H_OK;
          meta_data.a_code    = A_DATA;
          WS_Send(&meta_data, upload_process, LOG_INFO, "WS Client", "Firmware Progress");
          if(upload_process) JSON_Delete(upload_process);
        }
      }
      meta_data.h_code = H_SET;
      meta_data.a_code = A_UPG_PROC;
      time_waiting_async(source_request, &meta_data, 10000, upgrade_group, OK_UPGRADE_PROCESS, &update_service_wait_handle, "wait_upg_proc",
                         UpgradeError);
      SC_LOG_D("UpgProcess", "Frame: %lu, Offset: %lu/%lu", firmware_frame_index, firmware_offset + chunk_size, firmware_total_len);
      print_iface(source_request, &meta_data, base64_json, LOG_INFO, "System", "UpgProcess");
      if(base64_json) JSON_Delete(base64_json);
    }
  }
  xUpgrade = NULL;
  vTaskDelete(NULL);
}

void UpgradeStart(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(!meta_data) return SC_LOG_W("UpgStart", "Invalid meta_data");
  if(meta_data->h_code == H_SET) {
    progress_5 = 0;
    JSON* root = GetRootData((const char*) data);
    if(!root) {
      print_iface(source_request, meta_data, NULL, LOG_ERROR, "System", "UpgStart | Failed Parse JSON");
      return SC_LOG_E("SET UpgStart", "Failed Parse JSON");
    }
    JSON* target_sn   = JSON_GetObjectItem(root, "ModSN");
    JSON* iface_json  = JSON_GetObjectItem(root, "ModIface");
    JSON* bus_id_json = JSON_GetObjectItem(root, "ModBusID");
    if(!JSON_IsType(target_sn, JSON_CHECK_STRING) || !JSON_IsType(iface_json, JSON_CHECK_NUMBER) || !JSON_IsType(bus_id_json, JSON_CHECK_NUMBER)) {
      JSON_Delete(root);
      print_iface(source_request, meta_data, NULL, LOG_ERROR, "System", "UpgStart | Invalid JSON fields");
      return SC_LOG_E("SET UpgStart", "Invalid JSON Fields");
    }
    if(strcmp(mcfg.DevSN, target_sn->value_str) == 0 && get_cat_dev_id_by_sn(mcfg.CatModID, sizeof(mcfg.CatModID), target_sn->value_str)) {
      snprintf(mcfg.PathFW, sizeof(mcfg.PathFW), "/storage/%s.bin", mcfg.CatModID);
      if(root) JSON_Delete(root);
      return Start_SelfUpgrade(mcfg.PathFW);
    } else if(strcmp(mcfg.ModSN, target_sn->value_str) != 0) {
      if(root) JSON_Delete(root);
      meta_data->h_code = H_ER;
      print_iface(source_request, meta_data, NULL, LOG_ERROR, "System", "UpgStart | Device ID Mismatch");
      return SC_LOG_E("UpgStart", "Device ID Mismatch");
    }
    meta_data->TrgBusID = bus_id_json->value_num;
    meta_data->RetBusID = mcfg.DevBusID;
    SC_LOG_I("UpgStart", "Module: %s, SN: %s, FW: %d, Iface: %d", mcfg.CatModID, mcfg.ModSN, mcfg.ModFW, iface_json->value_num);
    uint32_t fw_version       = mcfg.ModFW;
    uint32_t fw_size          = Get_File_Size(mcfg.PathFW);
    uint8_t  meta_data_buf[8] = {(uint8_t) (fw_version & 0xFF),         (uint8_t) ((fw_version >> 8) & 0xFF), (uint8_t) ((fw_version >> 16) & 0xFF),
                                 (uint8_t) ((fw_version >> 24) & 0xFF), (uint8_t) (fw_size & 0xFF),           (uint8_t) ((fw_size >> 8) & 0xFF),
                                 (uint8_t) ((fw_size >> 16) & 0xFF),    (uint8_t) ((fw_size >> 24) & 0xFF)};
    JSON*    base64_json      = encode_to_base64_json(meta_data_buf, sizeof(meta_data_buf));
    if(!base64_json) {
      JSON_Delete(root);
      print_iface(source_request, meta_data, NULL, LOG_ERROR, "System", "UpgStart | Base64 encoding failed");
      return SC_LOG_E("UpgStart", "Base64 encoding failed");
    }
    upgrade_task_params_t* params = calloc(1, sizeof(upgrade_task_params_t));
    if(!params) {
      JSON_Delete(root);
      print_iface(source_request, meta_data, NULL, LOG_ERROR, "System", "UpgStart | Memory allocation failed");
      return SC_LOG_E("UpgStart", "Memory allocation failed");
    }
    params->meta_data      = *meta_data;
    params->source_request = iface_json->value_num;
    if(!upgrade_group) upgrade_group = xEventGroupCreate();
    if(xTaskCreate(firmware_upgrade_task, "fw_upgrade", 8192, params, 4, &xUpgrade) != pdPASS) {
      JSON_Delete(root);
      free(params);
      print_iface(source_request, meta_data, NULL, LOG_ERROR, "System", "UpgStart | Failed Create Task");
      return SC_LOG_E("fw_upgrade", "Failed Create Task");
    }
    time_waiting_async(source_request, meta_data, 10000, upgrade_group, OK_UPGRADE_START, &update_service_wait_handle, "wait_upg_start",
                       UpgradeError);
    print_iface(iface_json->value_num, meta_data, base64_json, LOG_INFO, "System", "UpgStart");
    if(base64_json) JSON_Delete(base64_json);
    if(root) JSON_Delete(root);
  } else if(meta_data->h_code == H_OK) {
    SC_LOG_D("OK UpgStart", "");
    bit_set(upgrade_group, OK_UPGRADE_START);
    const uint8_t* chunk_size = (const uint8_t*) data;
    firmware_frame_index      = 0;
    firmware_progress_percent = 0;
    firmware_payload          = *chunk_size;
    SC_LOG_I("OK UpgStart", "ChunkSize: %d", firmware_payload);
    firmware_file = fopen(mcfg.PathFW, "r");
    if(!firmware_file) {
      SC_LOG_E("OK UpgStart", "Failed to open BIN file");
      meta_data->h_code = H_ER;
      meta_data->a_code = A_DATA;
      WS_Send(meta_data, NULL, LOG_ERROR, "System", "UpgStart | Failed Open BIN File");
      return;
    }
    fseek(firmware_file, 0, SEEK_END);
    firmware_total_len = ftell(firmware_file);
    fseek(firmware_file, 0, SEEK_SET);
    firmware_offset = 0;
    bit_set(upgrade_group, SET_UPGRADE_PROCESS);
  }
}

void UpgradeProcess(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(!meta_data) return SC_LOG_E("UpgProcess", "Invalid meta_data");
  if(meta_data->h_code == H_OK) {
    bit_set(upgrade_group, OK_UPGRADE_PROCESS);
    firmware_er_upgrade_retry_counter = 0;
    uint32_t current_frame            = *(uint32_t*) data;
    if(current_frame == firmware_frame_index) {
      firmware_frame_index++;
      firmware_offset += firmware_payload;
      uint8_t new_progress = (firmware_offset * 100) / firmware_total_len;
      if(new_progress / 10 > firmware_progress_percent / 10) {
        firmware_progress_percent = new_progress;
        SC_LOG_D("UpgradeProgress", "Progress: %d%% (%lu/%lu bytes)", new_progress, firmware_offset, firmware_total_len);
      }
    } else UpgradeError(source_request, meta_data, data);
    bit_set(upgrade_group, SET_UPGRADE_PROCESS);
  } else if(meta_data->h_code == H_ER) {
    bit_set(upgrade_group, OK_UPGRADE_PROCESS);
    uint32_t* current_frame = (uint32_t*) data;
    SC_LOG_E("UpgProcess", "Transfer Frame: %d, Expected: %d", firmware_frame_index, *current_frame);
    if(*current_frame == firmware_frame_index) {
      if(firmware_er_upgrade_retry_counter < 3) {
        firmware_er_upgrade_retry_counter++;
        bit_set(upgrade_group, SET_UPGRADE_PROCESS);
      } else UpgradeError(source_request, meta_data, data);
    } else UpgradeError(source_request, meta_data, data);
  }
}

void UpgradeCompleted(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(!meta_data) return SC_LOG_E("UpgDone", "Invalid meta_data");
  bit_set(upgrade_group, OK_UPGRADE_COMPLETED);
  if(meta_data->h_code == H_OK) SC_LOG_I("UpgDone", "Firmware upgrade completed successfully");
  else if(meta_data->h_code == H_ER) SC_LOG_E("UpgDone", "Firmware upgrade failed");
  firmware_frame_index              = 0;
  firmware_progress_percent         = 0;
  firmware_payload                  = 0;
  firmware_offset                   = 0;
  firmware_total_len                = 0;
  firmware_er_upgrade_retry_counter = 0;
  fclose(firmware_file);
  firmware_file = NULL;
  memset(mcfg.CatModID, 0, sizeof(mcfg.CatModID));
  memset(mcfg.ModSN, 0, sizeof(mcfg.ModSN));
  mcfg.ModFW = 1;
  if(xUpgrade != NULL) {
    eTaskState state = eTaskGetState(xUpgrade);
    if(state != eDeleted && state != eInvalid) { vTaskDelete(xUpgrade); }
    xUpgrade = NULL;
  }
  JSON* response = JSON_CreateObject();
  if(!response) return;
  JSON* fs_info = Delete_File(mcfg.PathFW, true);
  if(fs_info) JSON_AddItemToObject(response, "CFG.FSInfo", fs_info);
  struct tm time_info;
  if(WiFi_Get_Local_Time(&time_info) == ESP_OK) {
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
    Option options[1] = {
        {.name = "Firmware Progress", .timestamp = time_str, .type = TYPE_NUMBER, .int_value = 0, .info = ""},
    };
    create_json_data(response, "ProgressFW", options, sizeof(options) / sizeof(options[0]));
  }
  meta_data_t meta_data_upgr_prcs = {.module_sn = meta_data->module_sn, .h_code = meta_data->h_code, .a_code = A_DATA};
  WS_Send(&meta_data_upgr_prcs, response, LOG_INFO, "System", "UpgProcess");
  if(response) JSON_Delete(response);
}

void UpgradeError(iface_t source_request, meta_data_t* meta_data, void* data) {
  SC_LOG_E("UpgErr", "Firmware upgrade error occurred");
  cancel_wait_task(&update_service_wait_handle);
  firmware_frame_index              = 0;
  firmware_progress_percent         = 0;
  firmware_payload                  = 0;
  firmware_offset                   = 0;
  firmware_total_len                = 0;
  firmware_er_upgrade_retry_counter = 0;
  fclose(firmware_file);
  firmware_file = NULL;
  memset(mcfg.CatModID, 0, sizeof(mcfg.CatModID));
  memset(mcfg.ModSN, 0, sizeof(mcfg.ModSN));
  mcfg.ModFW = 1;
  if(xUpgrade != NULL) {
    eTaskState state = eTaskGetState(xUpgrade);
    if(state != eDeleted && state != eInvalid) { vTaskDelete(xUpgrade); }
    xUpgrade = NULL;
  }
  JSON* response = JSON_CreateObject();
  if(!response) return;
  JSON* fs_info = Delete_File(mcfg.PathFW, true);
  if(fs_info) JSON_AddItemToObject(response, "CFG.FSInfo", fs_info);
  struct tm time_info;
  if(WiFi_Get_Local_Time(&time_info) == ESP_OK) {
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%H:%M | %d/%m/%y", &time_info);
    Option options[1] = {
        {.name = "Firmware Progress", .timestamp = time_str, .type = TYPE_NUMBER, .int_value = 0, .info = ""},
    };
    create_json_data(response, "ProgressFW", options, sizeof(options) / sizeof(options[0]));
  }
  meta_data_t meta_data_upgr_prcs = {.module_sn = meta_data->module_sn, .h_code = H_OK, .a_code = A_DATA};
  WS_Send(&meta_data_upgr_prcs, response, LOG_INFO, "System", "UpgProcess");
  if(response) JSON_Delete(response);
}

/* ********************************************************** */
/* ********************************************************** */
/* Задача обновления прошивки */
static void upgrade_task(void* arg) {
  char*                  firmware_path    = (char*) arg;
  esp_ota_handle_t       ota_handle       = 0;
  const esp_partition_t* update_partition = NULL;
  FILE*                  firmware_file    = NULL;
  size_t                 file_size        = 0;
  bool                   success          = false;
  if(!firmware_path) {
    SC_LOG_E("Firmware Upgrade", "Invalid Firmware Path");
    goto cleanup;
  }

  /* Получаем раздел для обновления */
  update_partition = esp_ota_get_next_update_partition(NULL);
  if(update_partition == NULL) {
    SC_LOG_E("Firmware Upgrade", "No Update Partition Found");
    goto cleanup;
  }

  /* Открываем файл прошивки */
  firmware_file = fopen(firmware_path, "rb");
  if(firmware_file == NULL) {
    SC_LOG_E("Firmware Upgrade", "Cannot Open Firmware File");
    goto cleanup;
  }

  /* Получаем размер файла */
  struct stat file_stat;
  if(fstat(fileno(firmware_file), &file_stat) < 0) {
    SC_LOG_E("Firmware Upgrade", "Cannot Get File Size");
    goto cleanup;
  }
  file_size = file_stat.st_size;

  if(file_size == 0 || file_size > update_partition->size) {
    SC_LOG_E("Firmware Upgrade", "Invalid File Size: %u (max: %u)", file_size, update_partition->size);
    goto cleanup;
  }

  /* Начинаем OTA */
  if(esp_ota_begin(update_partition, file_size, &ota_handle) != ESP_OK) {
    SC_LOG_E("Firmware Upgrade", "esp_ota_begin Failed");
    goto cleanup;
  }

  /* Пишем прошивку */
  uint8_t buffer[OTA_BUFFER_SIZE];
  size_t  total_written = 0;
  size_t  bytes_read;
  uint8_t last_logged = 0;
  while((bytes_read = fread(buffer, 1, OTA_BUFFER_SIZE, firmware_file)) > 0) {
    if(esp_ota_write(ota_handle, buffer, bytes_read) != ESP_OK) {
      SC_LOG_E("Firmware Upgrade", "esp_ota_write Failed At %u Bytes", total_written);
      goto cleanup;
    }
    total_written += bytes_read;

    /* Логирование прогресса */
    uint8_t percent = (uint8_t) ((total_written * 100) / file_size);
    if((percent % 20 == 0) && (percent != last_logged) && (percent > 0)) {
      SC_LOG_I("Firmware Upgrade", "Progress: %d%%", percent);
      last_logged       = percent;

      JSON* module_list = GetModuleList(ALL_MODULES, "CFG.ModList", percent);
      if(module_list) {
        meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
        WS_Send(&meta_data, module_list, LOG_INFO, "Firmware Upgrade", "...");
        JSON_Delete(module_list);
      } else SC_LOG_E("Firmware Upgrade", "Create module_list");
    }
  }

  /* Проверяем целостность и финализация обновление */
  if(total_written != file_size) {
    SC_LOG_E("Firmware Upgrade", "Incomplete Write: %u Of %u Bytes", total_written, file_size);
    goto cleanup;
  }
  if(esp_ota_end(ota_handle) != ESP_OK) {
    SC_LOG_E("Firmware Upgrade", "esp_ota_end Failed");
    goto cleanup;
  }
  ota_handle = 0;
  if(esp_ota_set_boot_partition(update_partition) != ESP_OK) {
    SC_LOG_E("Firmware Upgrade", "Failed Set Boot Partition");
    goto cleanup;
  }
  success = true;

cleanup:
  if(firmware_file) fclose(firmware_file);
  if(ota_handle != 0) esp_ota_end(ota_handle);
  Delete_File(firmware_path, false);
  free(firmware_path);
  if(ota_mutex) {
    xSemaphoreTake(ota_mutex, portMAX_DELAY);
    upgrade_in_progress = false;
    ota_task_handle     = NULL;
    xSemaphoreGive(ota_mutex);
  }
  if(success) {
    SC_LOG_I("Firmware Upgrade", "Upgrade Successful, Rebooting...");
    vTaskDelay(pdMS_TO_TICKS(2000));
    Restart_Device();
  }
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Запуск обновления прошивки */
static void Start_SelfUpgrade(const char* firmware_path) {
  if(ota_mutex == NULL) return SC_LOG_W("Self Upgrade", "Mutex Not Init");
  if(xSemaphoreTake(ota_mutex, pdMS_TO_TICKS(100)) != pdTRUE) return SC_LOG_W("Self Upgrade", "Failed Take Mutex");
  if(upgrade_in_progress) {
    xSemaphoreGive(ota_mutex);
    return SC_LOG_W("Self Upgrade", "Upgrade Already In Progress");
  }
  struct stat st;
  if(stat(firmware_path, &st) != 0 || st.st_size == 0) {
    xSemaphoreGive(ota_mutex);
    return SC_LOG_W("Self Upgrade", "Firmware File Not Found");
  }
  char* path = strdup(firmware_path);
  if(!path) {
    xSemaphoreGive(ota_mutex);
    SC_LOG_W("Self Upgrade", "Failed to allocate memory for path");
    return;
  }
  if(xTaskCreate(upgrade_task, "FW_Upgrade", 8192, (void*) path, 5, &ota_task_handle) != pdPASS) {
    xSemaphoreGive(ota_mutex);
    return SC_LOG_W("Self Upgrade", "Failed Create Task");
  }
  upgrade_in_progress = true;
  xSemaphoreGive(ota_mutex);
  SC_LOG_I("Self Upgrade", "Started");
}

/* ********************************************************** */
/* Инициализация сервиса обновлений */
void Init_Update_Service(void) {
  ota_mutex = xSemaphoreCreateMutex();
  if(ota_mutex == NULL) Fatal_Error("Init Update Service", "Failed to create mutex");
  upgrade_in_progress = false;
  ota_task_handle     = NULL;
  SC_LOG_I("Init Update Service", "");
}



/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
// /* Сохраняем настройки */
// JSON* config_json = Get_Dev_Config(NULL);
// if(config_json == NULL) goto cleanup;
// char* config_json_str = JSON_Print(config_json);
// JSON_Delete(config_json);
// if(!config_json_str) {
//   SC_LOG_E("Firmware Upgrade", "Print basic_config Failed");
//   goto cleanup;
// }
// size_t config_str_len = strlen(config_json_str);
// JSON* upgrade        = Write_File(BACKUP_CONFIG_PATH, config_json_str, config_str_len);
// if(upgrade == NULL) {
//   SC_LOG_E("Firmware Upgrade", "Backup Config Failed");
//   free((void*) config_json_str);
//   goto cleanup;
// }
// JSON_Delete(upgrade);
// free((void*) config_json_str);