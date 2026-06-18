/* components/utilities/poe_canfd/poe_canfd.c */
#include "poe_canfd.h"

#include <freertos/FreeRTOS.h>
#include <mbedtls/base64.h>
#include <string.h>

#include "CANFD_Driver.h"
#include "api_service.h"
#include "common.h"
#include "module_service.h"
#include "system_console.h"

/* ********************************************************** */
#define MAX_CANFD_DEVICE   10
#define MAX_VALUE_LENGTH   1024
#define CANFD_TIMEOUT_MS   1000
#define MAX_PARAMS_PER_CMD 8

/* ********************************************************** */
/* Структура для сборки пакета */
typedef struct {
  uint32_t key;         /* Ключ для быстрой идентификации пакета */
  uint8_t  h_code;      /* Код заголовка */
  uint16_t a_code;      /* Код аргумента */
  uint8_t* data;        /* Данные пакета */
  size_t   data_len;    /* Текущая длина */
  uint32_t last_update; /* Время последнего обновления (tick count) */
} canfd_packet_t;

/* Единый массив для всех пакетов */
static canfd_packet_t    packet_store[MAX_CANFD_DEVICE] = {0};
static SemaphoreHandle_t packet_mutex;

typedef struct {
  const uint8_t* data;
  size_t         len;
} protocol_blob_t;

