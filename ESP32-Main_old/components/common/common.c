// components/common/common.c
#include "common.h"

#include <cJSON.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <mbedtls/base64.h>
#include <string.h>

#include "../../main/main.h"
#include "../common/common.h"
#include "../core/file_storage/file_storage.h"
#include "../core/led_status/led_status.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/system_console/system_console.h"
#include "../http_client/http_client.h"
#include "../http_server/http_server.h"
#include "../interfaces/interfaces.h"
#include "../modules/ext_storage.h"
#include "../modules/lora.h"
#include "../wifi_manager/wifi_manager.h"


/* Прототип для корректности */
cJSON* get_module_list_with_port(module_port_t port, bool with_root);

/* ********************************************************** */
/* Действия при фатальной ошибке */
void fatal_error(const char* argument, const char* value) {
  DEBUG_PRINT("❌", argument, value);
  vTaskDelay(pdMS_TO_TICKS(10000));
  uint16_t counter = 0;
  while(1) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    counter++;
    if(counter > 600) break; /* Перезагрузка каждые 10 мин */
  }
  esp_restart();
}

/* ********************************************************** */
/* Полная перезагрузки модуля */
void restart(void) {
  WEBSOCKET_PRINT(config.DevModuleID, WEBSOCKET, "OK!", "Status", "System", "Restart Device...", NULL);
#if defined(CONFIG_USE_STORAGE) && defined(CONFIG_USE_W25N01)
  Unmount_Ext_File_System();
#endif
#if defined(CONFIG_USE_FILE_SYSTEM)
  Unmount_File_System();
#endif
  for(int i = 3; i != 0; i--) { vTaskDelay(pdMS_TO_TICKS(1000)); }
  esp_restart();
}

