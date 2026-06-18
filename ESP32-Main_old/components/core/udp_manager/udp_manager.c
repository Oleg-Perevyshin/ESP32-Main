/* components/udp_manager/udp_manager.c */

#include "udp_manager.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_UDP_MANAGER)

#include <cJSON.h>
#include <esp_wifi.h>
#include <lwip/netdb.h>

#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/system_console/system_console.h"


/* ********************************************************** */
/* Глобальный массив устройств */
found_device_t devices[MAX_DEVICES];
uint8_t        device_count = 0;


/* ********************************************************** */
/* Дескриптор задачи */
TaskHandle_t xHandle_UDP_Manager;


/* ********************************************************** */
/* Добавление устройства в  */
static void add_device(const char* devip, const char* devsn, const char* devname, const char* devtag) {
  if(validate_DevSN(devsn) == false) {
    DEBUG_PRINT(LOG_ERROR, "UDP Add Device", "Invalid Serial Number");
    return;
  }

  for(int i = 0; i < device_count; ++i) {
    if(strcmp(devices[i].DevSN, devsn) == 0) {
      /* Устройство есть в списке - обновляем */
      snprintf(devices[i].DevIP, sizeof(devices[i].DevIP), "%s", devip);
      snprintf(devices[i].DevName, sizeof(devices[i].DevName), "%s", devname);
      snprintf(devices[i].DevTag, sizeof(devices[i].DevTag), "%s", devtag);
      // DEBUG_PRINT(LOG_DEBUG, "Update Device List", "DevSN: %s", devices[i].DevSN);
      return;
    }
  }

  /* Найдено новое устройство - добавляем */
  if(device_count < MAX_DEVICES) {
    snprintf(devices[device_count].DevIP, sizeof(devices[device_count].DevIP), "%s", devip);
    snprintf(devices[device_count].DevSN, sizeof(devices[device_count].DevSN), "%s", devsn);
    snprintf(devices[device_count].DevName, sizeof(devices[device_count].DevName), "%s", devname);
    snprintf(devices[device_count].DevTag, sizeof(devices[device_count].DevTag), "%s", devtag);
    // DEBUG_PRINT(LOG_DEBUG, "Add Device to List", "DevSN: %s", devices[device_count].DevSN);
    device_count++;
    return;
  }

  DEBUG_PRINT(LOG_ERROR, "UDP Add Device", "Failed Add or Update Device");
}


/* ********************************************************** */
// HTTP/1.1 200 OK\r\n
// CACHE-CONTROL: max-age=600\r\n
// ST: POE-Device\r\n
// USN: uuid:FFFF-0000AC670000B22B00007D88|AB::POE-Device\r\n
// EXT: \r\n
// SERVER: POE-Device/1.0 UPnP/1.1 FFFF\r\n
// LOCATION: http://192.168.83.50:80/description.xml\r\n
// Content-Type: application/json\r\n
// Content-Length: 85\r\n\r\n
// {"DevSN":"FFFF-0000AC670000B22B00007D88|AB","DevName":"WiFi-Gateway-50","DevTag":"1"}
//
// NOTIFY * HTTP/1.1\r\n
// HOST: 239.255.255.250:1900\r\n
// CACHE-CONTROL: max-age=1800\r\n
// NT: upnp:rootdevice\r\n
// NTS: ssdp:alive\r\n
// USN: uuid:FFFF-0000AC670000B22B00007428|A3::upnp:rootdevice\r\n
// SERVER: POE-Device/1.0 UPnP/1.1 FFFF\r\n
// LOCATION: http://192.168.83.51:80/description.xml\r\n
// Content-Type: application/json\r\n
// Content-Length: 85\r\n\r\n
// {"DevSN":"FFFF-0000AC670000B22B00007428|A3","DevName":"WiFi-Gateway-51","DevTag":"1"}

