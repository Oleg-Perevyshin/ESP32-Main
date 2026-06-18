/* components/core/ota_manager/ota_manager.c */

#include "ota_manager.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_OTA_MANAGER)

#include <cJSON.h>
#include <esp_ota_ops.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../common/common.h"
#include "../core/system_console/system_console.h"
#include "../file_storage/file_storage.h"
#include "../http_server/http_server.h"
#include "../led_status/led_status.h"
#include "../wifi_manager/wifi_manager.h"


/* ********************************************************** */
#define OTA_BUFFER_SIZE 4096

/* ********************************************************** */
/* Дескриптор задачи */
TaskHandle_t xHandle_OTA;

/* ********************************************************** */
/* Обновление прошивки файлом CONFIG_USE_DEVICE_ID-Firmware.bin из файловой системы, предварительно он должен быть загружен */
static esp_err_t upgrade_yourself_from_file_system() {
  /* Сохраняем настройки в файл */
  cJSON* basic_config_json = print_basic_config();
  if(!basic_config_json) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Create basic_config");
    return ESP_FAIL;
  }
  char* basic_config_string = cJSON_Print(basic_config_json);
  if(!basic_config_string) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Print basic_config");
    cJSON_Delete(basic_config_json);
    return ESP_FAIL;
  }
  size_t basic_config_string_length = strlen(basic_config_string);
  if(write_file(BACKUP_CONFIG_PATH, basic_config_string, basic_config_string_length) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Open json File");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed Open BIN File", NULL);
    free(basic_config_string);
    cJSON_Delete(basic_config_json);
    return ESP_FAIL;
  }
  free(basic_config_string);
  cJSON_Delete(basic_config_json);

  /* Начинаем обновление */
  const esp_partition_t* configured = esp_ota_get_boot_partition();
  const esp_partition_t* running    = esp_ota_get_running_partition();
  if(configured != running) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Configured OTA Offset 0x%08x, Running offset 0x%08x", configured->address, running->address);
    return ESP_FAIL;
  }

  const esp_partition_t* update_partition = esp_ota_get_next_update_partition(NULL);
  if(update_partition == NULL) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Failed Find Update Partition");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed Find Update Partition", NULL);
    return ESP_FAIL;
  }

  FILE* firmware_file = fopen(FIRMWARE_UPGRADE_PATH, "r");
  if(firmware_file == NULL) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Open BIN File");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed Open BIN File", NULL);
    return ESP_FAIL;
  }
  struct stat file_stat;
  if(fstat(fileno(firmware_file), &file_stat) < 0) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Get File Size");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed Size of File", NULL);
    fclose(firmware_file);
    return ESP_FAIL;
  }
  size_t file_size = file_stat.st_size;
  if(file_size == 0) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Empty File");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Empty File", NULL);
    fclose(firmware_file);
    return ESP_FAIL;
  }
  if(file_size > update_partition->size) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Firmware size %u exceeds partition size %u", file_size, update_partition->size);
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "File Too Large", NULL);
    fclose(firmware_file);
    return ESP_FAIL;
  }

  DEBUG_PRINT(LOG_INFO, "Firmware Upgrade", "Starting");
  WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Starting", NULL);

  esp_ota_handle_t well_done_handle = 0;
  if(esp_ota_begin(update_partition, file_size, &well_done_handle) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "esp_ota_begin failed");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Begin Failed", NULL);
    fclose(firmware_file);
    return ESP_FAIL;
  }

  /* Готовим временный буфер для записи кусков файла, считанных из файла firmware.bin */
  char   buf[OTA_BUFFER_SIZE] = {0};
  size_t total_written        = 0;       /* Количество записанных байт */
  int    data_read;                      /* Количество считанных байт из файла */
  int    progress_step = file_size / 10; /* Шаг для 10% обновления */
  int    next_progress = progress_step;  /* Следующая точка обновления */
  do {
    data_read = fread(buf, 1, OTA_BUFFER_SIZE, firmware_file);
    if(data_read > 0) {
      if(esp_ota_write(well_done_handle, buf, data_read) != ESP_OK) {
        DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "esp_ota_write");
        WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed", NULL);
        fclose(firmware_file);
        return ESP_FAIL;
      }
      total_written += data_read;

      /* Вычисление прогресса */
      if(total_written >= next_progress && next_progress <= file_size) {
        int progress = (total_written * 100) / file_size;
        DEBUG_PRINT(LOG_DEBUG, "Firmware Upgrade", "%d%%", progress);
        cJSON* json_progress = create_key_number_data(config.DevSN, "Progress", progress);
        if(json_progress) {
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "DataStream", "OK!", "DataStream", json_progress);
          cJSON_Delete(json_progress);
        }
        next_progress += progress_step;
      }
    }
  } while(data_read == OTA_BUFFER_SIZE);

  /* Проверяем полноту записи */
  if(total_written != file_size) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Incomplete Write: %u of %u bytes", total_written, file_size);
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Incomplete", NULL);
    esp_ota_end(well_done_handle);
    fclose(firmware_file);
    return ESP_FAIL;
  }

  if(esp_ota_end(well_done_handle) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "End Failed");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "End Failed", NULL);
    fclose(firmware_file);
    return ESP_FAIL;
  }
  fclose(firmware_file);

  /* Удаляем файл прошивки */
  if(delete_file(FIRMWARE_UPGRADE_PATH) != ESP_OK) {
    DEBUG_PRINT(LOG_WARNING, "Firmware Upgrade", "Failed Delete Firmware File");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed Delete Firmware File", NULL);
  }

  /* Обновление прошивки завершено, устанавливаем новый раздел загрузки */
  if(esp_ota_set_boot_partition(update_partition) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Failed Set Boot Partition");
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed Set Boot Partition", NULL);
    return ESP_FAIL;
  }

  return ESP_OK;
}