/* ********************************************************** */
/* Вывод объекта с ключом ModuleConfig и объектом настроек модуля в качестве значения */
cJSON* print_basic_config(void) {
  /* Создаем объект для настроек */
  cJSON* basic_object = cJSON_CreateObject();
  if(!basic_object) { return NULL; }

  /* Добавляем данные из структуры в объект для настроек */
  cJSON_AddNumberToObject(basic_object, "DevRun", config.DevRun);
  cJSON_AddStringToObject(basic_object, "DevID", config.DevID);
  cJSON_AddStringToObject(basic_object, "DevSN", config.DevSN);
  cJSON_AddNumberToObject(basic_object, "DevModuleID", config.DevModuleID);
  cJSON_AddStringToObject(basic_object, "DevName", config.DevName);
  cJSON_AddNumberToObject(basic_object, "DevFW", CONFIG_USE_DEV_FW);

  cJSON_AddStringToObject(basic_object, "NewDevID", config.NewDevID);
  cJSON_AddNumberToObject(basic_object, "VerFW", config.NewDevFW);
  cJSON_AddNumberToObject(basic_object, "CrcFW", config.CrcFW);
  cJSON_AddStringToObject(basic_object, "ModuleSN", config.ModuleSN);
  cJSON_AddNumberToObject(basic_object, "ModuleFW", config.ModuleFW);

  cJSON_AddStringToObject(basic_object, "WebUser", config.WebUser);
  cJSON_AddStringToObject(basic_object, "WebPsw", config.WebPsw);
  cJSON_AddStringToObject(basic_object, "HostName", config.HostName);
  cJSON_AddStringToObject(basic_object, "DevTag", config.DevTag);
  cJSON_AddNumberToObject(basic_object, "WiFiMode", config.WiFiMode);
  cJSON_AddNumberToObject(basic_object, "CapPortal", config.CapPortal);
  cJSON_AddNumberToObject(basic_object, "DebPort", config.DebPort);
  cJSON_AddNumberToObject(basic_object, "DebLevel", config.DebLevel);
  cJSON* color_array = cJSON_CreateArray();
  if(color_array) {
    for(int i = 0; i < 3; i++) { cJSON_AddItemToArray(color_array, cJSON_CreateNumber(config.DebColor[i])); }
    cJSON_AddItemToObject(basic_object, "DebColor", color_array);
  }

  cJSON_AddStringToObject(basic_object, "StaSSID", config.StaSSID);
  cJSON* sta_ssid_s_array = cJSON_CreateArray();
  if(!sta_ssid_s_array) {
    DEBUG_PRINT(LOG_ERROR, "print_basic_config", "Failed to Create Array for StaSSID-S");
    return NULL;
  }
  cJSON* ssid_object = cJSON_CreateObject();
  if(!ssid_object) {
    DEBUG_PRINT(LOG_ERROR, "print_basic_config", "Failed to Create SSID Object");
    cJSON_Delete(sta_ssid_s_array);
    return NULL;
  }
  cJSON_AddStringToObject(ssid_object, "id", config.StaSSID);
  cJSON_AddStringToObject(ssid_object, "name", config.StaSSID);
  cJSON_AddStringToObject(ssid_object, "value", config.StaSSID);
  cJSON_AddStringToObject(ssid_object, "class", "bg-green");
  cJSON_AddItemToArray(sta_ssid_s_array, ssid_object);
  cJSON_AddItemToObject(basic_object, "StaSSID-S", sta_ssid_s_array);

  cJSON_AddStringToObject(basic_object, "StaPSK", config.StaPSK);
  cJSON_AddNumberToObject(basic_object, "IPMode", config.IPMode);
  cJSON_AddStringToObject(basic_object, "StaIP", config.StaIP);
  cJSON_AddStringToObject(basic_object, "StaMS", config.StaMS);
  cJSON_AddStringToObject(basic_object, "StaGW", config.StaGW);

  cJSON_AddStringToObject(basic_object, "ApSSID", config.ApSSID);
  cJSON_AddStringToObject(basic_object, "ApPSK", config.ApPSK);
  cJSON_AddStringToObject(basic_object, "ApIP", config.ApIP);
  cJSON_AddStringToObject(basic_object, "ApMS", config.ApMS);
  cJSON_AddStringToObject(basic_object, "ApGW", config.ApGW);

#if defined(CONFIG_USE_FILE_SYSTEM)
  cJSON* files_array = filesystem_info();
  if(files_array) cJSON_AddItemToObject(basic_object, "FSList", files_array);
  cJSON_AddNumberToObject(basic_object, "FSTotal", config.FSTotal);
  cJSON_AddNumberToObject(basic_object, "FSUsed", config.FSUsed);
  cJSON_AddNumberToObject(basic_object, "FSFree", config.FSFree);
#endif

  cJSON* modules_array = get_module_list_with_port(ALL_MODULES, true);
  if(modules_array) cJSON_AddItemToObject(basic_object, "ModuleList", modules_array);

  cJSON_AddNumberToObject(basic_object, "ModuleID", config.ModuleID);
  cJSON_AddNumberToObject(basic_object, "TargetID", config.TargetID);

#ifdef LORA_INTERFACE
  cJSON_AddNumberToObject(basic_object, "LoRaR1", config.LoRaR1);
  cJSON_AddNumberToObject(basic_object, "LoRaR1Del", config.LoRaR1Del);
  cJSON_AddNumberToObject(basic_object, "LoRaR2", config.LoRaR2);
  cJSON_AddNumberToObject(basic_object, "LoRaR2Del", config.LoRaR2Del);

  cJSON_AddNumberToObject(basic_object, "LoRaID", config.DevModuleID);
  cJSON_AddNumberToObject(basic_object, "LoRaMode", config.LoRaMode);
  cJSON_AddNumberToObject(basic_object, "LoRaFRQ", config.LoRaFRQ);
  cJSON_AddNumberToObject(basic_object, "LoRaTxP", config.LoRaTxP);
  cJSON_AddNumberToObject(basic_object, "LoRaSF", config.LoRaSF);
  cJSON_AddNumberToObject(basic_object, "LoRaBW", config.LoRaBW);
#endif

#if defined(CONFIG_USE_ICM42688)
  cJSON_AddNumberToObject(basic_object, "Action", config.Device_00_00_000_00.ICM42688.Action);
  cJSON_AddNumberToObject(basic_object, "ConstSettings", config.Device_00_00_000_00.ICM42688.ConstSettings.word);
  cJSON_AddNumberToObject(basic_object, "TempSensor", config.Device_00_00_000_00.ICM42688.TempSensor.word);
  cJSON_AddNumberToObject(basic_object, "AccelSettings", config.Device_00_00_000_00.ICM42688.AccelSettings.word);
  cJSON_AddNumberToObject(basic_object, "GyroSettings", config.Device_00_00_000_00.ICM42688.GyroSettings.word);
  cJSON_AddNumberToObject(basic_object, "GyroAxisX", config.Device_00_00_000_00.ICM42688.GyroAxisX.word);
  cJSON_AddNumberToObject(basic_object, "GyroAxisY", config.Device_00_00_000_00.ICM42688.GyroAxisY.word);
  cJSON_AddNumberToObject(basic_object, "GyroAxisZ", config.Device_00_00_000_00.ICM42688.GyroAxisZ.word);
  cJSON_AddNumberToObject(basic_object, "AccelAxisX", config.Device_00_00_000_00.ICM42688.AccelAxisX.word);
  cJSON_AddNumberToObject(basic_object, "AccelAxisY", config.Device_00_00_000_00.ICM42688.AccelAxisY.word);
  cJSON_AddNumberToObject(basic_object, "AccelAxisZ", config.Device_00_00_000_00.ICM42688.AccelAxisZ.word);
  cJSON_AddNumberToObject(basic_object, "GyroNF", config.Device_00_00_000_00.ICM42688.GyroNF.word);
#endif

#if defined(CONFIG_USE_RM3100)
  cJSON_AddNumberToObject(basic_object, "RM3100_Action", config.Device_00_00_000_00.RM3100.action);
  cJSON_AddNumberToObject(basic_object, "RM3100_Setting", config.Device_00_00_000_00.RM3100.settings.word);
  cJSON_AddNumberToObject(basic_object, "RM3100_AxisX", config.Device_00_00_000_00.RM3100.axisxsettings.word);
  cJSON_AddNumberToObject(basic_object, "RM3100_AxisY", config.Device_00_00_000_00.RM3100.axisysettings.word);
  cJSON_AddNumberToObject(basic_object, "RM3100_AxisZ", config.Device_00_00_000_00.RM3100.axiszsettings.word);
#endif

  return basic_object;
}

