/* components/core/http_service/udp_service.c */
#include <esp_wifi.h>
#include <lwip/netdb.h>
#include <stddef.h>
#include <string.h>

#include "http_service.h"


/* ********************************************************** */
extern const char*    DEV_ID;
extern const uint32_t DEV_FW;

/* Дескриптор задачи */
TaskHandle_t xHandle_UDP_Manager;

/* ********************************************************** */
/* Задача UDP Task */
static void Task_UDP(void* pvParameters) {
  vTaskSuspend(xHandle_UDP_Manager);

  /* Multicast IP адрес, порт для SSDP и буфер для входящих пакетов */
  const char* MULTICAST_IPV4_ADDR = "239.255.255.250";
  uint16_t    MULTICAST_IPV4_PORT = 1900;

  /* Создание сокета */
  int sock                        = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
  if(sock < 0) {
    SC_LOG_E("UDP Task", "Stopped, Create Socket, err: %d", errno);
    vTaskDelete(NULL);
    return;
  }

  /* Привязка к адресу */
  struct sockaddr_in saddr = {
      .sin_family      = AF_INET,
      .sin_addr.s_addr = htonl(INADDR_ANY),
      .sin_port        = htons(MULTICAST_IPV4_PORT),
  };
  if(bind(sock, (struct sockaddr*) &saddr, sizeof(saddr)) < 0) {
    SC_LOG_E("UDP Task", "Stopped, Bind Socket, err: %d", errno);
    close(sock);
    vTaskDelete(NULL);
    return;
  }

  /* Настройка многоадресной группы */
  struct ip_mreq imreq = {
      .imr_multiaddr.s_addr = inet_addr(MULTICAST_IPV4_ADDR),
      .imr_interface.s_addr = htonl(INADDR_ANY),
  };
  if(setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &imreq, sizeof(imreq)) < 0) {
    SC_LOG_E("UDP Task", "Stopped, Set IP_ADD_MEMBERSHIP, err: %d", errno);
    close(sock);
    vTaskDelete(NULL);
    return;
  }

  /* Настройка адреса для отправки */
  struct sockaddr_in multicast_addr = {
      .sin_family      = AF_INET,
      .sin_addr.s_addr = inet_addr(MULTICAST_IPV4_ADDR),
      .sin_port        = htons(MULTICAST_IPV4_PORT),
  };

  /* Буферы для входящих и исходящих пакетов */
  char rx_buffer[768];
  char tx_buffer[768];

  /* Отправляем пакет NOTIFY, уведомляем всех в сети о себе */
  int notify_length = snprintf(tx_buffer, sizeof(tx_buffer),
                               "NOTIFY * HTTP/1.1\r\n"
                               "HOST: %s:%d\r\n"
                               "CACHE-CONTROL: max-age=1800\r\n"
                               "NT: upnp:rootdevice\r\n"
                               "NTS: ssdp:alive\r\n"
                               "USN: uuid:%s::upnp:rootdevice\r\n"
                               "SERVER: POE-Device/1.0 UPnP/1.1 %s\r\n"
                               "LOCATION: http://%s:80/description.xml\r\n"
                               "Content-Length: 0\r\n\r\n",
                               MULTICAST_IPV4_ADDR, MULTICAST_IPV4_PORT, mcfg.DevSN, DEV_ID, mcfg.StaIP);

  if(notify_length <= 0 || notify_length >= sizeof(tx_buffer) ||
     sendto(sock, tx_buffer, notify_length, 0, (struct sockaddr*) &multicast_addr, sizeof(multicast_addr)) < 0) {
    SC_LOG_E("UDP Task", "Sending Notify Failed, errno: %d", errno);
  }
  tx_buffer[0] = '\0';

  /* Ожидание данных */
  while(1) {
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(sock, &rfds);

    /* Таймаут */
    struct timeval tv;
    tv.tv_sec  = 60;
    tv.tv_usec = 0;
    int s      = select(sock + 1, &rfds, NULL, NULL, &tv);

    if(s < 0) {
      SC_LOG_E("UDP Task", "Select Failed: errno: %d", errno);
      continue;
    }

    /* Получили данные */
    else if(s > 0 && FD_ISSET(sock, &rfds)) {
      memset(rx_buffer, 0, sizeof(rx_buffer));
      struct sockaddr_storage raddr;
      socklen_t               socklen = sizeof(raddr);
      int                     len     = recvfrom(sock, rx_buffer, sizeof(rx_buffer) - 1, 0, (struct sockaddr*) &raddr, &socklen);
      if(len < 0) {
        SC_LOG_E("UDP Task", "Recvfrom Failed: errno: %d", errno);
        continue;
      }

      rx_buffer[len] = '\0';

      /* Пришел запрос M-SEARCH от наших устройств, отвечаем с данными */
      if(strstr(rx_buffer, "M-SEARCH * HTTP") != NULL && strstr(rx_buffer, "ST: POE-Device") != NULL) {
        /* Формируем строку JSON с полезными данными */
        char   payload[128];
        size_t payload_len =
            snprintf(payload, sizeof(payload), "{\"DevSN\":\"%s\",\"DevName\":\"%s\",\"DevFW\":%ld}", mcfg.DevSN, mcfg.DevName, DEV_FW);
        if(payload_len > 0 && payload_len < sizeof(payload)) {
          /* Формирование и отправка ответа на поиск устройства */
          int msg_len = snprintf(tx_buffer, sizeof(tx_buffer),
                                 "HTTP/1.1 200 OK\r\n"
                                 "CACHE-CONTROL: max-age=600\r\n"
                                 "ST: POE-Device\r\n"
                                 "USN: uuid:%s::POE-Device\r\n"
                                 "SERVER: POE-Device-%s/1.0 UPnP/1.1\r\n"
                                 "LOCATION: http://%s:80/description.xml\r\n"
                                 "Content-Type: application/json\r\n"
                                 "Content-Length: %zu\r\n\r\n"
                                 "%s",
                                 mcfg.DevSN, DEV_ID, mcfg.StaIP, payload_len, payload);
          if(msg_len < 0 || msg_len >= sizeof(tx_buffer)) SC_LOG_E("UDP Task", "Message Length");
          else if(sendto(sock, tx_buffer, msg_len, 0, (struct sockaddr*) &raddr, socklen) < 0) SC_LOG_E("UDP Task", "Sending Response");
          tx_buffer[0] = '\0';
        }
      }

      /* Пришел общий запрос M-SEARCH (отвечаем по стандарту) */
      else if(strstr(rx_buffer, "M-SEARCH * HTTP") != NULL) {
        int msg_len = snprintf(tx_buffer, sizeof(tx_buffer),
                               "HTTP/1.1 200 OK\r\n"
                               "CACHE-CONTROL: max-age=600\r\n"
                               "ST: upnp:rootdevice\r\n"
                               "USN: uuid:%s::POE-Device\r\n"
                               "SERVER: POE-Device/1.0 UPnP/1.1\r\n"
                               "LOCATION: http://%s:80/description.xml\r\n"
                               "Content-Type: text/xml; charset=\"utf-8\"\r\n"
                               "Content-Length: 0\r\n\r\n",
                               mcfg.DevSN, mcfg.StaIP);
        if(msg_len < 0 || msg_len >= sizeof(tx_buffer)) SC_LOG_E("UDP Task", "Message Length");
        else if(sendto(sock, tx_buffer, msg_len, 0, (struct sockaddr*) &raddr, socklen) < 0) SC_LOG_E("UDP Task", "Sending General Response");
        tx_buffer[0] = '\0';
      }

      /* Пришел ответ от устройства, подобно нашему, получаем полезные данные */
      else if(strstr(rx_buffer, "HTTP/1.1 200 OK") != NULL && strstr(rx_buffer, "SERVER: POE-Device-") != NULL) {
        char        device_data[128] = {0};
        int         content_length   = 0;
        const char* length_str       = strstr(rx_buffer, "Content-Length: ");
        if(length_str) {
          length_str += strlen("Content-Length: ");
          content_length = atoi(length_str);
          if(content_length > sizeof(device_data) - 1) {
            SC_LOG_E("UDP Task", "Device Data Overflow");
            continue;
          }
        }
        const char* start = strstr(rx_buffer, "\r\n\r\n");
        if(start) {
          start += strlen("\r\n\r\n");
          int device_data_length = snprintf(device_data, sizeof(device_data), "%.*s", content_length, start);
          if(device_data_length > 0 && device_data_length < sizeof(device_data)) {
            JSON* root = JSON_Parse(device_data);
            if(root) {
              char source_addr[32] = {0};
              if(raddr.ss_family == AF_INET) inet_ntoa_r(((struct sockaddr_in*) &raddr)->sin_addr, source_addr, sizeof(source_addr) - 1);
              JSON* dev_sn   = JSON_GetObjectItem(root, "DevSN");
              JSON* dev_name = JSON_GetObjectItem(root, "DevName");
              JSON* dev_fw   = JSON_GetObjectItem(root, "DevFW");
              if(JSON_IsType(dev_sn, JSON_CHECK_STRING) && strlen(dev_sn->value_str) == 40 && JSON_IsType(dev_name, JSON_CHECK_STRING) &&
                 JSON_IsType(dev_fw, JSON_CHECK_NUMBER)) {
                update_module_list(IFACE_NETWORK_MODULE, source_addr, dev_sn->value_str, dev_name->value_str, dev_fw->value_num, NULL);
              } else SC_LOG_E("UDP Task", "Invalid JSON Structure");
              JSON_Delete(root);
            } else SC_LOG_E("UDP Task", "Failed to Parse JSON");
          }
        }
      }

      /* Ни один из обработчиков не сработал */
      else {
        continue;
      }
    }

    /* Нет входящих данных, отправляем запрос на поиск своих устройств */
    else {
      int req_len = snprintf(tx_buffer, sizeof(tx_buffer),
                             "M-SEARCH * HTTP/1.1\r\n"
                             "Host: %s:%d\r\n"
                             "Man: \"ssdp:discover\"\r\n"
                             "MX: 3\r\n"
                             "ST: POE-Device\r\n\r\n",
                             MULTICAST_IPV4_ADDR, MULTICAST_IPV4_PORT);
      if(req_len <= 0 || req_len >= sizeof(tx_buffer) ||
         sendto(sock, tx_buffer, req_len, 0, (struct sockaddr*) &multicast_addr, sizeof(multicast_addr)) < 0) {
        SC_LOG_E("UDP Task", "Sending M-SEARCH Failed, errno: %d", errno);
      }
      tx_buffer[0] = '\0';
    }
  }

  shutdown(sock, 0);
  close(sock);
  SC_LOG_E("UDP Task", "Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* Остановка UDP Менеджера */
static void disconnect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  vTaskSuspend(xHandle_UDP_Manager);
  SC_LOG_D("UDP Suspend", "");
}