/* Задача Task UDP */
static void Task_UDP(void* pvParameters) {
  vTaskSuspend(xHandle_UDP_Manager);

  /* IP адрес, порт для SSDP и буфер для входящих пакетов */
  const char* MULTICAST_IPV4_ADDR = "239.255.255.250";
  uint16_t    MULTICAST_IPV4_PORT = 1900;

  /* Буферы для входящих и исходящих пакетов */
  char receive_buffer[768];
  char transmit_buffer[768];

  /* Создание сокета */
  int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
  if(sock < 0) {
    DEBUG_PRINT(LOG_ERROR, "UDP", "Task Stopped, Create Socket, err: %d", errno);
    vTaskDelete(NULL);
    return;
  }

  /* Привязка к адресу */
  struct sockaddr_in saddr = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_ANY), .sin_port = htons(MULTICAST_IPV4_PORT)};
  if(bind(sock, (struct sockaddr*) &saddr, sizeof(saddr)) < 0) {
    DEBUG_PRINT(LOG_ERROR, "UDP", "Task Stopped, Bind Socket, err: %d", errno);
    close(sock);
    vTaskDelete(NULL);
    return;
  }

  /* Настройка многоадресной группы */
  struct ip_mreq imreq = {.imr_multiaddr.s_addr = inet_addr(MULTICAST_IPV4_ADDR), .imr_interface.s_addr = htonl(INADDR_ANY)};
  if(setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &imreq, sizeof(imreq)) < 0) {
    DEBUG_PRINT(LOG_ERROR, "UDP", "Task Stopped, Set IP_ADD_MEMBERSHIP, err: %d", errno);
    close(sock);
    vTaskDelete(NULL);
    return;
  }

  /* Настройка адреса для отправки */
  struct sockaddr_in multicast_addr = {.sin_family = AF_INET, .sin_addr.s_addr = inet_addr(MULTICAST_IPV4_ADDR), .sin_port = htons(MULTICAST_IPV4_PORT)};

  /* Отправляем пакет NOTIFY, уведомляем всех в сети о себе */
  int notify_length                 = snprintf(transmit_buffer, sizeof(transmit_buffer),
                                               "NOTIFY * HTTP/1.1\r\n"
                                                               "HOST: %s:%d\r\n"
                                                               "CACHE-CONTROL: max-age=1800\r\n"
                                                               "NT: upnp:rootdevice\r\n"
                                                               "NTS: ssdp:alive\r\n"
                                                               "USN: uuid:%s::upnp:rootdevice\r\n"
                                                               "SERVER: POE-Device/1.0 UPnP/1.1 %s\r\n"
                                                               "LOCATION: http://%s:80/description.xml\r\n"
                                                               "Content-Length: 0\r\n\r\n",
                                               MULTICAST_IPV4_ADDR, MULTICAST_IPV4_PORT, config.DevSN, config.DevID, config.StaIP);

  if(notify_length <= 0 || notify_length >= sizeof(transmit_buffer) ||
     sendto(sock, transmit_buffer, notify_length, 0, (struct sockaddr*) &multicast_addr, sizeof(multicast_addr)) < 0) {
    DEBUG_PRINT(LOG_ERROR, "Task UDP", "Sending Notify Failed, errno: %d", errno);
  }
  transmit_buffer[0] = '\0';

  /* Ожидание данных */
  while(1) {
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(sock, &rfds);

    /* Таймаут */
    struct timeval tv;
    tv.tv_sec  = 30;
    tv.tv_usec = 0;
    int s      = select(sock + 1, &rfds, NULL, NULL, &tv);

    if(s < 0) {
      DEBUG_PRINT(LOG_ERROR, "Task UDP Select Failed: errno ", "%d", errno);
      continue;
    }

    /* Получили данные */
    else if(s > 0 && FD_ISSET(sock, &rfds)) {
      memset(receive_buffer, 0, sizeof(receive_buffer));
      struct sockaddr_storage raddr;
      socklen_t               socklen = sizeof(raddr);
      int                     len     = recvfrom(sock, receive_buffer, sizeof(receive_buffer) - 1, 0, (struct sockaddr*) &raddr, &socklen);
      if(len < 0) {
        DEBUG_PRINT(LOG_ERROR, "Task UDP Recvfrom Failed: errno", "%d", errno);
        continue;
      }

      receive_buffer[len] = '\0';

      /* Пришел запрос M-SEARCH от наших устройств, отвечаем с полезными данными */
      if(strstr(receive_buffer, "M-SEARCH * HTTP") != NULL && strstr(receive_buffer, "ST: POE-Device") != NULL) {
        // DEBUG_PRINT(LOG_DEBUG, "Task UDP | POE-Device Request", "Received Data: %s", receive_buffer);

        /* Формируем строку JSON с полезными данными */
        char payload[128];
        int  payload_length =
            snprintf(payload, sizeof(payload), "{\"DevSN\":\"%s\",\"DevName\":\"%s\",\"DevTag\":\"%s\"}", config.DevSN, config.DevName, config.DevTag);
        if(payload_length > 0 && payload_length < sizeof(payload)) {
          /* Формирование и отправка ответа на поиск устройства */
          int message_length = snprintf(transmit_buffer, sizeof(transmit_buffer),
                                        "HTTP/1.1 200 OK\r\n"
                                        "CACHE-CONTROL: max-age=600\r\n"
                                        "ST: POE-Device\r\n"
                                        "USN: uuid:%s::POE-Device\r\n"
                                        "SERVER: POE-Device-%s/1.0 UPnP/1.1\r\n"
                                        "LOCATION: http://%s:80/description.xml\r\n"
                                        "Content-Type: application/json\r\n"
                                        "Content-Length: %zu\r\n\r\n"
                                        "%s",
                                        config.DevSN, config.DevID, config.StaIP, payload_length, payload);

          if(message_length < 0 || message_length >= sizeof(transmit_buffer)) {
            DEBUG_PRINT(LOG_ERROR, "Task UDP", "Message Length, errno: %d", errno);
          } else if(sendto(sock, transmit_buffer, message_length, 0, (struct sockaddr*) &raddr, socklen) < 0) {
            DEBUG_PRINT(LOG_ERROR, "Task UDP", "Sending Response, errno: %d", errno);
          }
          transmit_buffer[0] = '\0';
        }
      }

      /* Пришел общий запрос M-SEARCH (отвечаем по стандарту) */
      else if(strstr(receive_buffer, "M-SEARCH * HTTP") != NULL) {
        // DEBUG_PRINT(LOG_DEBUG, "Task UDP | Common Request", "Received Data: %s", receive_buffer);

        int message_length = snprintf(transmit_buffer, sizeof(transmit_buffer),
                                      "HTTP/1.1 200 OK\r\n"
                                      "CACHE-CONTROL: max-age=600\r\n"
                                      "ST: upnp:rootdevice\r\n"
                                      "USN: uuid:%s::POE-Device\r\n"
                                      "SERVER: POE-Device/1.0 UPnP/1.1\r\n"
                                      "LOCATION: http://%s:80/description.xml\r\n"
                                      "Content-Type: text/xml; charset=\"utf-8\"\r\n"
                                      "Content-Length: 0\r\n\r\n",
                                      config.DevSN, config.StaIP);

        if(message_length < 0 || message_length >= sizeof(transmit_buffer)) {
          DEBUG_PRINT(LOG_ERROR, "Task UDP", "Message Length, errno: %d", errno);
        } else if(sendto(sock, transmit_buffer, message_length, 0, (struct sockaddr*) &raddr, socklen) < 0) {
          DEBUG_PRINT(LOG_ERROR, "Task UDP", "Sending General Response, errno: %d", errno);
        }
        transmit_buffer[0] = '\0';
      }

      /* Пришел ответ от устройства, подобно нашему, получаем полезные данные и сохраняем в глобальный массив */
      else if(strstr(receive_buffer, "HTTP/1.1 200 OK") != NULL && strstr(receive_buffer, "SERVER: POE-Device-") != NULL) {
        // DEBUG_PRINT(LOG_DEBUG, "Task UDP | POE-Device Response", "Received Data: %s", receive_buffer);

        char        device_data[128] = {0};
        int         content_length   = 0;
        const char* length_str       = strstr(receive_buffer, "Content-Length: ");
        if(length_str) {
          length_str += strlen("Content-Length: ");
          content_length = atoi(length_str);
          if(content_length > sizeof(device_data) - 1) {
            DEBUG_PRINT(LOG_ERROR, "Task UDP", "Device Data Overflow");
            continue;
          }
        }
        const char* start = strstr(receive_buffer, "\r\n\r\n");
        if(start) {
          start += strlen("\r\n\r\n");
          int device_data_length = snprintf(device_data, sizeof(device_data), "%.*s", content_length, start);
          if(device_data_length > 0 && device_data_length < sizeof(device_data)) {
            cJSON* root = cJSON_Parse(device_data);
            if(root) {
              char source_addr[32] = {0};
              if(raddr.ss_family == AF_INET) { inet_ntoa_r(((struct sockaddr_in*) &raddr)->sin_addr, source_addr, sizeof(source_addr) - 1); }
              cJSON* dev_sn   = cJSON_GetObjectItem(root, "DevSN");
              cJSON* dev_name = cJSON_GetObjectItem(root, "DevName");
              cJSON* dev_tag  = cJSON_GetObjectItem(root, "DevTag");
              if(dev_sn && cJSON_IsString(dev_sn) && dev_name && cJSON_IsString(dev_name) && dev_tag && cJSON_IsString(dev_tag)) {
                add_device(source_addr, dev_sn->valuestring, dev_name->valuestring, dev_tag->valuestring);
              } else {
                DEBUG_PRINT(LOG_ERROR, "Task UDP", "Invalid JSON Structure");
              }
              cJSON_Delete(root);
            } else {
              DEBUG_PRINT(LOG_ERROR, "Task UDP", "Failed to Parse JSON");
            }
          }
        }
      }

      /* Ни один из обработчиков не сработал */
      else {
        continue;
      }
    }

    /* Нет входящих данных, отправляем широковещательный запрос на поиск своих устройств */
    else {
      int request_length = snprintf(transmit_buffer, sizeof(transmit_buffer),
                                    "M-SEARCH * HTTP/1.1\r\n"
                                    "Host: %s:%d\r\n"
                                    "Man: \"ssdp:discover\"\r\n"
                                    "MX: 3\r\n"
                                    "ST: POE-Device\r\n\r\n",
                                    MULTICAST_IPV4_ADDR, MULTICAST_IPV4_PORT);

      if(request_length <= 0 || request_length >= sizeof(transmit_buffer) ||
         sendto(sock, transmit_buffer, request_length, 0, (struct sockaddr*) &multicast_addr, sizeof(multicast_addr)) < 0) {
        DEBUG_PRINT(LOG_ERROR, "Task UDP", "Sending M-SEARCH Failed, errno: %d", errno);
      } else {
        // DEBUG_PRINT(LOG_DEBUG, "Task UDP | POE-Device Request", "Transmited Data: %s", transmit_buffer);
      }
      transmit_buffer[0] = '\0';
    }
  }

  shutdown(sock, 0);
  close(sock);
  DEBUG_PRINT(LOG_ERROR, "UDP", "Task Stopped");
  vTaskDelete(NULL);
}