/* ********************************************************** */
/* Вывод объекта с ключом APList и массивом объектов найденных точек доступа в качестве значения */
char* print_ap_list(void) {
  /* Создаем корневой объект JSON */
  cJSON* root_object = cJSON_CreateObject();
  if(root_object == NULL) {
    DEBUG_PRINT(LOG_ERROR, "APList", "Failed to Create JSON Object");
    return NULL;
  }

  /* Создаем массив для точек доступа */
  cJSON* ap_array = cJSON_CreateArray();
  if(ap_array == NULL) {
    cJSON_Delete(root_object);
    DEBUG_PRINT(LOG_ERROR, "APList", "Failed to Create JSON Array");
    return NULL;
  }

  /* Заполнение первой строки массива JSON объектом для точки доступа из конфига */
  cJSON* default_ap_object = cJSON_CreateObject();
  if(default_ap_object == NULL) {
    cJSON_Delete(ap_array);
    cJSON_Delete(root_object);
    DEBUG_PRINT(LOG_ERROR, "APList", "Failed to Create JSON Object");
    return NULL;
  }
  cJSON_AddStringToObject(default_ap_object, "id", "current-StaSSID");
  cJSON_AddStringToObject(default_ap_object, "name", config.StaSSID);
  cJSON_AddStringToObject(default_ap_object, "value", config.StaSSID);
  cJSON_AddStringToObject(default_ap_object, "class", "!bg-green-400");
  cJSON_AddItemToArray(ap_array, default_ap_object);

#if defined(CONFIG_USE_WIFI_MANAGER)
  /* Заполнение массива JSON объектами для каждой найденной точки доступа */
  for(int i = 0; i < MAX_AP_NUM; i++) {
    if(strlen(aps[i].SSID) > 0) {
      cJSON* ap_object = cJSON_CreateObject();
      if(ap_object == NULL) {
        cJSON_Delete(ap_array);
        cJSON_Delete(root_object);
        DEBUG_PRINT(LOG_ERROR, "APList", "Failed to Create JSON Object");
        return NULL;
      }
      cJSON_AddStringToObject(default_ap_object, "id", aps[i].SSID);
      cJSON_AddStringToObject(default_ap_object, "name", aps[i].SSID);
      cJSON_AddStringToObject(default_ap_object, "value", aps[i].SSID);
      cJSON_AddStringToObject(default_ap_object, "class", "!bg-gray-400");
      cJSON_AddItemToArray(ap_array, ap_object);
    }
  }
#endif

  /* Добавляем массив точек доступа в корневой объект с ключом "APList" */
  cJSON_AddItemToObject(root_object, "StaSSID-S", ap_array);

  /* Преобразуем корневой объект в строку */
  char* ap_list = cJSON_PrintUnformatted(root_object);
  cJSON_Delete(root_object);
  if(ap_list == NULL) {
    DEBUG_PRINT(LOG_ERROR, "APList", "Failed to Convert JSON Object to String");
    return NULL;
  }

  /* Возврат строки с объектом JSON */
  return ap_list;
}

/* ********************************************************** */
/* Расчет контрольной суммы CRC-8/MAXIM-DOW */
uint8_t get_crc_8(const uint8_t* data, size_t length, bool is_utf8) {
  uint8_t crc = 0x00;
  size_t  i   = 0;
  while(i < length) {
    uint32_t unicode = 0;
    if(is_utf8) {
      if((data[i] & 0x80) == 0x00) {
        unicode = data[i];
        i += 1;
      } else if((data[i] & 0xE0) == 0xC0 && i + 1 < length) {
        unicode = ((data[i] & 0x1F) << 6) | (data[i + 1] & 0x3F);
        i += 2;
      } else if((data[i] & 0xF0) == 0xE0 && i + 2 < length) {
        unicode = ((data[i] & 0x0F) << 12) | ((data[i + 1] & 0x3F) << 6) | (data[i + 2] & 0x3F);
        i += 3;
      } else if((data[i] & 0xF8) == 0xF0 && i + 3 < length) {
        unicode = ((data[i] & 0x07) << 18) | ((data[i + 1] & 0x3F) << 12) | ((data[i + 2] & 0x3F) << 6) | (data[i + 3] & 0x3F);
        i += 4;
      } else {
        return 0;
      }
    } else {
      unicode = data[i];
      i += 1;
    }
    /* CRC-8/MAXIM расчет */
    uint8_t extract = (uint8_t) unicode;
    for(uint8_t j = 0; j < 8; ++j) {
      uint8_t sum = (crc ^ extract) & 0x01;
      crc >>= 1;
      if(sum) crc ^= 0x8C;
      extract >>= 1;
    }
  }
  return crc;
}

/* ********************************************************** */
/* Расчет контрольной суммы CRC-32/ISO-HDLC */
uint32_t get_crc_32(const char* filename) {
  uint32_t crc32_table[256];
  for(uint32_t i = 0; i < 256; i++) {
    uint32_t crc = i;
    for(uint32_t j = 0; j < 8; j++) {
      if(crc & 1) {
        crc = (crc >> 1) ^ 0xEDB88320;
      } else {
        crc >>= 1;
      }
    }
    crc32_table[i] = crc;
  }

  uint32_t crc  = 0xFFFFFFFF;
  FILE*    file = fopen(filename, "rb");
  if(!file) {
    DEBUG_PRINT(LOG_ERROR, "Get CRC32", "Open File: %s", filename);
    return 0;
  }

  uint8_t buffer[1024];
  size_t  read_size;

  while((read_size = fread(buffer, 1, sizeof(buffer), file)) > 0) {
    for(size_t i = 0; i < read_size; i++) { crc = (crc >> 8) ^ crc32_table[(crc ^ buffer[i]) & 0xFF]; }
  }

  fclose(file);
  return ~crc;
}

/* Генерация ID модуля исходя из серийного номера (если получится 0xFF, то функция подменит значение на 0xFE) */
uint8_t get_module_id(const char* data, size_t len_data) {
  uint8_t crc = 0x00;
  for(size_t i = 0; i < len_data; i++) {
    uint8_t extract = (uint8_t) data[i];
    for(uint8_t j = 0; j < 8; j++) {
      uint8_t sum = (crc ^ extract) & 0x01;
      crc >>= 1;
      if(sum) crc ^= 0x8C;
      extract >>= 1;
    }
  }
  return (crc == 0xFF) ? 0xFE : crc;
}