/* ********************************************************** */
/* Обработка входящего CAN FD фрейма */
void CANFD_DataProcess(uint32_t id, uint8_t dlc, uint8_t* rxData) {
  /* Разбор идентификатора */
  uint8_t         is_last_frame = (id >> 10) & 0x01; /* 0bx__________ Полный пакета - 11 (1 Бит) */
  uint32_t        key           = id & 0b01111111111;
  canfd_packet_t* packet        = NULL;

  /* Ищем существующий пакет */
  for(int i = 0; i < MAX_CANFD_DEVICE; i++) {
    if(packet_store[i].key == key) {
      packet = &packet_store[i];
      break;
    }
  }

  /* Если не нашли - ищем свободный слот */
  if(!packet) {
    for(int i = 0; i < MAX_CANFD_DEVICE; i++) {
      if(packet_store[i].key == 0) {
        packet = &packet_store[i];
        memset(packet, 0, sizeof(canfd_packet_t));
        packet->key      = key;
        packet->h_code   = 0;
        packet->a_code   = 0;
        packet->data     = NULL;
        packet->data_len = 0;
        break;
      }
    }
  }
  if(!packet) return SC_LOG_W("CANFD POE", "No Free Slots");

  /* Обновляем время */
  packet->last_update = xTaskGetTickCount();

  /* Обычный фрейм с данными */
  if(!rxData) return SC_LOG_E("CANFD POE", "NULL Data Pointer");

  /* Выделяем/расширяем память БЕЗ data_capacity */
  uint8_t* new_data = realloc(packet->data, packet->data_len + dlc);
  if(!new_data) {
    SC_LOG_E("CANFD POE", "Alloc Failed, Len: %zu", packet->data_len + dlc);
    free(packet->data);
    memset(packet, 0, sizeof(canfd_packet_t));
    return;
  }
  packet->data = new_data;
  memcpy(packet->data + packet->data_len, rxData, dlc);
  packet->data_len += dlc;

  /* Если последний фрейм - обрабатываем полный пакет */
  if(is_last_frame) {
    Print_HEX("is_last", packet->data, packet->data_len);

    cbor_t parser;
    cbor_decoder_poe_init(&parser, packet->data, packet->data_len);

    size_t map_count;
    if(!cbor_decode_map_start(&parser, &map_count) || map_count == 0) return;

    uint8_t param_buffer[MAX_PARAMS_PER_CMD * 8];
    for(size_t i = 0; i < map_count; i++) {
      /* Читаем target_bus_id (ключ map) */
      uint32_t target_bus_id;
      if(!cbor_decode_uint(&parser, &target_bus_id) || target_bus_id > UINT16_MAX) return SC_LOG_W("Module Parse", "Failed to decode target_bus_id");

      if(target_bus_id != mcfg.ModList[0].ModBusID && target_bus_id != 0xFF) return;
      SC_LOG_I("CANFD POE", "Map count: %d", map_count);

      /* Читаем массив команды */
      size_t array_count;
      if(!cbor_decode_array_start(&parser, &array_count) || array_count < 2) return SC_LOG_W("Module Parse", "Invalid command array");

      /* Читаем return_bus_id */
      uint32_t return_bus_id;
      if(!cbor_decode_uint(&parser, &return_bus_id) || return_bus_id > UINT16_MAX) return SC_LOG_W("Module Parse", "Failed to decode return_bus_id");
      SC_LOG_I("CANFD POE", "Received Command from bus_id: %d", return_bus_id);

      /* Читаем HA */
      uint32_t ha_raw;
      if(!cbor_decode_uint(&parser, &ha_raw) || ha_raw > UINT16_MAX) return SC_LOG_W("Module Parse", "Failed to decode HA");

      uint16_t ha = ha_raw;

      SC_LOG_I("CANFD POE", "  Header: %s, Argument: %s", dict_find_str(GET_HEADER(ha), header_map), dict_find_str(GET_ARG(ha), argument_map));

      meta_data_t meta_data = {
          .module_sn = mcfg.DevSN,
          .h_code    = GET_HEADER(ha),
          .a_code    = GET_ARG(ha),
          .format    = CBOR_FORMAT,
          .len       = (uint16_t) (packet->data_len),
          .TrgBusID  = target_bus_id,
          .RetBusID  = return_bus_id,
      };
      if(ha != 0) {
        switch(meta_data.h_code) {
          case 0: Parser_GET(IFACE_CANFD_PORT, &meta_data, &parser); break;
          case 1: Parser_SET(IFACE_CANFD_PORT, &meta_data, &parser); break;
          case 2: Parser_OK(IFACE_CANFD_PORT, &meta_data, &parser); break;
          case 3: Parser_ER(IFACE_CANFD_PORT, &meta_data, &parser); break;
          default: SC_LOG_W("CANFD POE", "Unknown Header"); break;
        }
      } else SC_LOG_W("CANFD POE", "Unknown Argument");



      /* Выводим информацию о полученной команде */
      // SC_LOG_I("Protocol_ParsePacket", "Received Command from bus_id: %d", bus_id);
      // SC_LOG_I("Module", "  Header: %s, Argument: %s", dict_find_str(GET_HEADER(ha.raw), header_map), dict_find_str(GET_ARG(ha.raw),
      // argument_map)); if(meta.len > 0) Print_HEX("send_motion_commands TX", param_buffer, meta.len);

      /* Передаем в обработчик */
      // Process_Command(real->virtual_module, ha, &meta, param_buffer);
    }

    /* Маршрутизация по заголовку */
    // SC_LOG_D("CANFD POE", "Data Frame, H: %d | A: %d | From: %d", h_code, a_code, return_id);
    // const char* module_sn = get_module_sn_by_bus_id(return_id);
    // if(module_sn == NULL) {
    //   module_sn = mcfg.DevSN;
    //   SC_LOG_W("CANFD POE", "ModSN Not Found, Use DevSN");
    // }
    // meta_data_t meta_data = {.module_sn = mcfg.DevSN, .a_code = a_code, .h_code = h_code, .TrgBusID = target_id, .RetBusID = return_id};
    // if(a_code != 0) {
    //   switch(h_code) {
    //     case H_GET: Parser_GET(IFACE_CANFD_PORT, &meta_data, (void*) packet->data); break;
    //     case H_SET: Parser_SET(IFACE_CANFD_PORT, &meta_data, (void*) packet->data); break;
    //     case H_OK: Parser_OK(IFACE_CANFD_PORT, &meta_data, (void*) packet->data); break;
    //     case H_ER: Parser_ER(IFACE_CANFD_PORT, &meta_data, (void*) packet->data); break;
    //     default: SC_LOG_W("CANFD", "Unknown Header"); break;
    //   }
    // } else SC_LOG_W("CANFD POE", "Unknown Argument");
  }

  /* Очищаем пакет если это был последний фрейм */
  if(is_last_frame) {
    if(packet->data) free(packet->data);
    memset(packet, 0, sizeof(canfd_packet_t));
  }
}


