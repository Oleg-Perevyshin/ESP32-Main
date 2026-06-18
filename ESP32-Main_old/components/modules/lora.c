/* components/lora/lora.c */
#include "lora.h"

#if defined(CONFIG_USE_LORA)

#include <cJSON.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <stdio.h>

#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../file_storage/file_storage.h"
#include "lora_lib.h"
/* https://github.com/nopnop2002/esp-idf-sx126x */
/* https://www.semtech.com/products/wireless-rf/lora-connect/sx1262 */


#define PIN_LORA_MISO    6   // Пин SPI MISO
#define PIN_LORA_MOSI    7   // Пин SPI MOSI
#define PIN_LORA_SCLK    10  // Пин SPI тактирования
#define PIN_LORA_NSS     8   // Пин SPI выбора чипа
#define PIN_LORA_RESET   5   // Пин Сброса
#define PIN_LORA_BUSY    4   // Пин SPI занятости
#define PIN_LORA_DIO_1   3   // Пин DIO_1

#define MAX_VALUE_LENGTH 128

/* ********************************************************** */
/* Счетсик пакетов на поиск устройств */
static uint8_t query_counter              = 0;

/* Флаг работы подрежима обновления прошивки модуля LoRa */
uint8_t flag_lora_update                  = 0;

/* Переменная для работы с обновлением прошивки */
static FILE*    firmware_file             = NULL;
static size_t   firmware_payload          = 0;
static size_t   firmware_offset           = 0;
static size_t   firmware_total_len        = 0;
static uint8_t  firmware_progress_percent = 0;
static uint32_t firmware_frame_index      = 0;


void ParserLoRaGET(uint8_t module_id, const char* argument, const char* value) {
  if(strcmp(argument, "ModuleInfo") == 0) {
    print_to_source(module_id, LORA_PORT, "GET", "ModuleInfo", "%b", NULL, 0);
  }

  else if(strcmp(argument, "ModuleConfig") == 0) {
    print_to_source(module_id, LORA_PORT, "GET", "ModuleConfig", "%b", NULL, 0);
  }
}