/* ********************************************************** */
/* Генерация серийного номера устройства (пример 02.51.000-09_0000C43300004B0C0000DADC:F8) */
void get_serial_number(char* serial_number, size_t size, char* dev_id) {
  uint8_t mac[6] = {0};
  if(size < 41) {
    DEBUG_PRINT(LOG_ERROR, "Get MAC Address", "Insufficient Storage Size to Generate MAC Address");
    return;
  }
  esp_err_t ret = esp_read_mac(mac, ESP_MAC_EFUSE_FACTORY);
  if(ret != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Get MAC Address", "Failed Get MAC Address from EFUSE BLK0: %s", esp_err_to_name(ret));
    return;
  }
  snprintf(serial_number, size, "%s_0000%02X%02X0000%02X%02X0000%02X%02X", dev_id, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  uint8_t crc = get_crc_8((const uint8_t*) serial_number, strlen(serial_number), true);
  snprintf(serial_number + strlen(serial_number), size - strlen(serial_number), ":%02X", crc);
}

/* ********************************************************** */
/* Генерация имени устройства (пример 02.51.000-09_C4334B0CDADC) */
void get_device_name(char* device_name, size_t size) {
  uint8_t mac[6];
  if(size < 27 && esp_efuse_mac_get_default(mac) != ESP_OK) { return; }
  snprintf(device_name, size, "%s_%02X%02X%02X%02X%02X%02X", CONFIG_USE_DEVICE_ID, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

/* ********************************************************** */
/* Генерация случайного числа в дианазоне */
int random_range(int min, int max) {
  uint32_t range = max - min + 1;
  return min + (esp_random() % range);
}

/* ********************************************************** */
/* Проверка серийного номера */
bool validate_DevSN(const char* device_serial_number) {
  /* Ищем позицию разделителя ":" */
  char* separator = strchr(device_serial_number, ':');
  if(!separator) { return false; }

  /* Извлекаем контрольную сумму и преобразуем в число */
  char checksum_str[3] = {0};
  strncpy(checksum_str, separator + 1, 2);
  uint8_t received_crc   = (uint8_t) strtol(checksum_str, NULL, 16);

  /* Создаем строку для вычисления контрольной суммы */
  size_t length          = separator - device_serial_number;
  char   data_to_crc[38] = {0};
  strncpy(data_to_crc, device_serial_number, length);
  data_to_crc[length]  = '\0';

  /* Вычисление контрольной суммы */
  uint8_t computed_crc = get_crc_8((const uint8_t*) data_to_crc, length, true);

  return received_crc == computed_crc;
}

/* ********************************************************** */
/* Формируем массив данных для графиков (онлайн) */
char* create_array_data(const char* devSN, const char* arrayKey, const char* names[], const int values[]) {
  if(!devSN || !arrayKey || !names || !values) return NULL;
  size_t count = 0;
  while(names[count] != NULL) count++;
  cJSON* root = cJSON_CreateObject();
  cJSON_AddStringToObject(root, "DevSN", devSN);
  cJSON* graphArray = cJSON_CreateArray();
  for(size_t i = 0; i < count; ++i) {
    cJSON* entry = cJSON_CreateObject();
    cJSON_AddStringToObject(entry, "name", names[i]);
    cJSON_AddNumberToObject(entry, "value", values[i]);
    cJSON_AddItemToArray(graphArray, entry);
  }
  cJSON_AddItemToObject(root, arrayKey, graphArray);
  char* jsonStr = cJSON_PrintUnformatted(root);
  cJSON_Delete(root);
  return jsonStr;
}

/* ********************************************************** */
/* Формируем данные как ключ - значение для ProgressBar и подобных (онлайн) */
cJSON* create_key_number_data(const char* devSN, const char* key, const int value) {
  if(!devSN || !key) return NULL;
  cJSON* root = cJSON_CreateObject();
  if(!root) return NULL;
  cJSON_AddStringToObject(root, "DevSN", devSN);
  cJSON_AddNumberToObject(root, key, value);
  return root;
}

/* ********************************************************** */
/* Вспомогательная функция вывода данных в HEX формате */
void hexdump(const char* argument, const uint8_t* data, uint32_t length) {
  if(!argument || !data || length == 0 || length > 1024) { return; }

  char hexString[length * 3 + 1];
  hexString[0] = '\0';

  for(uint32_t i = 0; i < length; i++) { snprintf(hexString + strlen(hexString), sizeof(hexString) - strlen(hexString), "%02X ", data[i]); }

  /* Убираем последний пробел */
  if(length > 0) hexString[strlen(hexString) - 1] = '\0';


  /* Формируем строку для вывода */
  char output[1024];
  snprintf(output, sizeof(output), "Length: %lu | Data: %s", length, hexString);

  DEBUG_PRINT(LOG_DEBUG, argument, "%s", output);
}

/* Вспомогательная функция вывода данных в BIN формате */
void bindump(const char* argument, const uint32_t* data, size_t length) {
  if(!argument || !data || length == 0) { return; }

  char binString[length * 32 + 5];  // 32 бита на элемент
  binString[0]       = '\0';

  size_t totalLength = sizeof(binString) - 1;
  for(size_t i = 0; i < length; i++) {
    for(int j = 31; j >= 0; j--) {
      if(strlen(binString) < totalLength) { snprintf(binString + strlen(binString), totalLength - strlen(binString), "%ld", (data[i] >> j) & 1); }
      if(j % 8 == 0 && j > 0) {
        if(strlen(binString) < totalLength) { strncat(binString, " ", totalLength - strlen(binString) - 1); }
      }
    }
    if(strlen(binString) < totalLength) { strncat(binString, " ", totalLength - strlen(binString) - 1); }
  }

  // Убираем последний пробел, если он есть
  size_t binLength = strlen(binString);
  if(binLength > 0 && binString[binLength - 1] == ' ') { binString[binLength - 1] = '\0'; }

  char output[1024];
  snprintf(output, sizeof(output), "Length: %zu | Data: %s", length * 4, binString);

  DEBUG_PRINT(LOG_DEBUG, argument, "%s", output);
}

/* ********************************************************** */
/* Получение кода по заголовку и аргументу */
uint16_t get_code_by_string(const char* str, const dictionary_mapping_t* map, size_t map_size) {
  if(str == NULL) return 0;
  for(size_t i = 0; i < map_size; i++) {
    if(strcmp(str, map[i].arg_str) == 0) return map[i].code;
  }
  return 0;
}

/* Получение заголовка и аргумента по коду */
const char* get_string_by_code(uint16_t code, const dictionary_mapping_t* map, size_t map_size) {
  for(size_t i = 0; i < map_size; ++i) {
    if(map[i].code == code) return map[i].arg_str;
  }
  return NULL;
}

/**
 * @brief Функция для обработки зашифрованного пакета
 *
 * @param const char *encrypt_data: Зашифрованное сообщение
 * @param size_t data_length: Длина сообщения
 * @param cJSON **decodedJson: Указатель на выделенную память для разобранного JSON
 *
 * @return  Возвращает esp_err_t
 *
 * Последовательность обработки:
 * - получаем зашифрованный массив байт
 * - извлекаем из него ключ шифрования и полезные данные
 * - прогоняем данные через дешифратор с использованием ключа шифрования
 * - вычисляем контрольную сумму расшифрованного массива байт и сравниваем с ключпм шифрования
 * - преобразуем массив байт в строку затем в объект JSON с проверкой
 */
esp_err_t decrypt_data(char* encrypt_data, size_t data_length, cJSON** decodedJson) {
  /* Извлечение CRC из первого и последнего байта */
  uint16_t packet_crc  = (uint16_t) ((encrypt_data[0] << 8) | encrypt_data[data_length - 1]);

  /* Дешифровка данных */
  uint8_t key_bytes[2] = {(uint8_t) ((packet_crc >> 8) & 0xFF), (uint8_t) (packet_crc & 0xFF)};
  for(size_t i = 1; i < data_length - 1; i++) { encrypt_data[i] ^= key_bytes[i % sizeof(key_bytes)]; }

  /* Проверка контрольной суммы */
  uint16_t calculated_crc = 0xFFFF;
  for(size_t i = 1; i < data_length - 1; i++) {
    calculated_crc ^= encrypt_data[i];
    for(size_t j = 0; j < 8; j++) {
      if(calculated_crc & 0x0001) {
        calculated_crc >>= 1;
        calculated_crc ^= 0xA001;
      } else {
        calculated_crc >>= 1;
      }
    }
  }

  if(calculated_crc != packet_crc) {
    DEBUG_PRINT(LOG_ERROR, "decrypt_data", "PackCRC: %04X != CalcCRC: %04X", packet_crc, calculated_crc);
    return ESP_FAIL;
  }

  /* Получаем исходный JSON пакет, игнорируя первый и последний байты */
  *decodedJson = cJSON_Parse(&encrypt_data[1]);
  if(!*decodedJson) {
    DEBUG_PRINT(LOG_ERROR, "decrypt_data", "Failed Parse Decrypted JSON");
    return ESP_FAIL;
  }

  return ESP_OK;
}

/* ********************************************************** */
/* Функция отправки пакета в WebSocket */
void WEBSOCKET_PRINT(uint8_t module_id, uint8_t interface, const char* header, const char* argument, const char* title, const char* message, cJSON* payload) {
  /* Проверяем входные данные */
  if(!header || !argument || !title || !message) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Invalid Input Data");
    return;
  }

  cJSON*   value_object   = NULL;
  cJSON*   payload_copy   = NULL;
  char*    value_string   = NULL;
  char*    json_string    = NULL;
  uint8_t* encrypted_data = NULL;

  /* Создаем основной JSON-объект для VALUE */
  value_object            = cJSON_CreateObject();
  if(!value_object) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Create JSON Object");
    goto cleanup;
  }

  /* Добавляем базовые поля */
  cJSON_AddStringToObject(value_object, "DevSN", config.DevSN);
  cJSON_AddStringToObject(value_object, "ModuleSN", get_module_sn_by_id(module_id));
  cJSON_AddStringToObject(value_object, "Title", title);
  cJSON_AddStringToObject(value_object, "Message", message);

  /* Обрабатываем payload */
  payload_copy = payload ? cJSON_Duplicate(payload, 1) : cJSON_CreateNull();
  if(!payload_copy) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Create Payload");
    goto cleanup;
  }
  cJSON_AddItemToObject(value_object, "Payload", payload_copy);
  payload_copy = NULL; /* Владение передано value_object */

  /* Конвертируем VALUE объект в строку */
  value_string = cJSON_PrintUnformatted(value_object);
  if(!value_string) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Create VALUE JSON String");
    goto cleanup;
  }

  /* ШИФРУЕМ ПАКЕТ */
  /* Создаем главный JSON объект для шифрования */
  cJSON* root_object = cJSON_CreateObject();
  if(!root_object) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Create Root JSON Object");
    goto cleanup;
  }

  /* Парсим value строку в JSON объект */
  cJSON* value_object_parsed = cJSON_Parse(value_string);
  if(!value_object_parsed) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Parse VALUE to JSON Object");
    cJSON_Delete(root_object);
    goto cleanup;
  }

  /* Структура пакета: {"HEADER":"header","ARGUMENT":"argument","VALUE":{...}} */
  cJSON_AddStringToObject(root_object, "HEADER", header);
  cJSON_AddStringToObject(root_object, "ARGUMENT", argument);
  cJSON_AddItemToObject(root_object, "VALUE", value_object_parsed); /* Передаем владение */

  /* Преобразуем JSON объект в строку для шифрования */
  json_string = cJSON_PrintUnformatted(root_object);
  cJSON_Delete(root_object); /* Удаляем root_object (value_object_parsed удалится автоматически) */
  if(!json_string) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Create Final JSON String");
    goto cleanup;
  }

  size_t json_len = strlen(json_string);

  /* Проверяем размер данных */
  if(json_len > 2558) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "Data too Large: %zu bytes", json_len);
    goto cleanup;
  }

  /* Выделяем память: [CRC_HIGH] + [зашифрованные данные] + [CRC_LOW] */
  size_t encrypted_data_length = json_len + 2;
  encrypted_data               = malloc(encrypted_data_length);
  if(!encrypted_data) {
    DEBUG_PRINT(LOG_ERROR, "WEBSOCKET_PRINT", "No Memory for Encrypted Data, Need: %zu Bytes", encrypted_data_length);
    goto cleanup;
  }

  /* Рассчитываем контрольную сумму CRC-16/MODBUS */
  uint16_t crc = 0xFFFF;
  for(size_t i = 0; i < json_len; i++) {
    crc ^= (uint8_t) json_string[i];
    for(size_t j = 0; j < 8; j++) { crc = (crc >> 1) ^ (0xA001 * (crc & 0x0001)); }
  }

  /* Шифруем данные используя байты CRC как ключ */
  uint8_t key_bytes[2] = {(uint8_t) (crc & 0xFF), (uint8_t) ((crc >> 8) & 0xFF)};
  for(size_t i = 0; i < json_len; i++) { encrypted_data[i + 1] = (uint8_t) json_string[i] ^ key_bytes[i % 2]; }

  /* Добавляем CRC в начало и конец пакета */
  encrypted_data[0]                         = (crc >> 8) & 0xFF; /* Старший байт CRC */
  encrypted_data[encrypted_data_length - 1] = crc & 0xFF;        /* Младший байт CRC */