/* ********************************************************** */
/* Передача пакета в CAN FD */
void CAN_FD_Send(meta_data_t* meta_data, JSON* value) {
  /* Отправка команды на реальный модуль */
  protocol_command_t cmd = {
      .target_bus_id = meta_data->TrgBusID,  // ID мотора на шине
      .return_bus_id = meta_data->RetBusID,
      .ha            = MAKE_HA(meta_data->h_code, meta_data->a_code),
  };

  uint8_t buffer[256];
  size_t  len = Module_BuildPacket(&cmd, 1, buffer, sizeof(buffer));
  Print_HEX("CAN_FD_Send", buffer, len);
  int       random_num = generate_random_int(0, 1023);
  uint16_t  base_id    = random_num & 0b01111111111;
  esp_err_t err        = CANFD_Transmit(base_id, (uint8_t*) (buffer), len);
  if(err != ESP_OK) { SC_LOG_E("CAN_FD_Send", "Tx Error: %s", esp_err_to_name(err)); }

  /* Валидация входных данных */
  // if(!JSON_IsObject(value)) return SC_LOG_E("CANFD Send", "Invalid Input Data");

  /* Получаем коды заголовка и аргумента */
  // const uint8_t  h_code     = meta_data->h_code;
  // const uint16_t a_code     = meta_data->a_code;
  // uint8_t        trg_bus_id = meta_data->TrgBusID;
  // uint8_t        ret_bus_id = meta_data->RetBusID;
  // if(a_code == 0) return SC_LOG_W("CANFD Send", "Unknown Argument");

  // /* Определяем, является ли это ответом на чей-то запрос */
  // bool is_response = (h_code == H_OK || h_code == H_ER);

  // /* Если это ответ, ищем кому отвечаем в packet_store */
  // if(is_response) {
  //   uint32_t search_key = ((uint32_t) H_GET << 26) | ((uint32_t) a_code << 16) | ((uint32_t) trg_bus_id << 8) | ret_bus_id;
  //   for(int i = 0; i < MAX_CANFD_DEVICE; i++) {
  //     if(packet_store[i].key == search_key) {
  //       /* Нашли оригинальный запрос - отвечаем отправителю */
  //       // trg_bus_id = packet_store[i].ret_bus_id; /* Отвечаем тому, кто спрашивал */

  //       /* Очищаем запрос после ответа */
  //       if(packet_store[i].data) free(packet_store[i].data);
  //       memset(&packet_store[i], 0, sizeof(canfd_packet_t));
  //       break;
  //     }
  //   }
  // }

  /* Формируем ID сообщения */
  // uint32_t base_id = ((uint32_t) h_code << 26) | ((uint32_t) a_code << 16) | ((uint32_t) trg_bus_id << 8) | ret_bus_id;
  /* cbor */
  // {
  //   size_t   cbor_len;
  //   uint8_t* cbor_data = JSON_to_CBOR(value, &cbor_len);
  //   if(!cbor_data) {
  //     JSON_Delete(value);
  //     return SC_LOG_E("CANFD Send", "Failed JSON_to_CBOR");
  //   }

  //   char* json_str = JSON_Print(value);
  //   if(json_str) {
  //     SC_LOG_I("json_cbor", "Original JSON: %s", json_str);
  //     free(json_str);
  //   } else return SC_LOG_E("json_cbor", "Failed Print JSON");

  //   /* Конвертируем CBOR в JSON */
  //   JSON* json_data = CBOR_to_JSON(cbor_data, cbor_len);
  //   if(json_data) {
  //     char* json_str = JSON_Print(json_data);
  //     if(json_str) {
  //       SC_LOG_I("json_cbor", "Reconstr JSON: %s", json_str);
  //       free(json_str);
  //     }
  //     JSON_Delete(json_data);
  //   } else SC_LOG_E("json_cbor", "Failed Rebuild JSON");

  //   CANFD_Transmit(base_id, cbor_data, cbor_len);

  //   free(cbor_data);
  // }
  // /* Обновление с помощью base64 */
  // JSON*    data     = JSON_GetObjectItem(value, "base64");
  // uint16_t data_len = 0;
  // if(JSON_IsType(data, JSON_CHECK_STRING)) {
  //   const char* base64_data = data->value_str;
  //   size_t      base64_len  = strlen(base64_data);
  //   size_t      decoded_len = 0;
  //   int         result      = mbedtls_base64_decode(NULL, 0, &decoded_len, (const unsigned char*) base64_data, base64_len);
  //   if(result != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) return SC_LOG_E("CANFD Send", "BASE64 Buffer Too Small");
  //   uint8_t* decoded_buffer = (uint8_t*) malloc(decoded_len);
  //   if(!decoded_buffer) return SC_LOG_E("CANFD Send", "BASE64 Failed Memory Allocation");
  //   size_t actual_decoded_len = 0;
  //   result = mbedtls_base64_decode(decoded_buffer, decoded_len, &actual_decoded_len, (const unsigned char*) base64_data, base64_len);
  //   if(result != 0) {
  //     free(decoded_buffer);
  //     return SC_LOG_E("CANFD Send", "BASE64 Decode Error");
  //   }
  //   esp_err_t err = CANFD_Transmit(base_id, (uint8_t*) (decoded_buffer), actual_decoded_len);
  //   if(err != ESP_OK) { SC_LOG_E("CANFD Send", "Tx Error: %s", esp_err_to_name(err)); }
  //   if(decoded_buffer) free(decoded_buffer);
  // } else {
  //   esp_err_t err = CANFD_Transmit(base_id, NULL, 0);
  // }


  // /* Конвертируем JSON в строку и отправляем */
  // char* json_str = JSON_Print(value);
  // if(!json_str) return SC_LOG_E("CANFD Send", "JSON to String Failed");
  // size_t    data_len = strlen(json_str);
  // esp_err_t err      = CANFD_Transmit(base_id, (uint8_t*) (json_str), data_len);
  // if(err != ESP_OK) { SC_LOG_E("CANFD Send", "Tx Error: %s", esp_err_to_name(err)); }
  // if(json_str) free(json_str);
}