void ParserLoRaSET(uint8_t module_id, const char* argument, const char* value) {
  cJSON* root = cJSON_Parse(value);
  if(root == NULL) {
    DEBUG_PRINT(LOG_ERROR, "ParserLoRaSET", "JSON Parse");
    return;
  }

  /* Перезагрузить удаленный модуль LoRa */
  if(strcmp(argument, "Restart") == 0) {
    print_to_source(module_id, LORA_PORT, "SET", "Restart", "%b", NULL, 0);
    goto cleanup;
  }

  /* Сбросить настройки по умолчанию на удаленном модуле LoRa */
  else if(strcmp(argument, "DefaultConfig") == 0) {
    print_to_source(module_id, LORA_PORT, "SET", "DefaultConfig", "%b", NULL, 0);
    goto cleanup;
  }

  /* Удалить модуль из списка модулей */
  if(strcmp(argument, "DeleteModule") == 0) {
    cJSON* module_sn = cJSON_GetObjectItem(root, "ModuleSN");
    if(module_sn && cJSON_IsString(module_sn) && strcmp(module_sn->valuestring, config.DevSN) != 0) { remove_module_from_list(module_sn->valuestring, 0xFF); }
    cJSON* module_list_array = get_module_list_with_port(LORA_MODULE, true);
    if(module_list_array == NULL) return;
    char* module_list = cJSON_PrintUnformatted(module_list_array);
    if(module_list) {
      print_to_source(module_id, WEBSOCKET, "OK!", "ModuleList", module_list);
      free(module_list);
    }
    goto cleanup;
  }

  /* Получили настройки модуля, готовим пакет и отправляем в LoRa */
  else if(strcmp(argument, "ModuleConfig") == 0) {
    cJSON* lora_rem_devID            = cJSON_GetObjectItem(root, "ModuleID");
    cJSON* lora_rem_name             = cJSON_GetObjectItem(root, "ModuleName");
    cJSON* lora_rem_mode             = cJSON_GetObjectItem(root, "ModuleMode");
    cJSON* lora_rem_si               = cJSON_GetObjectItem(root, "ModuleSI");
    cJSON* lora_rem_ti               = cJSON_GetObjectItem(root, "ModuleTI");
    cJSON* lora_rem_mt               = cJSON_GetObjectItem(root, "ModuleMT");
    cJSON* lora_rem_frq              = cJSON_GetObjectItem(root, "ModuleFRQ");
    cJSON* lora_rem_txp              = cJSON_GetObjectItem(root, "ModuleTxP");
    cJSON* lora_rem_bw               = cJSON_GetObjectItem(root, "ModuleBW");
    cJSON* lora_rem_sf               = cJSON_GetObjectItem(root, "ModuleSF");

    /* Заполняем структуру */
    lora_module_config_save_t config = {0};
    if(lora_rem_devID && cJSON_IsNumber(lora_rem_devID)) config.ModuleBusID = (uint8_t) lora_rem_devID->valueint;
    if(lora_rem_name && cJSON_IsString(lora_rem_name)) strncpy(config.ModuleName, lora_rem_name->valuestring, sizeof(config.ModuleName) - 1);
    if(lora_rem_mode && cJSON_IsNumber(lora_rem_mode)) config.ModuleMode = (uint8_t) lora_rem_mode->valueint;
    if(lora_rem_si && cJSON_IsNumber(lora_rem_si)) config.SingleInterval = (uint8_t) lora_rem_si->valueint;
    if(lora_rem_ti && cJSON_IsNumber(lora_rem_ti)) config.TelemetryInterval = (uint8_t) lora_rem_ti->valueint;
    if(lora_rem_mt && cJSON_IsNumber(lora_rem_mt)) config.MagneticThreshold = (uint16_t) lora_rem_mt->valueint;
    if(lora_rem_frq && cJSON_IsNumber(lora_rem_frq)) config.Frequency = (uint16_t) lora_rem_frq->valueint;
    if(lora_rem_txp && cJSON_IsNumber(lora_rem_txp)) config.TxPower = (uint8_t) lora_rem_txp->valueint;
    if(lora_rem_bw && cJSON_IsNumber(lora_rem_bw)) config.Bandwidth = (uint8_t) lora_rem_bw->valueint;
    if(lora_rem_sf && cJSON_IsNumber(lora_rem_sf)) config.SpreadingFactor = (uint8_t) lora_rem_sf->valueint;
    uint8_t data[128] = {0};
    size_t  data_len  = sizeof(config);
    if(sizeof(config) <= sizeof(data)) {
      memcpy(data, &config, data_len);
      print_to_source(module_id, LORA_PORT, "SET", "ModuleConfig", "%b", data, data_len);
    } else {
      DEBUG_PRINT(LOG_ERROR, "LoRa Tx", "Config ModuleConfig too Large");
    }
    goto cleanup;
  }

  /* Изменить режим работы удаленного модуля LoRa */
  else if(strcmp(argument, "ModuleMode") == 0) {
    cJSON* dev_mode = cJSON_GetObjectItem(root, "ModuleMode");
    if(dev_mode && cJSON_IsNumber(dev_mode)) {
      uint8_t data     = dev_mode->valueint;
      size_t  data_len = sizeof(data);
      print_to_source(module_id, LORA_PORT, "SET", "ModuleMode", "%b", &data, data_len);
    }
    goto cleanup;
  }

  /* Запуск обновления прошивки удаленного модуля LoRa */
  else if(strcmp(argument, "UpgradeDevice") == 0) {
    cJSON* dev_id = cJSON_GetObjectItem(root, "DevID");
    cJSON* ver_fw = cJSON_GetObjectItem(root, "VerFW");
    if(dev_id && cJSON_IsString(dev_id) && strlen(dev_id->valuestring) > 0) set_value_to_store("NewDevID", dev_id->valuestring, NVS_TYPE_STR);
    if(ver_fw && cJSON_IsNumber(ver_fw)) set_value_to_store("NewDevFW", ver_fw->valueint, NVS_TYPE_U32);
    target_upgrade_firmware = UPDATE_LORA;
    config.LoRaMode         = LORA_UPDATE_MODE_TASK;
    flag_nvs_task           = NVS_SAVE_CONFIG_TASK;
    flag_http_client_task   = HTTP_CLIENT_GET_META_DATA_TASK;
    print_to_source(module_id, LORA_PORT, "SET", "ModuleMode", "%b", &config.LoRaMode, sizeof(config.LoRaMode));
    goto cleanup;
  }

cleanup:
  /* Освобождение ресурсов */
  cJSON_Delete(root);
}