#if defined(CONFIG_USE_WIFI_MANAGER) && (defined(CONFIG_USE_HTTP_SERVER) || defined(CONFIG_USE_HTTP_CLIENT))
  /* Формируем структуру сообщения */
  websockets_encrypted_message_t full_message = {
      .encrypted_data = encrypted_data,
      .length_data    = encrypted_data_length,
      .timestamp_ms   = xTaskGetTickCount() * portTICK_PERIOD_MS,
      .retry_count    = 0,
      .max_retries    = 3,
  };

#if defined(CONFIG_USE_HTTP_SERVER)
  if(interface == WEBSOCKET_LOCAL || interface == WEBSOCKET) { websocket_server_send_to_queue(&full_message); }
  /* Тестовый вывод */
  // DEBUG_PRINT(LOG_DEBUG, "WebSocket Local Send", "H: %s | A: %s | V: %s", header, argument, value_string);
#endif

#if defined(CONFIG_USE_HTTP_CLIENT)
  if(interface == WEBSOCKET_CLOUD || interface == WEBSOCKET) { websocket_client_send_to_queue(&full_message); }
  /* Тестовый вывод */
  // DEBUG_PRINT(LOG_DEBUG, "WebSocket Cloud Send", "H: %s | A: %s | V: %s", header, argument, value_string);
