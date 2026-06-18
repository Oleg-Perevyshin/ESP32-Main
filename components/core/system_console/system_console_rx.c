/* components/core/system_console/system_console_rx.c */
#include <driver/uart.h>
#include <driver/usb_serial_jtag.h>
#include <freertos/FreeRTOS.h>

#include "api_service.h"
#include "config_service.h"
#include "dictionary.h"
#include "system_console.h"


#define SC_RX_BUF_SIZE   2048
#define SC_RX_TIMEOUT_MS 100 /* Время накомпления данных */
#define SC_RX_H_SIZE     3
#define SC_RX_A_SIZE     64
#define SC_RX_VAL_SIZE   (SC_RX_BUF_SIZE - SC_RX_H_SIZE - SC_RX_A_SIZE - 16)

/* Состояние RX компонента */
static struct {
  bool           init;
  TaskHandle_t   task;
  sc_interface_t iface;
  uint8_t        buffer[SC_RX_BUF_SIZE];
  size_t         len;
  uint32_t       start_tick;
  bool           in_packet;
} SC_Rx = {0};

/* ********************************************************** */
/* Задача приема */
static void sc_rx_task(void* arg) {
  while(1) {
    /* Читаем данные */
    size_t free_space = sizeof(SC_Rx.buffer) - SC_Rx.len;
    if(free_space == 0) {
      SC_LOG_E("SC_Rx Task", "Buffer Full, Reset");
      SC_Rx.len       = 0;
      SC_Rx.in_packet = false;
      free_space      = sizeof(SC_Rx.buffer);
    }

    size_t bytes_read = 0;
    if(SC_Rx.iface == SC_IFACE_UART) {
      bytes_read = uart_read_bytes(SC_UART_NUM, SC_Rx.buffer + SC_Rx.len, free_space, pdMS_TO_TICKS(10));
    }
#ifdef SOC_USB_SERIAL_JTAG_SUPPORTED
    else if(SC_Rx.iface == SC_IFACE_USB) {
      bytes_read = usb_serial_jtag_read_bytes(SC_Rx.buffer + SC_Rx.len, free_space, pdMS_TO_TICKS(10));
    }
#endif

    if(bytes_read > 0) { SC_Rx.len += bytes_read; }

    /* Поиск начала пакета если не в пакете */
    if(!SC_Rx.in_packet && SC_Rx.len > 0) {
      uint8_t* soh = memchr(SC_Rx.buffer, SC_SOH, SC_Rx.len);
      if(soh) {
        size_t offset = soh - SC_Rx.buffer;
        if(offset > 0) {
          memmove(SC_Rx.buffer, soh, SC_Rx.len - offset);
          SC_Rx.len -= offset;
        }
        SC_Rx.in_packet  = true;
        SC_Rx.start_tick = xTaskGetTickCount();
      } else {
        SC_Rx.len       = 0;
        SC_Rx.in_packet = false;
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }
    }

    /* Поиск конца пакета если в пакете */
    if(SC_Rx.in_packet) {
      uint8_t* eot = memchr(SC_Rx.buffer + 1, SC_EOT, SC_Rx.len - 1);
      if(!eot) {
        /* Проверка таймаута */
        uint32_t elapsed = xTaskGetTickCount() - SC_Rx.start_tick;
        if(elapsed > pdMS_TO_TICKS(SC_RX_TIMEOUT_MS)) {
          SC_LOG_W("SC_Rx Task", "Timeout, Discarding %d Bytes", SC_Rx.len);
          SC_Rx.len       = 0;
          SC_Rx.in_packet = false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }

      /* Нашли полный пакет */
      size_t pkt_len = (eot - SC_Rx.buffer) + 1;

      /* Поиск разделителей */
      uint8_t* us    = memchr(SC_Rx.buffer + 1, SC_US, pkt_len - 1);
      if(!us) goto next_packet;

      uint8_t* stx = memchr(us + 1, SC_STX, pkt_len - (us - SC_Rx.buffer) - 1);
      if(!stx) goto next_packet;

      uint8_t* etx = memchr(stx + 1, SC_ETX, pkt_len - (stx - SC_Rx.buffer) - 1);
      if(!etx) goto next_packet;

      /* Длины полей */
      size_t hdr_len = us - (SC_Rx.buffer + 1);
      size_t arg_len = stx - (us + 1);
      size_t val_len = etx - (stx + 1);
      size_t crc_len = eot - (etx + 1);

      if(hdr_len != SC_RX_H_SIZE || arg_len < 1 || arg_len >= SC_RX_A_SIZE || val_len < 2 || val_len >= SC_RX_VAL_SIZE || crc_len != 2) {
        SC_LOG_W("SC_Rx Task", "Invalid Field Lengths");
        goto next_packet;
      }

      /* Копируем поля */
      char header[SC_RX_H_SIZE + 1] = {0};
      char argument[SC_RX_A_SIZE]   = {0};
      char crc_str[3]               = {0};

      memcpy(header, SC_Rx.buffer + 1, hdr_len);
      memcpy(argument, us + 1, arg_len);
      memcpy(crc_str, etx + 1, crc_len);

      /* Проверка CRC */
      uint8_t crc_calc = 0;
      crc_calc         = get_crc8_espidf(crc_calc, (uint8_t*) header, hdr_len);
      crc_calc         = get_crc8_espidf(crc_calc, (uint8_t*) argument, arg_len);
      crc_calc         = get_crc8_espidf(crc_calc, stx + 1, val_len);

      uint8_t crc_recv = (uint8_t) strtol(crc_str, NULL, 16);

      if(crc_recv != crc_calc) {
        SC_LOG_W("SC_Rx Task", "CRC Mismatch");
        goto next_packet;
      }

      /* Поиск кодов */
      api_header_t   h_code = dict_find_code(header, header_map);
      api_argument_t a_code = dict_find_code(argument, argument_map);

      if(a_code == 0) {
        SC_LOG_W("SC_Rx Task", "Unknown Argument: %s", argument);
        goto next_packet;
      }

      /* Парсинг JSON */
      char* val_str = malloc(val_len + 1);
      if(val_str) {
        memcpy(val_str, stx + 1, val_len);
        val_str[val_len] = '\0';
        JSON* root       = JSON_Parse(val_str);
        if(root) {
          const char* target_sn = NULL;
          JSON*       dev_sn    = JSON_GetObjectItem(root, "DevSN");
          if(JSON_IsType(dev_sn, JSON_CHECK_STRING)) target_sn = dev_sn->value_str;
          JSON* module_sn = JSON_GetObjectItem(root, "ModSN");
          if(JSON_IsType(module_sn, JSON_CHECK_STRING)) target_sn = module_sn->value_str;
          if(!validate_serial_number(target_sn)) target_sn = mcfg.DevSN;
          meta_data_t meta = {
              .module_sn = target_sn,
              .a_code    = a_code,
              .h_code    = h_code,
          };
          switch(h_code) {
            case H_GET: Parser_GET(IFACE_SC, &meta, val_str); break;
            case H_SET: Parser_SET(IFACE_SC, &meta, val_str); break;
            case H_OK: Parser_OK(IFACE_SC, &meta, val_str); break;
            case H_ER: Parser_ER(IFACE_SC, &meta, val_str); break;
            default: break;
          }
          JSON_Delete(root);
        }
        free(val_str);
      }

    next_packet:
      /* Удаляем обработанный пакет */
      size_t remaining = SC_Rx.len - pkt_len;
      if(remaining > 0) {
        memmove(SC_Rx.buffer, SC_Rx.buffer + pkt_len, remaining);
        SC_Rx.len       = remaining;
        SC_Rx.in_packet = (SC_Rx.buffer[0] == SC_SOH);
        if(SC_Rx.in_packet) SC_Rx.start_tick = xTaskGetTickCount();
      } else {
        SC_Rx.len       = 0;
        SC_Rx.in_packet = false;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }

  SC_LOG_E("SC_Rx Task", "Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Инициализация */
void Init_SC_Rx(sc_interface_t iface, uint8_t priority, size_t stack_size) {
  /* Проверка повторной инициализации */
  if(SC_Rx.init) return SC_LOG_W("Init SC-Rx", "Interface Already Init");

  /* Валидация параметров */
  if(priority > configMAX_PRIORITIES - 1 || stack_size < 2048) Fatal_Error("Init SC-Rx", "Invalid Init Params");

  /* Инициализация интерфейса */
  SC_Rx.iface = iface;
  if(iface == SC_IFACE_NONE) return SC_LOG_E("Init SC-Rx", "Interface Not Specified");
  SC_Rx.len       = 0;
  SC_Rx.in_packet = false;

  /* Создаем задачу */
  // if(xTaskCreate(sc_rx_task, "sc_rx", stack_size, NULL, priority, &SC_Rx.task) != pdPASS) Fatal_Error("Init SC-Rx", "Failed Creation Tasks");
  if(xTaskCreatePinnedToCore(sc_rx_task, "sc_rx", stack_size, NULL, priority, &SC_Rx.task, 1) != pdPASS)
    Fatal_Error("Init SC-Rx", "Failed Creation Tasks");

  SC_Rx.init = true;
  SC_LOG_I("Init SC-Rx", "");
}