/* ********************************************************** */
/* Задача обновления прошики */
ota_mode_task_t flag_ota_task = OTA_IDLE_TASK;
static void     Task_OTA_Manager(void* arg) {
  static uint8_t current_mode = OTA_IDLE_TASK;
  while(1) {
    uint8_t new_flag_ota = flag_ota_task;
    if(new_flag_ota != current_mode) current_mode = new_flag_ota;
    switch(current_mode) {
      case UPGRADE_YOURSELF_FROM_FILE_SYSTEM_TASK:
        flag_ota_task = OTA_IDLE_TASK;
        if(upgrade_yourself_from_file_system() == ESP_OK) {
          DEBUG_PRINT(LOG_INFO, "Firmware Upgrade", "Upgrade From File System Done");
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Done!", NULL);
          vTaskDelay(pdMS_TO_TICKS(2500));
          restart();
        } else {
          DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Error Upgrade From File System");
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "Firmware Upgrade", "Failed", NULL);
        }
        flag_ota_task = OTA_IDLE_TASK;
        break;

      case UPGRADE_MODULE_FROM_FILE_SYSTEM_TASK:
        flag_ota_task = OTA_IDLE_TASK;
        DEBUG_PRINT(LOG_INFO, "Firmware Upgrade", "Start");
        break;

      default: flag_ota_task = OTA_IDLE_TASK; break;
    }
    /* Простой задачи */
    vTaskDelay(pdMS_TO_TICKS(250));
  }

  DEBUG_PRINT(LOG_ERROR, "OTA", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Инициализация менеджера обновлений (OTA) */
void Init_OTA_Manager(uint8_t priority, size_t task_size) {
  if(xTaskCreate(Task_OTA_Manager, "Task OTA Manager", task_size, NULL, priority, &xHandle_OTA) != pdPASS) { fatal_error("Init OTA", "Task Not Started"); }
  DEBUG_PRINT(LOG_INFO, "Init OTA", "");
}

#endif