#endif

#endif

cleanup:
  /* Освобождаем все ресурсы в правильном порядке */
  if(encrypted_data) { free(encrypted_data); }
  if(json_string) { free(json_string); }
  if(value_string) { free(value_string); }
  if(value_object) { cJSON_Delete(value_object); /* Автоматически удалит payload_copy */ }
}

/**
 * @brief Отправка сообщения с указанными параметрами
 * @param uint8_t module_id: Идентификатор целевого модуля (кому адресовано сообщение, используется в CAN и LoRa)
 * @param output_interface_t source_request: Интерфейс, по которому отправляется сообщение
 * @param const char *header: Заголовок сообщения
 * @param const char *argument: Агрумент сообщения
 * @param const char *format, ...: Форматированное значение сообщения
 */
#define MAX_MESSAGE_LENGTH 4096
void print_to_source(uint8_t module_id, output_interface_t source_request, const char* header, const char* argument, const char* format, ...) {
  va_list args;
  va_start(args, format);

#if defined(CAN_INTERFACE) || defined(CAN_FD_INTERFACE)
  // if(source_request == CAN_PORT) can_print(header, argument, message);
#endif

#if defined(LORA_INTERFACE)
  if(source_request == LORA_PORT && strcmp(format, "%b") == 0) {
    const uint8_t* bin_data = va_arg(args, const uint8_t*);
    size_t         bin_len  = va_arg(args, size_t);
    va_end(args);
    if(bin_len == 0 || bin_data == NULL) {
      lora_print(module_id, header, argument, NULL, 0);
    } else {
      lora_print(module_id, header, argument, bin_data, bin_len);
    }
    return;
  }
#endif

  size_t value_size = vsnprintf(NULL, 0, format, args) + 1;
  va_end(args);

  if(value_size > MAX_MESSAGE_LENGTH) {
    DEBUG_PRINT(LOG_ERROR, "print_to_source", "Data Size Exceeded");
    return;
  }

  char* message = malloc(value_size);
  if(message == NULL) {
    DEBUG_PRINT(LOG_ERROR, "ptint_to_source", "Memory Allocation");
    return;
  }

  va_start(args, format);
  vsnprintf(message, value_size, format, args);
  va_end(args);

#if defined(MAIN_INTERFACE)
  if(source_request == MAIN_PORT) main_print(header, argument, message);
#endif
  free(message);
}