/* ********************************************************** */
/* Формирование и отправка пакета LoRa */
void lora_print(uint8_t module_id, const char* header, const char* argument, const uint8_t* data, size_t data_len) {
  if(header == NULL || argument == NULL) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Tx", "Invalid Input Data");
    return;
  }
  if(data_len > MAX_VALUE_LENGTH) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Tx", "Long Value");
    return;
  }
  lora_packet_t packet = {0};
  packet.TargetID      = module_id;
  packet.ReturnID      = config.DevModuleID;
  packet.HeaderCode    = get_code_by_string(header, header_map, HEADER_MAP_SIZE);
  packet.ArgumentCode  = get_code_by_string(argument, argument_map, ARGUMENT_MAP_SIZE);
  packet.DataLen       = data_len;
  if(data_len > 0 && data != NULL) memcpy(packet.Data, data, data_len);

  uint8_t* crc_data = malloc(6 + data_len);
  if(crc_data == NULL) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Tx", "CRC malloc failed");
    return;
  }
  crc_data[0] = packet.TargetID;
  crc_data[1] = packet.ReturnID;
  crc_data[2] = packet.HeaderCode;
  crc_data[3] = packet.ArgumentCode & 0xFF;
  crc_data[4] = (packet.ArgumentCode >> 8) & 0xFF;
  crc_data[5] = packet.DataLen;
  if(data_len > 0) memcpy(&crc_data[6], packet.Data, data_len);
  packet.CRC = get_crc_8(crc_data, 6 + data_len, false);
  free(crc_data);

  size_t   tx_len = 1 + 1 + 1 + 2 + 1 + data_len + 1;
  uint8_t* tx_buf = malloc(tx_len);
  if(tx_buf == NULL) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Tx", "TX malloc failed");
    return;
  }
  size_t offset    = 0;
  tx_buf[offset++] = packet.TargetID;
  tx_buf[offset++] = packet.ReturnID;
  tx_buf[offset++] = packet.HeaderCode;
  tx_buf[offset++] = packet.ArgumentCode & 0xFF;
  tx_buf[offset++] = (packet.ArgumentCode >> 8) & 0xFF;
  tx_buf[offset++] = packet.DataLen;
  if(data_len > 0) {
    memcpy(&tx_buf[offset], packet.Data, data_len);
    offset += data_len;
  }
  tx_buf[offset++] = packet.CRC;
  if(!LoRaSend(tx_buf, offset, SX126x_TXMODE_SYNC)) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Tx", "Send Failed");
    free(tx_buf);
    return;
  }

  DEBUG_PRINT(LOG_DEBUG, "⬆️ LoRa", "%s %s | Len: %d", header, argument, data_len);
  // hexdump("⬆️ LoRa", tx_buf, offset);
  free(tx_buf);
}