/* Запуск UDP Менеджера */
static void connect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  vTaskResume(xHandle_UDP_Manager);
  SC_LOG_D("UDP Resume", "");
}

/* Инициализация UDP Сервера */
void Init_UDP_Service(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size < 2048) Fatal_Error("Init UDP", "Invalid Input Data");

  /* Регистрируем обработчики событий */
  esp_err_t err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_STOP, &disconnect_handler, NULL);
  if(err != ESP_OK) Fatal_Error("UDP PreInit", "Event Registration STA Stop");
  err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &disconnect_handler, NULL);
  if(err != ESP_OK) Fatal_Error("UDP PreInit", "Event Registration STA Disconnected");
  err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &connect_handler, NULL);
  if(err != ESP_OK) Fatal_Error("UDP PreInit", "Event Registration STA Got IP Address");

  /* Запускаем задачу */
  if(xTaskCreate(Task_UDP, "UDP Task", task_size, NULL, priority, &xHandle_UDP_Manager) != pdPASS) Fatal_Error("UDP PreInit", "Task Not Started");
  SC_LOG_I("Init UDP", "");
}


/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
// HTTP/1.1 200 OK\r\n
// CACHE-CONTROL: max-age=600\r\n
// ST: POE-Device\r\n
// USN: uuid:10.00.000-00_0000AC670000B22B00007428:3E::POE-Device\r\n
// EXT: \r\n
// SERVER: POE-Device/1.0 UPnP/1.1 FFFF\r\n
// LOCATION: http://192.168.83.50:80/description.xml\r\n
// Content-Type: application/json\r\n
// Content-Length: 85\r\n\r\n
// {"DevSN":"10.00.000-00_0000AC670000B22B00007428:3E","DevName":"WiFi-Gateway-50","DevFW":158}
//
// NOTIFY * HTTP/1.1\r\n
// HOST: 239.255.255.250:1900\r\n
// CACHE-CONTROL: max-age=1800\r\n
// NT: upnp:rootdevice\r\n
// NTS: ssdp:alive\r\n
// USN: uuid:10.00.000-00_0000AC670000B22B00007428:3E::upnp:rootdevice\r\n
// SERVER: POE-Device/1.0 UPnP/1.1 FFFF\r\n
// LOCATION: http://192.168.83.51:80/description.xml\r\n
// Content-Type: application/json\r\n
// Content-Length: 85\r\n\r\n
// {"DevSN":"10.00.000-00_0000AC670000B22B00007428:3E","DevName":"WiFi-Gateway-51","DevFW":98}
/* ********************************************************** */