/* Обновление/добавление найденного модуля в глобальный массив модулей */
void add_module_to_list(uint8_t port, uint8_t id, const char* sn, const char* name, uint32_t fw) {
  if(sn == NULL || name == NULL) return;
  if(strlen(sn) == 0 || strlen(name) == 0) return;
  for(uint8_t i = 0; i < config.ModuleCount; i++) {
    if(strcmp(config.ModuleList[i].ModuleSN, sn) == 0) {
      config.ModuleList[i].ModulePort = port;
      config.ModuleList[i].ModuleID   = id;
      snprintf(config.ModuleList[i].ModuleName, sizeof(config.ModuleList[i].ModuleName), "%s", name);
      config.ModuleList[i].ModuleFW = fw;
      flag_nvs_task                 = NVS_SAVE_CONFIG_TASK;
      return;
    }
  }
  if(config.ModuleCount < MAX_MODULES) {
    config.ModuleList[config.ModuleCount].ModulePort = port;
    config.ModuleList[config.ModuleCount].ModuleID   = id;
    snprintf(config.ModuleList[config.ModuleCount].ModuleSN, sizeof(config.ModuleList[config.ModuleCount].ModuleSN), "%s", sn);
    snprintf(config.ModuleList[config.ModuleCount].ModuleName, sizeof(config.ModuleList[config.ModuleCount].ModuleName), "%s", name);
    config.ModuleList[config.ModuleCount].ModuleFW = fw;

    config.ModuleCount++;
  }
  flag_nvs_task = NVS_SAVE_CONFIG_TASK;

  DEBUG_PRINT(LOG_DEBUG, "Add/Update ModuleList", "Port: %d | ID: %d | SN: %s | Name: %s | FW: %d", port, id, sn, name, fw);
}

/* Удаление модуля из глобального массива по серийному номеру или ID */
void remove_module_from_list(const char* sn, uint8_t id) {
  for(uint8_t i = 0; i < config.ModuleCount; i++) {
    bool match_sn = (sn != NULL && strlen(sn) > 0 && strcmp(config.ModuleList[i].ModuleSN, sn) == 0);
    bool match_id = (id != 0xFF && config.ModuleList[i].ModuleID == id);
    if(match_sn || match_id) {
      /* Сдвигаем оставшиеся элементы и очищаем последний элемент */
      for(uint8_t j = i; j < config.ModuleCount - 1; j++) { config.ModuleList[j] = config.ModuleList[j + 1]; }
      memset(&config.ModuleList[config.ModuleCount - 1], 0, sizeof(module_info_t));
      config.ModuleCount--;
      flag_nvs_task = NVS_SAVE_CONFIG_TASK;
      return;
    }
  }
}

/* Возвращаем список модулей на указанному порту */
cJSON* get_module_list_with_port(module_port_t port, bool with_root) {
  cJSON* module_list_array = cJSON_CreateArray();
  if(!module_list_array) return NULL;

  /* Добавляем LOCAL_MODULE, если это разрешено флагом */
  if(with_root) {
    for(size_t i = 0; i < config.ModuleCount; i++) {
      if(config.ModuleList[i].ModulePort == LOCAL_MODULE) {
        cJSON* json_device = cJSON_CreateObject();
        if(!json_device) {
          cJSON_Delete(module_list_array);
          return NULL;
        }
        cJSON_AddNumberToObject(json_device, "ModulePort", config.ModuleList[i].ModulePort);
        cJSON_AddNumberToObject(json_device, "ModuleID", config.ModuleList[i].ModuleID);
        cJSON_AddStringToObject(json_device, "ModuleSN", config.ModuleList[i].ModuleSN);
        cJSON_AddStringToObject(json_device, "ModuleName", config.ModuleList[i].ModuleName);
        cJSON_AddNumberToObject(json_device, "ModuleFW", config.ModuleList[i].ModuleFW);
        cJSON_AddItemToArray(module_list_array, json_device);
        break;  // Только один LOCAL_MODULE
      }
    }
  }

  /* Добавляем остальные модули по условию */
  for(size_t i = 0; i < config.ModuleCount; i++) {
    /* Пропускаем root, если уже добавили */
    if(config.ModuleList[i].ModulePort == LOCAL_MODULE) continue;

    /* Если порт не ALL_MODULES — фильтруем */
    if(port != ALL_MODULES && config.ModuleList[i].ModulePort != port) continue;
    cJSON* json_device = cJSON_CreateObject();
    if(!json_device) {
      cJSON_Delete(module_list_array);
      return NULL;
    }
    cJSON_AddNumberToObject(json_device, "ModulePort", config.ModuleList[i].ModulePort);
    cJSON_AddNumberToObject(json_device, "ModuleID", config.ModuleList[i].ModuleID);
    cJSON_AddStringToObject(json_device, "ModuleSN", config.ModuleList[i].ModuleSN);
    cJSON_AddStringToObject(json_device, "ModuleName", config.ModuleList[i].ModuleName);
    cJSON_AddNumberToObject(json_device, "ModuleFW", config.ModuleList[i].ModuleFW);
    cJSON_AddItemToArray(module_list_array, json_device);
  }

  return module_list_array;
}

/* Получение ModuleID по серийному номеру */
uint8_t get_module_id_by_sn(const char* sn) {
  if(sn == NULL || strlen(sn) == 0) return 0xFF;
  for(uint8_t i = 0; i < config.ModuleCount; i++) {
    if(strcmp(config.ModuleList[i].ModuleSN, sn) == 0) return config.ModuleList[i].ModuleID;
  }
  return 0xFF;
}

/* Получение серийный номер по ModuleID */
const char* get_module_sn_by_id(uint8_t id) {
  for(uint8_t i = 0; i < config.ModuleCount; i++) {
    if(config.ModuleList[i].ModuleID == id && strlen(config.ModuleList[i].ModuleSN) > 0) return config.ModuleList[i].ModuleSN;
  }
  return NULL;
}