/* ********************************************************** */
/* Получение пакета LoRa */
void lora_rx() {
  uint8_t rx_buf[256];
  uint8_t rx_len = LoRaReceive(rx_buf, sizeof(rx_buf));
  if(rx_len < 7) return;

  /* Парсим пакет */
  lora_packet_t packet = {0};
  packet.TargetID      = rx_buf[0];
  packet.ReturnID      = rx_buf[1];
  packet.HeaderCode    = rx_buf[2];
  packet.ArgumentCode  = (rx_buf[3]) | (rx_buf[4] << 8);
  packet.DataLen       = rx_buf[5];

  // hexdump("⬇️ LoRa", rx_buf, rx_len);

  /* Проверяем длину данных */
  if(packet.DataLen > 0 && (7 + packet.DataLen) <= rx_len) memcpy(packet.Data, &rx_buf[6], packet.DataLen);
  packet.CRC = rx_buf[6 + packet.DataLen];

  /* Проверяем ID */
  if(packet.TargetID != config.DevModuleID && packet.TargetID != 0xFF) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "TargetID");
    goto cleanup;
  }

  /* Проверяем CRC */
  uint8_t crc_data[256];
  memcpy(crc_data, rx_buf, rx_len - 1);
  uint8_t calculated_crc = get_crc_8(crc_data, rx_len - 1, false);

  if(calculated_crc != packet.CRC) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "CRC Not Match");
    goto cleanup;
  }

  int8_t rssi, snr;
  GetPacketStatus(&rssi, &snr);
  const char* header   = get_string_by_code(packet.HeaderCode, header_map, HEADER_MAP_SIZE);
  const char* argument = get_string_by_code(packet.ArgumentCode, argument_map, ARGUMENT_MAP_SIZE);
  if(header == NULL || argument == NULL || strlen(header) == 0 || strlen(argument) == 0) {
    DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "Header or Argument");
    goto cleanup;
  }

  DEBUG_PRINT(LOG_DEBUG, "⬇️ LoRa", "%s %s | RSSI: %d", header, argument, rssi);
  // hexdump("⬇️ LoRa", rx_buf, rx_len);

  /* Ответ на запрос SET ModuleCapture / GET ModuleInfo, краткая информация о модуле (ModuleBusID, ModuleSN, ModuleName, ModuleFW) */
  if(strcmp(header, "OK!") == 0 && (strcmp(argument, "ModuleCapture") == 0 || strcmp(argument, "ModuleInfo") == 0) &&
     packet.DataLen == sizeof(module_capture_info_t)) {
    query_counter                        = 61;
    module_capture_info_t* module_config = (module_capture_info_t*) packet.Data;
    add_module_to_list(LORA_MODULE, module_config->ModuleBusID, module_config->ModuleSN, module_config->ModuleName, module_config->ModuleFW);

    cJSON* module_list_array = get_module_list_with_port(LORA_MODULE, true);
    if(module_list_array == NULL) return;
    char* module_list = cJSON_PrintUnformatted(module_list_array);
    if(module_list) {
      print_to_source(config.DevModuleID, WEBSOCKET, "OK!", "ModuleList", module_list);
      free(module_list);
    }
  }

  /* Получили режим работы удаленного модуля */
  else if(strcmp(header, "OK!") == 0 && strcmp(argument, "ModuleMode") == 0 && packet.DataLen == sizeof(lora_module_mode_t)) {
    lora_module_mode_t* module_mode = (lora_module_mode_t*) packet.Data;
    cJSON*              json_obj    = cJSON_CreateObject();
    if(json_obj == NULL) {
      DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "Failed to Create JSON Object");
      goto cleanup;
    }
    cJSON_AddNumberToObject(json_obj, "DevMode", config.LoRaMode);
    cJSON_AddNumberToObject(json_obj, "ModuleMode", module_mode->ModuleMode);
    cJSON_AddNumberToObject(json_obj, "LoRaRSSI", rssi);
    WEBSOCKET_PRINT(packet.ReturnID, WEBSOCKET, "OK!", "Data", "LoRa", "Got Module Mode", json_obj);
  }

  /* Получили ответ с настройками модуля */
  else if(strcmp(header, "OK!") == 0 && strcmp(argument, "ModuleConfig") == 0 && packet.DataLen == sizeof(lora_module_config_t)) {
    cJSON* json_obj = cJSON_CreateObject();
    if(json_obj == NULL) {
      DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "Failed to Create JSON Object");
      goto cleanup;
    }
    lora_module_config_t* module_config = (lora_module_config_t*) packet.Data;
    add_module_to_list(LORA_MODULE, module_config->ModuleBusID, module_config->ModuleSN, module_config->ModuleName, module_config->ModuleFW);
    cJSON_AddNumberToObject(json_obj, "TargetID", packet.TargetID);
    cJSON_AddNumberToObject(json_obj, "DevModuleID", packet.ReturnID);
    cJSON_AddNumberToObject(json_obj, "ModuleID", module_config->ModuleBusID);
    cJSON_AddStringToObject(json_obj, "ModuleSN", module_config->ModuleSN);
    cJSON_AddStringToObject(json_obj, "ModuleName", module_config->ModuleName);
    cJSON_AddNumberToObject(json_obj, "VerFW", module_config->ModuleFW);
    cJSON_AddNumberToObject(json_obj, "ModuleMode", module_config->ModuleMode);
    cJSON_AddNumberToObject(json_obj, "ModuleSI", module_config->SingleInterval);
    cJSON_AddNumberToObject(json_obj, "ModuleTI", module_config->TelemetryInterval);
    cJSON_AddNumberToObject(json_obj, "ModuleMT", module_config->MagneticThreshold);
    cJSON_AddNumberToObject(json_obj, "ModuleFRQ", module_config->Frequency);
    cJSON_AddNumberToObject(json_obj, "ModuleTxP", module_config->TxPower);
    cJSON_AddNumberToObject(json_obj, "ModuleBW", module_config->Bandwidth);
    cJSON_AddNumberToObject(json_obj, "ModuleSF", module_config->SpreadingFactor);
    cJSON_AddNumberToObject(json_obj, "LoRaRSSI", rssi);
    char* json_string = cJSON_PrintUnformatted(json_obj);
    cJSON_Delete(json_obj);
    if(!json_string) {
      DEBUG_PRINT(LOG_ERROR, "ModuleConfig", "Not Available");
      goto cleanup;
    }
    print_to_source(module_config->ModuleBusID, WEBSOCKET, "OK!", "ModuleConfig", json_string);
    free(json_string);
  }

  /* Получили ответ что подготовительные работы на модуле завершены (в данном случае стирание памяти) */
  else if(strcmp(header, "OK!") == 0 && strcmp(argument, "UpdateStart") == 0 && packet.DataLen == sizeof(lora_module_update_preparation_t)) {
    firmware_frame_index                                 = 0;
    firmware_progress_percent                            = 0;
    lora_module_update_preparation_t* preparation_config = (lora_module_update_preparation_t*) packet.Data;
    char*                             json_progress      = create_key_number_data(config.DevSN, "Progress", 0);
    print_to_source(config.ModuleID, WEBSOCKET, "OK!", "DataStream", json_progress);
    free(json_progress);
    firmware_file = fopen(FIRMWARE_UPGRADE_PATH, "r");
    if(firmware_file == NULL) {
      DEBUG_PRINT(LOG_ERROR, "LoRa Firmware Upgrade", "Open BIN File");
      WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "LoRa", "Failed Open BIN File", NULL);
      goto cleanup;
    } else {
      fseek(firmware_file, 0, SEEK_END);
      firmware_total_len = ftell(firmware_file);
      fseek(firmware_file, 0, SEEK_SET);
      firmware_offset  = 0;
      firmware_payload = preparation_config->PayloadSize;
      flag_lora_update = 2;
    }
  }

  /* Получили ответ что фрагмент прошивки успешно обработан */
  else if(strcmp(header, "OK!") == 0 && strcmp(argument, "UpdateProcess") == 0) {
    lora_module_current_frame_t* current_frame = (lora_module_current_frame_t*) packet.Data;
    if(current_frame->FrameIndex == firmware_frame_index) {
      firmware_frame_index++;
      flag_lora_update = 2;
    }
    firmware_offset += firmware_payload;
    uint8_t progress = (firmware_offset * 100) / firmware_total_len;
    if(progress > firmware_progress_percent) {
      firmware_progress_percent = progress;
      cJSON* json_obj           = cJSON_CreateObject();
      if(json_obj == NULL) {
        DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "Failed to Create JSON Object");
        goto cleanup;
      }
      cJSON_AddNumberToObject(json_obj, "Progress", progress);
      cJSON_AddNumberToObject(json_obj, "LoRaRSSI", rssi);
      char* json_progress = create_key_number_data(config.DevSN, "Progress", progress);
      print_to_source(config.ModuleID, WEBSOCKET, "OK!", "DataStream", json_progress);
      free(json_progress);
    }
  }

  /* Получили ответ что фрагмент прошивки обработан с ошибкой, переотправляем кадр */
  else if(strcmp(header, "ER!") == 0 && strcmp(argument, "UpdateProcess") == 0) {
    lora_module_current_frame_t* current_frame = (lora_module_current_frame_t*) packet.Data;
    if(current_frame->FrameIndex == firmware_frame_index) flag_lora_update = 2;
  }

  /* Получили ответ что прошивка завершена успешно */
  else if(strcmp(header, "OK!") == 0 && strcmp(argument, "UpdateCompleted") == 0) {
    flag_lora_update          = 0;
    firmware_frame_index      = 0;
    firmware_progress_percent = 0;
    firmware_payload          = 0;
    firmware_offset           = 0;
    firmware_total_len        = 0;
    fclose(firmware_file);
    firmware_file = NULL;
    delete_file(FIRMWARE_UPGRADE_PATH);
    config.LoRaMode     = LORA_NORMAL_MODE_TASK;
    char* json_progress = create_key_number_data(config.DevSN, "Progress", 0);
    print_to_source(config.ModuleID, WEBSOCKET, "OK!", "DataStream", json_progress);
    free(json_progress);
    DEBUG_PRINT(LOG_INFO, "LoRa Firmware Upgrade", "");
  }

  /* Получили ответ что произошла ошибка во время обновления */
  else if(strcmp(header, "ER!") == 0 &&
          (strcmp(argument, "UpdateStart") == 0 || strcmp(argument, "UpdateCompleted") == 0 || strcmp(argument, "UpdateError") == 0)) {
    flag_lora_update          = 0;
    firmware_frame_index      = 0;
    firmware_progress_percent = 0;
    firmware_payload          = 0;
    firmware_offset           = 0;
    firmware_total_len        = 0;
    fclose(firmware_file);
    firmware_file = NULL;
    delete_file(FIRMWARE_UPGRADE_PATH);
    config.LoRaMode     = LORA_NORMAL_MODE_TASK;
    char* json_progress = create_key_number_data(config.DevSN, "Progress", 0);
    print_to_source(config.ModuleID, WEBSOCKET, "OK!", "DataStream", json_progress);
    free(json_progress);
    DEBUG_PRINT(LOG_ERROR, "LoRa Firmware Upgrade", "");
  }

  /* Получили данные телеметрии (напряжение батареи и температура) */
  else if(strcmp(header, "SET") == 0 && strcmp(argument, "ModuleTelemetry") == 0 && packet.DataLen == sizeof(lora_module_telemetry_t)) {
    cJSON* json_obj = cJSON_CreateObject();
    if(json_obj == NULL) {
      DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "Failed to Create JSON Object");
      goto cleanup;
    }
    lora_module_telemetry_t* module_telemetry = (lora_module_telemetry_t*) packet.Data;
    cJSON_AddNumberToObject(json_obj, "ModuleBV", module_telemetry->BatteryVoltage);
    cJSON_AddNumberToObject(json_obj, "ModuleTemp", module_telemetry->Temperature);
    cJSON_AddNumberToObject(json_obj, "LoRaRSSI", rssi);
    WEBSOCKET_PRINT(packet.ReturnID, WEBSOCKET, "OK!", "Data", "LoRa", "Got Telemetry", json_obj);
  }

  /* Получили данные в потоке (уровень магнитного поля) */
  else if(strcmp(header, "SET") == 0 && strcmp(argument, "ModuleSrteam-1") == 0 && packet.DataLen == sizeof(lora_module_stream_t)) {
    cJSON* json_obj = cJSON_CreateObject();
    if(json_obj == NULL) {
      DEBUG_PRINT(LOG_ERROR, "LoRa Rx", "Failed to Create JSON Object");
      goto cleanup;
    }
    config.LoRaR1                       = 2;
    lora_module_stream_t* module_stream = (lora_module_stream_t*) packet.Data;
    cJSON_AddNumberToObject(json_obj, "ModuleMF", module_stream->MagneticField);
    cJSON_AddNumberToObject(json_obj, "LoRaRSSI", rssi);
    WEBSOCKET_PRINT(packet.ReturnID, WEBSOCKET, "OK!", "Data", "LoRa", "Got Magnetic Value", json_obj);
  }

