/* components/core/common/common.c */
#include "common.h"

#include <esp_log.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <mbedtls/base64.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "config_service.h"
#include "file_system.h"
#include "http_service.h"
#include "system_console.h"

/* Заглушки */
__weak void CAN_FD_Send(meta_data_t* meta_data, JSON* value) { SC_LOG_D("__weak CAN_FD_Send", ""); }
__weak void MainPort1_Send(meta_data_t* meta_data, JSON* value) { SC_LOG_D("__weak MainPort1_Send", ""); }
__weak void MainPort2_Send(meta_data_t* meta_data, JSON* value) { SC_LOG_D("__weak MainPort2_Send", ""); }

/* ********************************************************** */
/* Инициализация системного цикла событий */
void Init_DefaultEventLoop(void) {
  esp_err_t err = esp_event_loop_create_default();
  if(err != ESP_OK) {
    ESP_LOGE("app_main", "System Event Loop Error: %s", esp_err_to_name(err));
    vTaskDelay(pdMS_TO_TICKS(10000));
    esp_restart();
  }
}

/* ********************************************************** */
/* Вывод пакета через указанный интерфейс */
void print_iface(iface_t source, meta_data_t* meta_data, JSON* value, const char* log_level, const char* title, const char* msg) {
  // SC_LOG_D("print_iface", "S: %d | SN: %s | H: %d | A: %d", source, sn, h_code, a_code);
  JSON* safe_root = value;
  if(!JSON_IsType(value, JSON_CHECK_OBJECT)) {
    safe_root = JSON_CreateObject();
    if(!safe_root) return SC_LOG_E("print_iface", "Failed Create Empty JSON");
  }
  JSON_SortObject(safe_root);
  switch(source) {
    case IFACE_NOWHERE: break;
    case IFACE_ROOT_MODULE: break;
    case IFACE_SC: SC_SEND(meta_data, safe_root); break;
    case IFACE_MAIN_PORT_1: MainPort1_Send(meta_data, safe_root); break;
    case IFACE_MAIN_PORT_2: MainPort2_Send(meta_data, safe_root); break;
    case IFACE_CAN_PORT: break;
    case IFACE_CANFD_PORT: CAN_FD_Send(meta_data, safe_root); break;
    case IFACE_WS: WS_Send(meta_data, safe_root, log_level, title, msg); break;
    default: break;
  }
}

/* ********************************************************** */
/* Полная перезагрузки модуля */
void Restart_Device(void) {
  meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
  WS_Send(&meta_data, NULL, LOG_INFO, "System", "Restart Device...");
#if defined(CONFIG_USE_STORAGE) && defined(CONFIG_USE_W25N01)
  Unmount_Ext_File_System();
#endif
  Unmount_File_System();
  for(int i = 3; i != 0; i--) vTaskDelay(pdMS_TO_TICKS(1000));
  esp_restart();
}

/* ********************************************************** */
/* Вывод сообщения при фатальной ошибке и перезагрузка через 5 минут */
void Fatal_Error(const char* arg, const char* val) {
  SC_Log(LOG_FATAL_ERROR, arg, "%s", val);
  for(int i = 0; i < 300; i++) vTaskDelay(pdMS_TO_TICKS(1000));
  Restart_Device();
}

/* Вывод HEX дампа в системную коноль */
void Print_HEX(const char* arg, const uint8_t* data, size_t len) {
  size_t hex_str_len = len * 3 + 1;
  char*  hex         = malloc(hex_str_len);
  if(!hex) return SC_LOG_W(arg, "Failed Allocate Buffer (%zu Bytes) For Hex Display", hex_str_len);
  char* ptr = hex;
  for(size_t i = 0; i < len; i++) ptr += sprintf(ptr, "%02X ", data[i]);
  SC_LOG_I(arg, "%s", hex);
  free(hex);
}