/* ********************************************************** */
/* Остановка UDP Менеджера */
static void disconnect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  vTaskSuspend(xHandle_UDP_Manager);
  DEBUG_PRINT(LOG_INFO, "DeInit UDP", "");
}

/* Запуск UDP Менеджера */
static void connect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  add_device(config.StaIP, config.DevSN, config.DevName, config.DevTag);
  vTaskResume(xHandle_UDP_Manager);
  DEBUG_PRINT(LOG_INFO, "Init UDP", "");
}

/* Инициализация UDP Сервера */
void Init_UDP_Manager(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) { fatal_error("Init UDP", "Invalid Input Data"); }
  esp_err_t err = ESP_OK;

  /* Регистрируем обработчики событий */
  err           = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_STOP, &disconnect_handler, NULL);
  if(err != ESP_OK) { fatal_error("Init UDP", "Event Registration STA Stop"); }
  err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &disconnect_handler, NULL);
  if(err != ESP_OK) { fatal_error("Init UDP", "Event Registration STA Disconnected"); }
  err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &connect_handler, NULL);
  if(err != ESP_OK) { fatal_error("Init UDP", "Event Registration STA Got IP Address"); }

  /* Запускаем задачу */
  if(xTaskCreate(Task_UDP, "Task UDP", task_size, NULL, priority, &xHandle_UDP_Manager) != pdPASS) { fatal_error("Init UDP", "Task Not Started"); }

  DEBUG_PRINT(LOG_INFO, "PreInit UDP", "");
}

#endif