cleanup:
  /* Освобождение ресурсов */
  memset(rx_buf, 0, sizeof(rx_buf));
}

/* ********************************************************** */
/* Менеджер задач LoRa */
static void Task_LoRa_Manager(void* pvParameters) {
  /* Максимальный размер полезных данных для SX1261/62/68 - 255 байт */
  while(1) {
    switch(config.LoRaMode) {
      case LORA_DISABLED_MODE_TASK: {
        break;
      }

      case LORA_NORMAL_MODE_TASK: {
        lora_rx();
        break;
      }

      case LORA_SERVICE_MODE_TASK: {
        lora_rx();
        break;
      }

      case LORA_UPDATE_MODE_TASK: {
        lora_rx();
        if(flag_lora_update == 1) {
          flag_lora_update = 0;
          print_to_source(config.ModuleID, LORA_PORT, "SET", "UpdateStart", "%b", NULL, 0);
        }
        if(flag_lora_update == 2 && firmware_file != NULL) {
          flag_lora_update = 0;
          if(firmware_offset >= firmware_total_len) {
            uint32_t calc_crc32 = get_crc_32(FIRMWARE_UPGRADE_PATH);
            uint8_t  crc_buf[4] = {(uint8_t) (calc_crc32 & 0xFF), (uint8_t) ((calc_crc32 >> 8) & 0xFF), (uint8_t) ((calc_crc32 >> 16) & 0xFF),
                                   (uint8_t) ((calc_crc32 >> 24) & 0xFF)};
            print_to_source(config.ModuleID, LORA_PORT, "SET", "UpdateCompleted", "%b", crc_buf, sizeof(crc_buf));
            fclose(firmware_file);
            firmware_file             = NULL;
            firmware_progress_percent = 0;
            config.LoRaMode           = LORA_NORMAL_MODE_TASK;
            break;
          }
          uint8_t fw_data[256] = {0};
          size_t  remaining    = firmware_total_len - firmware_offset;
          size_t  chunk_size   = (remaining >= firmware_payload) ? firmware_payload : remaining;
          if(chunk_size > sizeof(fw_data)) chunk_size = sizeof(fw_data);
          fseek(firmware_file, firmware_offset, SEEK_SET);
          size_t read_bytes = fread(fw_data, 1, chunk_size, firmware_file);
          if(read_bytes == chunk_size) {
            uint8_t tx_frame[260] = {0};
            tx_frame[0]           = (firmware_frame_index >> 0) & 0xFF;
            tx_frame[1]           = (firmware_frame_index >> 8) & 0xFF;
            tx_frame[2]           = (firmware_frame_index >> 16) & 0xFF;
            tx_frame[3]           = (firmware_frame_index >> 24) & 0xFF;
            memcpy(&tx_frame[4], fw_data, chunk_size);
            print_to_source(config.ModuleID, LORA_PORT, "SET", "UpdateProcess", "%b", tx_frame, chunk_size + 4);
          } else {
            DEBUG_PRINT(LOG_ERROR, "Firmware Upgrade", "Read Error");
            fclose(firmware_file);
            firmware_file   = NULL;
            config.LoRaMode = LORA_NORMAL_MODE_TASK;
          }
        }

        break;
      }

      case LORA_CAPTURE_MODE_TASK: {
        lora_rx();
        static TickType_t last_trigger = 0;
        TickType_t        now          = xTaskGetTickCount();
        if(now - last_trigger >= pdMS_TO_TICKS(1000)) {
          print_to_source(0xFF, LORA_PORT, "SET", "ModuleCapture", "%b", NULL, 0);
          last_trigger = now;
          query_counter++;
        }
        if(query_counter > 60) {
          query_counter   = 0;
          config.LoRaMode = LORA_NORMAL_MODE_TASK;
          cJSON* changes  = cJSON_CreateObject();
          cJSON_AddNumberToObject(changes, "LoRaMode", config.LoRaMode);
          WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "LoRa", "Normal Mode Started", changes);
        }
        break;
      }

      default: {
        break;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  DEBUG_PRINT(LOG_ERROR, "LoRa Manager", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Перезапуск модуля с новыми параметрами */
void Restart_LoRa(void) {
  if(config.LoRaMode != LORA_DISABLED_MODE_TASK) {
    config.LoRaMode = LORA_DISABLED_MODE_TASK;
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  uint16_t err = LoRaBegin(config.LoRaFRQ * 1000000, config.LoRaTxP, 3.0, false);
  if(err != 0) {
    DEBUG_PRINT(LOG_ERROR, "Restart LoRa", "Failed | Code: %d", err);
    WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Data", "LoRa", "Failed Restart Module", NULL);
    return;
  }
  LoRaConfig(config.LoRaSF, config.LoRaBW, 1, 8, 0, true, false);
  vTaskDelay(pdMS_TO_TICKS(100));

  config.LoRaMode = LORA_NORMAL_MODE_TASK;
  DEBUG_PRINT(LOG_INFO, "Restart LoRa", "Module Reconfigured");
}

/* ********************************************************** */
/* Инициализация блока LoRa */
void Init_LoRa(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) fatal_error("Init Relay", "Invalid Input Data");

  /* Инициализация модуля LoRa */
  LoRaInit(PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_SCLK, PIN_LORA_NSS, PIN_LORA_RESET, PIN_LORA_BUSY);

  /* Frequency | TX Power | TCXO Voltage | Use Regulator LDO */
  uint16_t err = LoRaBegin(config.LoRaFRQ * 1000000, config.LoRaTxP, 3.0, false);
  if(err != 0) fatal_error("Init LoRa", "Does Not Recognize the Module");

  /* Конфигуряция LoRa */
  /* Spreading Factor 5..12 | Band Width 0..6 | Coding Rate 1..4 | Preamble Length | Payload Len | CRC On | Invert IRQ */
  LoRaConfig(config.LoRaSF, config.LoRaBW, 1, 8, 0, true, false);
  vTaskDelay(pdMS_TO_TICKS(100));

  /* Задача для роботы с LoRa */
  if(xTaskCreate(Task_LoRa_Manager, "LoRa TX", task_size, NULL, priority, NULL) != pdPASS) fatal_error("Init LoRa TX", "Task Not Created");

  config.LoRaMode = LORA_NORMAL_MODE_TASK;
  DEBUG_PRINT(LOG_INFO, "Init LoRa", "");
}

#endif