/* ********************************************************** */
/* Расчет CRC8/ESP-IDF с поддержкой UTF-8 кодовых точек */
uint8_t get_crc8_espidf(uint8_t crc, const uint8_t* buf, size_t len) {
  uint8_t result = crc;
  size_t  pos    = 0;
  while(pos < len) {
    uint32_t code_point = 0;
    size_t   seq_len    = 1;

    /* Декодирование UTF-8 последовательности */
    /* 1 байт: 0xxxxxxx */
    if((buf[pos] & 0x80) == 0) code_point = buf[pos];

    /* 2 байта: 110xxxxx 10xxxxxx */
    else if((buf[pos] & 0xE0) == 0xC0 && pos + 1 < len) {
      if((buf[pos + 1] & 0xC0) == 0x80) {
        code_point = ((buf[pos] & 0x1F) << 6) | (buf[pos + 1] & 0x3F);
        seq_len    = 2;
      } else code_point = buf[pos];
    }

    /* 3 байта: 1110xxxx 10xxxxxx 10xxxxxx */
    else if((buf[pos] & 0xF0) == 0xE0 && pos + 2 < len) {
      if((buf[pos + 1] & 0xC0) == 0x80 && (buf[pos + 2] & 0xC0) == 0x80) {
        code_point = ((buf[pos] & 0x0F) << 12) | ((buf[pos + 1] & 0x3F) << 6) | (buf[pos + 2] & 0x3F);
        seq_len    = 3;
      } else code_point = buf[pos];

    }

    /* 4 байта: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx */
    else if((buf[pos] & 0xF8) == 0xF0 && pos + 3 < len) {
      if((buf[pos + 1] & 0xC0) == 0x80 && (buf[pos + 2] & 0xC0) == 0x80 && (buf[pos + 3] & 0xC0) == 0x80) {
        code_point = ((buf[pos] & 0x07) << 18) | ((buf[pos + 1] & 0x3F) << 12) | ((buf[pos + 2] & 0x3F) << 6) | (buf[pos + 3] & 0x3F);
        seq_len    = 4;
      } else code_point = buf[pos];

    }

    /* Некорректный UTF-8, обрабатываем как сырой байт */
    else {
      code_point = buf[pos];
    }

    /* Обновляем CRC используя младший байт кодовой точки */
    uint8_t data = (uint8_t) (code_point & 0xFF);
    result       = esp_crc8_le(result, &data, 1);
    pos += seq_len;
  }

  return result;
}

/* Расчет CRC16/ESP-IDF */
uint16_t get_crc16_espidf(uint16_t crc, const uint8_t* buf, size_t len) {
  uint16_t result = crc;
  for(size_t i = 0; i < len; i++) { result = esp_crc16_le(result, &buf[i], 1); }
  return result;
}

/* Расчет CRC32/ESP-IDF файла */
uint32_t get_crc32file_espidf(const char* file_path) {
  FILE* file = fopen(file_path, "rb");
  if(!file) {
    SC_LOG_E("CRC32", "Open File: %s", file_path);
    return 0;
  }
  uint32_t crc = 0xFFFFFFFF;
  uint8_t  buffer[1024];
  size_t   read_size;
  while((read_size = fread(buffer, 1, sizeof(buffer), file)) > 0) crc = esp_crc32_le(crc, buffer, read_size);
  fclose(file);
  return ~crc;
}

/* Получить размер файла */
uint32_t Get_File_Size(const char* path) {
  struct stat st;
  if(stat(path, &st) == 0) return st.st_size;
  return 0;
}