/**/
size_t decode_base64(char* base64_value, unsigned char* decoded_data) {  // Проверяем, не превышен ли общий размер
  const char* base64_data = base64_value;
  size_t      base64_len  = strlen(base64_data);
  size_t      decoded_len = 0;

  // Определяем размер декодированных данных
  int result              = mbedtls_base64_decode(NULL, 0, &decoded_len, (const unsigned char*) base64_data, base64_len);
  if(result != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) {
    DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Base64 size check failed: %d", result);
    return -1;
  }

  // Декодируем Base64
  decoded_data = (unsigned char*) malloc(decoded_len);
  if(decoded_data == NULL) {
    DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Memory allocation failed: %d bytes", decoded_len);
    return -1;
  }

  size_t actual_decoded_len = 0;
  result                    = mbedtls_base64_decode(decoded_data, decoded_len, &actual_decoded_len, (const unsigned char*) base64_data, base64_len);

  if(result != 0) {
    DEBUG_PRINT(LOG_ERROR, "UploadProcess", "Base64 decode error: %d", result);
    free(decoded_data);
  }

  return result;
}

/**/
size_t encode_base64(char** base64_data_ptr, const char* raw_data) {
  /* Вычисляем размер для base64: (data_len + 2) / 3 * 4 + 1 */
  size_t raw_len    = strlen(raw_data);
  size_t base64_len = ((raw_len + 2) / 3) * 4 + 1;

  /* Выделяем память через указатель на указатель */
  *base64_data_ptr  = malloc(base64_len);
  if(!*base64_data_ptr) { return 0; }

  size_t output_len = 0;
  int    ret        = mbedtls_base64_encode((unsigned char*) *base64_data_ptr, base64_len, &output_len, (const unsigned char*) raw_data, raw_len);

  if(ret == 0) {
    (*base64_data_ptr)[output_len] = '\0';
    return output_len; /* Длина закодированной строки (без нуля) */
  } else {
    free(*base64_data_ptr);
    *base64_data_ptr = NULL;
    return 0;
  }
}

/* Размеры chunk'ов */
#define BIN_CHUNK_SIZE 1020
#define B64_CHUNK_SIZE 1361

bool encode_file_to_base64_chunked(const char* input_path, const char* output_path) {
  FILE* in = fopen(input_path, "rb");
  if(!in) return false;

  FILE* out = fopen(output_path, "wb");
  if(!out) {
    fclose(in);
    return false;
  }

  unsigned char bin_chunk[BIN_CHUNK_SIZE];
  char          b64_chunk[B64_CHUNK_SIZE];

  size_t total_encoded = 0;

  while(1) {
    size_t bytes_read = fread(bin_chunk, 1, BIN_CHUNK_SIZE, in);
    if(bytes_read == 0) break;

    size_t required_size = ((bytes_read + 2) / 3) * 4 + 1;
    if(required_size > B64_CHUNK_SIZE) {
      fclose(in);
      fclose(out);
      return false;
    }

    size_t b64_len = 0;
    int    ret     = mbedtls_base64_encode((unsigned char*) b64_chunk, B64_CHUNK_SIZE, &b64_len, bin_chunk, bytes_read);
    if(ret != 0) {
      fclose(in);
      fclose(out);
      return false;
    }

    fwrite(b64_chunk, 1, b64_len, out);
    total_encoded += bytes_read;
  }

  fclose(in);
  fclose(out);
  DEBUG_PRINT(LOG_DEBUG, "BASE64", "Encoded %zu bytes", total_encoded);
  return true;
}

/* Размеры для chunk'ов */
#define B64_IN_CHUNK  1360
#define BIN_OUT_CHUNK 1020

bool decode_base64_file_chunked(const char* input_path, const char* output_path) {
  FILE* in = fopen(input_path, "r");
  if(!in) return false;

  FILE* out = fopen(output_path, "wb");
  if(!out) {
    fclose(in);
    return false;
  }

  char          b64_chunk[B64_IN_CHUNK + 4];
  unsigned char bin_chunk[BIN_OUT_CHUNK];

  size_t total_decoded  = 0;
  size_t bytes_leftover = 0;
  bool   file_error     = false;

  while(!file_error) {
    size_t to_read    = B64_IN_CHUNK - bytes_leftover;
    size_t bytes_read = fread(b64_chunk + bytes_leftover, 1, to_read, in);
    if(bytes_read == 0 && bytes_leftover == 0) break;

    size_t total_bytes   = bytes_leftover + bytes_read;
    size_t aligned_bytes = (total_bytes / 4) * 4;

    /* если EOF и остались байты, добавляем '=' */
    if(feof(in) && (total_bytes % 4)) {
      size_t pad = 4 - (total_bytes % 4);
      for(size_t i = total_bytes; i < total_bytes + pad; i++) b64_chunk[i] = '=';
      aligned_bytes = total_bytes + pad;
    }

    if(aligned_bytes == 0) {
      bytes_leftover = total_bytes;
      break;
    }

    size_t bin_len = 0;
    int    ret     = mbedtls_base64_decode(bin_chunk, sizeof(bin_chunk), &bin_len, (const unsigned char*) b64_chunk, aligned_bytes);
    if(ret != 0) {
      file_error = true;
      break;
    }

    if(bin_len > 0) {
      if(fwrite(bin_chunk, 1, bin_len, out) != bin_len) {
        file_error = true;
        break;
      }
      total_decoded += bin_len;
    }

    bytes_leftover = total_bytes - aligned_bytes;
    if(bytes_leftover > 0) memmove(b64_chunk, b64_chunk + aligned_bytes, bytes_leftover);
  }

  fclose(in);
  fclose(out);
  if(file_error) {
    remove(output_path);
    return false;
  }

  DEBUG_PRINT(LOG_DEBUG, "BASE64", "Decoded %zu bytes", total_decoded);
  return true;
}


void Update_ModuleList(void) {
#ifdef CONFIG_USE_MCP2518FD
  prepare_can_identifier("GET", "ModuleInfo", 0xFF, config.DevModuleID);
  can_print("GET", "ModuleInfo", NULL, 0);
#endif
}