/* Отправка запроса (может понадобиться) */
void CAN_FD_Send_Request(const char* argument, uint8_t target_id) {
  JSON* root = JSON_CreateObject();
  if(!root) return;
  JSON_AddNumberToObject(root, "TrgBusID", target_id);
  JSON_AddNumberToObject(root, "RetBusID", mcfg.TrgBusID);
  JSON_AddStringToObject(root, "Payload", "{}");
  // CAN_FD_Send("GET", argument, root);
  JSON_Delete(root);
}

/* Отправка ответа (может понадобиться) */
void CAN_FD_Send_Response(const char* argument, uint8_t target_id, const char* payload) {
  JSON* root = JSON_CreateObject();
  if(!root) return;
  JSON_AddNumberToObject(root, "TrgBusID", target_id);
  JSON_AddNumberToObject(root, "RetBusID", mcfg.TrgBusID);
  JSON_AddStringToObject(root, "Payload", payload ? payload : "{}");
  // CAN_FD_Send("OK!", argument, root);
  JSON_Delete(root);
}

/* ********************************************************** */
/* Задача очистки устаревших пакетов */
static void canfd_cleanup_task(void* arg) {
  while(1) {
    if(xSemaphoreTake(packet_mutex, portMAX_DELAY) == pdTRUE) {
      uint32_t now = xTaskGetTickCount();
      for(int i = 0; i < MAX_CANFD_DEVICE; i++) {
        if(packet_store[i].key == 0) continue;
        if((now - packet_store[i].last_update) > pdMS_TO_TICKS(CANFD_TIMEOUT_MS)) {
          SC_LOG_D("CANFD Cleanup", "Timeout, Key: %d", packet_store[i].key);
          if(packet_store[i].data) {
            free(packet_store[i].data);
            packet_store[i].data = NULL;
          }
          memset(&packet_store[i], 0, sizeof(canfd_packet_t));
        }
      }
      xSemaphoreGive(packet_mutex);
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }

  SC_LOG_E("CANFD Cleanup", "Task Stopped");
  vTaskDelete(NULL);
}

/* Инициализация протокола POE-CANFD */
void Init_POE_CANFD(void) {
  /* Инициализация мьютекса */
  packet_mutex = xSemaphoreCreateMutex();

  /* Создаем задачу автоочистки аккумулятора пакетов */
  if(xTaskCreate(canfd_cleanup_task, "CANFD  Cleanup Task", 2048, NULL, 2, NULL) != pdPASS) Fatal_Error("Init CAN FD", "Task Tx Not Created");

  // /* Сканирование шины */
  // meta_data_t meta_data = {.RetBusID = mcfg.DevBusID, .TrgBusID = 0xFF, .h_code = H_GET, .a_code = 32};
  // print_iface(IFACE_CANFD_PORT, &meta_data, NULL, LOG_INFO, "", "");
  // vTaskDelay(pdMS_TO_TICKS(1000));
  /* Отправка команды на реальный модуль */
  uint8_t            buffer[255];
  protocol_command_t cmd = {
      .target_bus_id = 0xFF,
      .return_bus_id = mcfg.DevBusID,
      .ha            = MAKE_HA(H_GET, A_MODULE_INFO),
      .params        = NULL,
  };
  size_t tx_len = Module_BuildBroadcastPacket(&cmd, 0, buffer, sizeof(buffer));
  Print_HEX("Init_POE_CANFD", buffer, tx_len);
  int       random_num = generate_random_int(0, 1023);
  uint16_t  base_id    = random_num & 0b01111111111;
  esp_err_t err        = CANFD_Transmit(base_id, (uint8_t*) (buffer), tx_len);
  if(err != ESP_OK) { SC_LOG_E("app_task", "Tx Error: %s", esp_err_to_name(err)); }

  /* Создаем задачу отправки CAN FD сообщений (для теста) */
  // if(xTaskCreate(Task_CAN_TX, "CAN_TX", 4096, NULL, 5, NULL) != pdPASS) Fatal_Error("Init CAN FD", "Task Tx Not Created");
}