/* ********************************************************** */
/* ********************************************************** */
/* Генерация серийного номера устройств, пример 02.51.000-09_0000C43300004B0C0000DADC:73 */
bool generate_serial_number(char* serial_number, size_t size, const char* dev_id) {
  if(serial_number == NULL || dev_id == NULL || size < 41) {
    SC_LOG_E("generate_serial_number", "Invalid Params");
    return false;
  }
  uint8_t mac[6] = {0};
  if(esp_read_mac(mac, ESP_MAC_EFUSE_FACTORY) != ESP_OK) {
    SC_LOG_E("generate_serial_number", "Failed Get MAC Address");
    return false;
  }
  size_t  len = snprintf(serial_number, size, "%s_0000%02X%02X0000%02X%02X0000%02X%02X", dev_id, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  uint8_t crc = get_crc8_espidf(0x00, (const uint8_t*) serial_number, len);
  snprintf(serial_number + len, size - len, ":%02X", crc);
  return true;
}

/* Генерация адреса устройства на шине (0xFF адрес всех устройств, если расчет будет 0xFF, то функция подменит значение на 0xFE */
uint8_t generate_dev_bus_id(const char* serial_number) {
  if(serial_number == NULL || strlen(serial_number) == 0) {
    SC_LOG_W("Update ModList", "Invalid Serial Number");
    return 0x00;
  }
  size_t  len = strlen(serial_number);
  uint8_t crc = get_crc8_espidf(0x00, (const uint8_t*) serial_number, len);
  return (crc == 0xFF) ? 0xFE : crc;
}

/* Проверка серийного номера, пример 02.51.000-09_0000C43300004B0C0000DADC:73 */
bool validate_serial_number(const char* serial_number) {
  if(serial_number == NULL || strlen(serial_number) != 40) {
    SC_LOG_W("Validate Serial Number", "Invalid Serial Number");
    return false;
  }
  const char* separator = strchr(serial_number, ':');
  if(separator == NULL || separator[2] == '\0') {
    SC_LOG_W("Validate Serial Number", "Invalid Format");
    return false;
  }
  uint8_t serial_crc   = (uint8_t) strtol(separator + 1, NULL, 16);
  uint8_t computed_crc = get_crc8_espidf(0x00, (const uint8_t*) serial_number, separator - serial_number);
  if(serial_crc != computed_crc)
    SC_LOG_W("Validate Serial Number", "Invalid Serial Number CRC. RecieveCRC: %d | CalcCRC: %d", serial_crc, computed_crc);
  return serial_crc == computed_crc;
}

/* Генерация имени устройства (пример C4334B...0CDADC) */
bool generate_device_name(char* device_name, size_t size) {
  if(device_name == NULL || size < 16) {
    SC_LOG_E("generate_device_name", "Invalid Params");
    return false;
  }
  uint8_t mac[6] = {0};
  if(esp_read_mac(mac, ESP_MAC_EFUSE_FACTORY) != ESP_OK) {
    SC_LOG_E("generate_device_name", "Failed Get MAC Address");
    return false;
  }
  snprintf(device_name, size, "%02X%02X%02X...%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return true;
}

/* Генерация имени хоста (пример C4334B0CDADC.local) */
bool generate_host_name(char* host_name, size_t size) {
  if(host_name == NULL || size < 19) {
    SC_LOG_E("generate_host_name", "Invalid Params");
    return false;
  }
  uint8_t mac[6] = {0};
  if(esp_read_mac(mac, ESP_MAC_EFUSE_FACTORY) != ESP_OK) {
    SC_LOG_E("generate_host_name", "Failed Get MAC Address");
    return false;
  }
  snprintf(host_name, size, "%02X%02X%02X%02X%02X%02X.local", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return true;
}

/* Генерация случайного числа в заданном дианазоне */
int generate_random_int(int min, int max) { return min + (esp_random() % (max - min + 1)); }

/* Генерация случайного числа с плавающей точкой в заданном диапазоне */
float generate_random_float(float min, float max) { return min + ((float) esp_random() / (float) UINT32_MAX) * (max - min); }

/* Генерация случайной последовательности байт в заданном дианазоне с флагом печатаемых символов */
uint8_t* generate_random_bytes(size_t length_min, size_t length_max, bool printable_only) {
  if(length_min == 0 || length_max < length_min) return NULL;
  size_t   length = length_min + (esp_random() % (length_max - length_min + 1));
  uint8_t* buffer = malloc(length + 1);
  if(!buffer) return NULL;
  for(size_t i = 0; i < length; i++) {
    if(printable_only) buffer[i] = 32 + (esp_random() % (127 - 32));
    else buffer[i] = (uint8_t) esp_random();
  }
  if(printable_only) buffer[length] = '\0';
  return buffer;
}

/* ********************************************************** */
/* ********************************************************** */
/* Обновление/добавление найденного модуля в глобальный массив модулей */
void update_module_list(iface_t port, const char* ip, const char* sn, const char* name, uint32_t fw, const char* bind_key) {
  /* Проверка обязательных полей */
  if(!validate_serial_number(sn)) return;

  /* Поиск существующей записи */
  for(uint8_t i = 0; i < mcfg.ModCnt; i++) {
    if(strcmp(mcfg.ModList[i].ModSN, sn) == 0) {
      mcfg.ModList[i].ModIface = port;
      mcfg.ModList[i].ModBusID = generate_dev_bus_id(sn);
      if(ip != NULL && strlen(ip) > 0) strlcpy(mcfg.ModList[i].ModIP, ip, sizeof(mcfg.ModList[i].ModIP));
      if(name != NULL && strlen(name) > 0) strlcpy(mcfg.ModList[i].ModName, name, sizeof(mcfg.ModList[i].ModName));
      mcfg.ModList[i].ModFW = fw;
      if(bind_key != NULL && strlen(bind_key) > 0) strlcpy(mcfg.ModList[i].ModBindKey, bind_key, sizeof(mcfg.ModList[i].ModBindKey));

      Config_Save_NVS("CFG");

      meta_data_t meta_data   = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
      JSON*       module_list = GetModuleList(ALL_MODULES, "CFG.ModList", 0);
      if(module_list) {
        WS_Send(&meta_data, module_list, LOG_INFO, "Module List", "Add Module To List");
        JSON_Delete(module_list);
      } else SC_LOG_E("Update ModList", "GetModuleList");
      return SC_LOG_D("Update ModList", "SN: %s | Port: %d | ID: %d | IP: %s | Name: %s | FW: %d | BindKey: %s", sn, port, mcfg.ModList[i].ModBusID,
                      ip, name, fw, bind_key);
    }
  }

  /* Добавление новой записи */
  if(mcfg.ModCnt >= MAX_EXT_MODULES) return SC_LOG_W("Add Module To ModList", "Max Modules Reached (%d)", MAX_EXT_MODULES);
  for(uint8_t i = 0; i < mcfg.ModCnt; i++) {
    if(strcmp(mcfg.ModList[i].ModSN, sn) == 0) return SC_LOG_W("Add Module To ModList", "Module Already Exists: %s", sn);
  }
  strlcpy(mcfg.ModList[mcfg.ModCnt].ModSN, sn, sizeof(mcfg.ModList[mcfg.ModCnt].ModSN));
  mcfg.ModList[mcfg.ModCnt].ModIface = port;
  mcfg.ModList[mcfg.ModCnt].ModBusID = generate_dev_bus_id(sn);
  if(ip != NULL && strlen(ip) > 0) strlcpy(mcfg.ModList[mcfg.ModCnt].ModIP, ip, sizeof(mcfg.ModList[mcfg.ModCnt].ModIP));
  if(name != NULL && strlen(name) > 0) strlcpy(mcfg.ModList[mcfg.ModCnt].ModName, name, sizeof(mcfg.ModList[mcfg.ModCnt].ModName));
  mcfg.ModList[mcfg.ModCnt].ModFW = fw;
  if(bind_key != NULL && strlen(bind_key) > 0) strlcpy(mcfg.ModList[mcfg.ModCnt].ModBindKey, bind_key, sizeof(mcfg.ModList[mcfg.ModCnt].ModBindKey));
  mcfg.ModCnt++;

  Config_Save_NVS("CFG");

  meta_data_t meta_data   = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
  JSON*       module_list = GetModuleList(ALL_MODULES, "CFG.ModList", 0);
  if(module_list) {
    WS_Send(&meta_data, module_list, LOG_INFO, "Module List", "Add Module To List");
    JSON_Delete(module_list);
  } else SC_LOG_E("Add To ModList", "GetModuleList");
  SC_LOG_D("Add To ModList", "SN: %s | Port: %d | ID: %d | IP: %s | Name: %s | FW: %d | BindKey: %s", sn, port,
           mcfg.ModList[mcfg.ModCnt - 1].ModBusID, ip, name, fw, bind_key);
}

/* Удаление модуля из глобального массива по серийному номеру или ID */
void remove_module_from_list(const char* sn, uint8_t id) {
  for(uint8_t i = 1; i < mcfg.ModCnt; i++) {
    bool match_sn = (sn != NULL && strlen(sn) > 0 && strcmp(mcfg.ModList[i].ModSN, sn) == 0);
    bool match_id = (id != 0xFF && mcfg.ModList[i].ModBusID == id);
    if(match_sn || match_id) {
      /* Сдвигаем оставшиеся элементы и очищаем последний элемент */
      for(uint8_t j = i; mcfg.ModCnt - 1; j++) mcfg.ModList[j] = mcfg.ModList[j + 1];
      memset(&mcfg.ModList[mcfg.ModCnt - 1], 0, sizeof(mod_list_t));
      mcfg.ModCnt--;
      Config_Save_NVS("CFG");
      return;
    }
  }
}

/* Возвращаем список модулей на указанному порту */
JSON* GetModuleList(iface_t port_mask, const char* key, uint8_t percent) {
  JSON* module_list_array = JSON_CreateArray();
  if(!module_list_array) return NULL;
  int module_count = 0;

  /* Добавляем текущий модуль (root), если соответствует маске */
  if(port_mask & IFACE_ROOT_MODULE) {
    JSON* root_device = JSON_CreateObject();
    if(!root_device) {
      JSON_Delete(module_list_array);
      return NULL;
    }
    JSON_AddStringToObject(root_device, "ModSN", mcfg.ModList[0].ModSN);
    JSON_AddNumberToObject(root_device, "ModIface", mcfg.ModList[0].ModIface);
    JSON_AddNumberToObject(root_device, "ModBusID", mcfg.ModList[0].ModBusID);
    JSON_AddStringToObject(root_device, "ModIP", mcfg.ModList[0].ModIP);
    JSON_AddStringToObject(root_device, "ModName", mcfg.ModList[0].ModName);
    JSON_AddNumberToObject(root_device, "VerFW", mcfg.ModList[0].ModFW);
    JSON_AddStringToObject(root_device, "ModBindKey", mcfg.ModList[0].ModBindKey);
    if(strcmp(mcfg.ModSN, mcfg.ModList[0].ModSN) == 0) JSON_AddNumberToObject(root_device, "Progress", percent);
    JSON_AddItemToArray(module_list_array, root_device);
    module_count++;
  }

  /* Добавляем остальные модули */
  for(size_t i = 0; i < mcfg.ModCnt; i++) {
    if(mcfg.ModList[i].ModIface & IFACE_ROOT_MODULE) continue;
    if(port_mask != ALL_MODULES && !(mcfg.ModList[i].ModIface & port_mask)) continue;
    JSON* json_device = JSON_CreateObject();
    if(!json_device) {
      JSON_Delete(module_list_array);
      return NULL;
    }
    JSON_AddStringToObject(json_device, "ModSN", mcfg.ModList[i].ModSN);
    JSON_AddNumberToObject(json_device, "ModIface", mcfg.ModList[i].ModIface);
    JSON_AddNumberToObject(json_device, "ModBusID", mcfg.ModList[i].ModBusID);
    JSON_AddStringToObject(json_device, "ModIP", mcfg.ModList[i].ModIP);
    JSON_AddStringToObject(json_device, "ModName", mcfg.ModList[i].ModName);
    JSON_AddNumberToObject(json_device, "VerFW", mcfg.ModList[i].ModFW);
    JSON_AddStringToObject(json_device, "ModBindKey", mcfg.ModList[i].ModBindKey);
    if(strcmp(mcfg.ModSN, mcfg.ModList[i].ModSN) == 0) JSON_AddNumberToObject(json_device, "Progress", percent);
    JSON_AddItemToArray(module_list_array, json_device);
    module_count++;
  }

  /* Если указан ключ - оборачиваем в объект {"CFG.ModCnt": 1, "key": [{}, ... {}]} */
  if(key) {
    JSON* root = JSON_CreateObject();
    if(root) {
      JSON_AddNumberToObject(root, "CFG.ModCnt", module_count);
      JSON_AddItemToObject(root, key, module_list_array);
      return root;
    }
    JSON_Delete(module_list_array);
    return NULL;
  } else return module_list_array;
}

/* ********************************************************** */
/* Распаковка CBOR массива в структуру mod_list_t */
bool UnpackCBORModInfo(cbor_t* parser, size_t len, mod_list_t* mod) {
  if(!parser || !mod || len < 4) return false;

  /* 1. ModIface (uint8) */
  uint32_t iface;
  if(!cbor_decode_uint(parser, &iface) || iface > UINT8_MAX) return false;
  mod->ModIface = (uint8_t) iface;

  /* 2. ModBusID (uint8) */
  uint32_t bus_id;
  if(!cbor_decode_uint(parser, &bus_id) || bus_id > UINT8_MAX) return false;
  mod->ModBusID = (uint8_t) bus_id;

  /* 3. ModSN (string, до 40 символов) */
  const char* sn_str;
  size_t      sn_len;
  if(!cbor_decode_string(parser, &sn_str, &sn_len) || sn_len >= sizeof(mod->ModSN)) return false;
  memcpy(mod->ModSN, sn_str, sn_len);
  mod->ModSN[sn_len] = '\0';

  /* 4. ModName (string, до 15 символов) */
  const char* name_str;
  size_t      name_len;
  if(!cbor_decode_string(parser, &name_str, &name_len) || name_len >= sizeof(mod->ModName)) return false;
  memcpy(mod->ModName, name_str, name_len);
  mod->ModName[name_len] = '\0';

  /* 5. ModFW (uint32) */
  uint32_t fw;
  if(!cbor_decode_uint(parser, &fw)) return false;
  mod->ModFW = fw;

  return true;
}

/* Получение ModBusID по серийному номеру */
uint8_t get_bus_id_by_sn(const char* sn) {
  if(sn == NULL || strlen(sn) == 0) return 0xFF;
  for(uint8_t i = 0; i < mcfg.ModCnt; i++) {
    if(strcmp(mcfg.ModList[i].ModSN, sn) == 0) return mcfg.ModList[i].ModBusID;
  }
  return 0xFF;
}

/* Получение серийный номер по ModBusID */
const char* get_module_sn_by_bus_id(uint8_t id) {
  for(uint8_t i = 0; i < mcfg.ModCnt; i++) {
    if(mcfg.ModList[i].ModBusID == id && strlen(mcfg.ModList[i].ModSN) > 0) return mcfg.ModList[i].ModSN;
  }
  return NULL;
}

/* Получение DevID по каталогу из серийного номера */
bool get_cat_dev_id_by_sn(char* out_buf, size_t buf_size, const char* dev_sn) {
  if(out_buf == NULL || dev_sn == NULL || buf_size == 0U) {
    SC_LOG_E("get_cat_dev_id_by_sn", "Invalid Params");
    return false;
  }
  const char* separator = strchr(dev_sn, '_');
  if(separator != NULL) {
    size_t len = (size_t) (separator - dev_sn);
    if(len >= buf_size) len = buf_size - 1U;
    memcpy(out_buf, dev_sn, len);
    out_buf[len] = '\0';
  } else strlcpy(out_buf, dev_sn, buf_size);
  return true;
}

/* Получение кода по заголовку и аргументу */
uint16_t dict_find_code(const char* str, const dictionary_mapping_t* map) {
  if(str == NULL || map == NULL) return 0;
  for(size_t i = 0; map[i].arg_str != NULL; i++) {
    if(strcmp(str, map[i].arg_str) == 0) return map[i].code;
  }
  return 0;
}

/* Получение заголовка и аргумента по коду */
const char* dict_find_str(uint16_t code, const dictionary_mapping_t* map) {
  if(map == NULL) return NULL;
  for(size_t i = 0; map[i].arg_str != NULL; i++) {
    if(map[i].code == code) return map[i].arg_str;
  }
  return NULL;
}

/* Определение, кому назначен пакет (если true - пакет для нас) */
bool is_packet_for_us(const char* module_sn) { return strcmp(mcfg.DevSN, module_sn) == 0; }

/* ********************************************************** */
/* ********************************************************** */
/* Функция формирования универсального пакета для WebSocket */
JSON* create_json_data(JSON* parent, const char* key, Option options[], size_t count) {
  JSON* options_array = JSON_CreateArray();
  if(!options_array) {
    SC_LOG_E("create_json_data", "Failed Create Array For %s", key);
    return NULL;
  }
  for(size_t i = 0; i < count; i++) {
    JSON* option_object = JSON_CreateObject();
    if(!option_object) {
      SC_LOG_E("ModCfg", "Failed to Create Object in %s", key);
      JSON_Delete(options_array);
      return NULL;
    }
    JSON_AddStringToObject(option_object, "LogLevel", options[i].log_level ? options[i].log_level : "");
    JSON_AddStringToObject(option_object, "Name", options[i].name ? options[i].name : "");
    if(options[i].timestamp != NULL) JSON_AddStringToObject(option_object, "Timestamp", options[i].timestamp);
    switch(options[i].type) {
      case TYPE_STRING: JSON_AddStringToObject(option_object, "Value", options[i].str_value); break;
      case TYPE_NUMBER: JSON_AddNumberToObject(option_object, "Value", options[i].int_value); break;
      case TYPE_BOOLEAN: JSON_AddBoolToObject(option_object, "Value", options[i].bool_value); break;
      case TYPE_OBJECT:
        JSON* copy = JSON_Duplicate(options[i].json_value);
        JSON_AddItemToObject(option_object, "Value", copy);
        break;
      default: break;
    }
    if(options[i].info != NULL) JSON_AddStringToObject(option_object, "Info", options[i].info);
    JSON_AddItemToArray(options_array, option_object);
  }
  if(!JSON_AddItemToObject(parent, key, options_array)) {
    SC_LOG_E("create_json_data", "Failed Add %s to Root Object", key);
    JSON_Delete(options_array);
    return NULL;
  }
  return options_array;
}

/* Функция для Base64 кодирования в JSON */
JSON* encode_to_base64_json(const uint8_t* data, size_t data_len) {
  if(!data || data_len == 0) return NULL;
  size_t base64_len = ((data_len + 2) / 3) * 4 + 1;
  char*  base64_str = malloc(base64_len);
  if(!base64_str) return NULL;
  size_t output_len = 0;
  int    ret        = mbedtls_base64_encode((unsigned char*) base64_str, base64_len, &output_len, data, data_len);
  JSON*  json_obj   = NULL;
  if(ret == 0) {
    base64_str[output_len] = '\0';
    json_obj               = JSON_CreateObject();
    if(json_obj) { JSON_AddStringToObject(json_obj, "base64", base64_str); }
  }
  free(base64_str);
  return json_obj;
}

/* Кодирование данных в строку Base64 */
char* encode_to_base64_string(const uint8_t* data, size_t data_len) {
  if(!data || data_len == 0) return NULL;
  size_t base64_len = ((data_len + 2) / 3) * 4 + 1;
  char*  base64_str = malloc(base64_len);
  if(!base64_str) return NULL;
  size_t output_len = 0;
  int    ret        = mbedtls_base64_encode((unsigned char*) base64_str, base64_len, &output_len, data, data_len);
  if(ret != 0) {
    free(base64_str);
    return NULL;
  }
  base64_str[output_len] = '\0';
  return base64_str;
}

/* ********************************************************** */
/* Получение JSON объекта из строки value для дальнейшей обработки */
JSON* GetRootData(const char* value) {
  JSON* root = JSON_Parse(value);
  if(root) return root;
  else return NULL;
}