/* components/http_server/dns_server.c */
#include "dns_server.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_SERVER)

#include <esp_netif.h>
#include <freertos/FreeRTOS.h>
#include <lwip/sockets.h>

#include "../common/common.h"
#include "../core/system_console/system_console.h"


#define OPCODE_MASK          (0x7800)
#define QR_FLAG              (1 << 7)
#define QD_TYPE_A            (0x0001)
#define DNS_SERVER_MAX_ITEMS 1

/* Пакет заголовка DNS */
typedef struct __attribute__((__packed__)) {
  uint16_t id;
  uint16_t flags;
  uint16_t qd_count; /* Количество вопросов */
  uint16_t an_count; /* Количество ответов */
  uint16_t ns_count;
  uint16_t ar_count;
} dns_header_t;

/* Пакет вопросов DNS */
typedef struct __attribute__((__packed__)) {
  uint16_t type;  /* Тип запроса */
  uint16_t class; /* Класс запроса */
} dns_question_t;

/* Пакет ответа DNS */
typedef struct __attribute__((__packed__)) {
  uint16_t ptr_offset; /* Смещение указателя */
  uint16_t type;       /* Тип ответа */
  uint16_t class;      /* Класс ответа */
  uint32_t ttl;        /* Время жизни */
  uint16_t addr_len;   /* Длина адреса */
  uint32_t ip_addr;    /* IP-адрес */
} dns_answer_t;

/* Дескриптор DNS сервера */
typedef struct dns_server_handle {
  bool           started; /* Флаг запущенного состояния сервера */
  TaskHandle_t   task;    /* Дескриптор задачи */
  int            sock;    /* Сокет для DNS-сервера */
  const char*    name;    /* Точное совпадение поля имени DNS-запроса для ответа */
  esp_ip4_addr_t ip;      /* IP-адрес для ответа на запрос, если "if_key==NULL" */
} dns_server_handle_t;

/* Глобальная переменная для хранения дескриптора DNS сервера */
static dns_server_handle_t* server_handle = NULL;


/* Обработчик DNS запросов */
void Task_DNS_Server(void* pvParameters) {
  char                 rx_buffer[128];
  dns_server_handle_t* handle = pvParameters;
  while(handle->started) {
    handle->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if(handle->sock < 0) {
      DEBUG_PRINT(LOG_ERROR, "Task DNS Server", "Unable Create Socket: errno %d", errno);
      break;
    }

    struct sockaddr_in dest_addr = {
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_family      = AF_INET,
        .sin_port        = htons(53),
    };
    if(bind(handle->sock, (struct sockaddr*) &dest_addr, sizeof(dest_addr)) < 0) {
      DEBUG_PRINT(LOG_ERROR, "Task DNS Server", "Socket Unable to Bind: errno %d", errno);
      close(handle->sock);
      break;
    }

    while(handle->started) {
      struct sockaddr_in6 source_addr;
      socklen_t           socklen = sizeof(source_addr);
      int                 len     = recvfrom(handle->sock, rx_buffer, sizeof(rx_buffer) - 1, 0, (struct sockaddr*) &source_addr, &socklen);

      if(len < 0) {
        DEBUG_PRINT(LOG_ERROR, "Task DNS Server", "recvfrom: errno %d", errno);
        close(handle->sock);
        break;
      }

      rx_buffer[len]       = '\0';
      dns_header_t* header = (dns_header_t*) rx_buffer;

      if((header->flags & OPCODE_MASK) != 0) { continue; }

      header->flags |= QR_FLAG;
      uint16_t qd_count = ntohs(header->qd_count);
      header->an_count  = htons(qd_count);
      char reply[256];
      memset(reply, 0, 256);
      memcpy(reply, rx_buffer, len);

      char* cur_ans_ptr = reply + len;
      int   reply_len   = qd_count * sizeof(dns_answer_t) + len;

      if(reply_len > sizeof(reply)) { continue; }

      char  name[128];
      char* cur_qd_ptr = reply + sizeof(dns_header_t);

      for(int qd_i = 0; qd_i < qd_count; qd_i++) {
        char* label    = cur_qd_ptr;
        char* name_itr = name;
        int   name_len = 0;

        do {
          int sub_name_len = *label;
          name_len += (sub_name_len + 1);
          if(name_len > sizeof(name)) {
            DEBUG_PRINT(LOG_ERROR, "Task DNS Server", "Failed Parse DNS Question: %s", cur_qd_ptr);
            break;
          }
          memcpy(name_itr, label + 1, sub_name_len);
          name_itr[sub_name_len] = '.';
          name_itr += (sub_name_len + 1);
          label += sub_name_len + 1;
        } while(*label != 0);

        name[name_len - 1]       = '\0';
        char* name_end_ptr       = label + 1;

        dns_question_t* question = (dns_question_t*) (name_end_ptr);
        uint16_t        qd_type  = ntohs(question->type);
        uint16_t        qd_class = ntohs(question->class);

        DEBUG_PRINT(LOG_DEBUG, "Task DNS Server", "Received Type: %d | Class: %d | Question for: %s", qd_type, qd_class, name);

        /* Возвращаем ApIP для всех запросов */
        if(qd_type == QD_TYPE_A) {
          dns_answer_t* answer = (dns_answer_t*) cur_ans_ptr;
          answer->ptr_offset   = htons(0xC000 | (cur_qd_ptr - reply));
          answer->type         = htons(qd_type);
          answer->class        = htons(qd_class);
          answer->ttl          = htonl(300);
          answer->addr_len     = htons(sizeof(handle->ip.addr));
          answer->ip_addr      = handle->ip.addr;
          cur_ans_ptr += sizeof(dns_answer_t);
        }
      }
      /* Отправляем ответ */
      if(reply_len > 0) {
        int err = sendto(handle->sock, reply, reply_len, 0, (struct sockaddr*) &source_addr, sizeof(source_addr));
        if(err < 0) {
          DEBUG_PRINT(LOG_ERROR, "Task DNS Server", "Occurred During Sending: errno %d", errno);
          break;
        }
        DEBUG_PRINT(LOG_DEBUG, "Task DNS Server", "Sending Response With IP: %s", inet_ntoa(handle->ip.addr));
      }
    }

    /* Закрываем сокет, когда сервер останавливается */
    if(server_handle->sock >= -1) {
      shutdown(server_handle->sock, 0);
      close(server_handle->sock);
      DEBUG_PRINT(LOG_ERROR, "Task DNS Server", "Shutting Down Socket");
    }
  }

  /* Закрываем сокет, если он открыт */
  if(server_handle->sock != -1) {
    shutdown(server_handle->sock, 0);
    close(server_handle->sock);
  }
  DEBUG_PRINT(LOG_ERROR, "DNS Server", "Task Stopped");
  vTaskDelete(NULL);
}

/* Запуск DNS сервера */
void start_dns_server() {
  if(server_handle != NULL) {
    DEBUG_PRINT(LOG_ERROR, "Init DNS Server", "Server Already Running");
    return; /* Если сервер уже запущен, не запускаем заново */
  }

  server_handle = calloc(1, sizeof(dns_server_handle_t));
  if(server_handle == NULL) {
    DEBUG_PRINT(LOG_ERROR, "Init DNS Server", "Failed Allocate Handle");
    return;
  }

  server_handle->name    = "*";                    /* Указываем IP-адрес */
  server_handle->ip.addr = inet_addr(config.ApIP); /* Указываем IP-адрес */
  server_handle->started = true;                   /* Флаг того, что сервер запущен */

  if(xTaskCreate(Task_DNS_Server, "Task DNS Server", 4096, server_handle, 5, &server_handle->task) != pdPASS) {
    free(server_handle);
    server_handle = NULL;
    DEBUG_PRINT(LOG_ERROR, "Init DNS Server", "Task Not Started");
    return;
  }

  DEBUG_PRINT(LOG_INFO, "Init DNS Server", "");
}

/* Остановка DNS сервера */
void stop_dns_server() {
  if(server_handle != NULL) {
    server_handle->started = false; /* Останавливаем сервер */
    if(server_handle->task != NULL) {
      eTaskState state = eTaskGetState(server_handle->task);
      if(state != eDeleted && state != eSuspended) { vTaskDelete(server_handle->task); /* Удаляем задачу */ }
    }
    /* Закрываем сокет, если он открыт */
    if(server_handle->sock != -1) {
      shutdown(server_handle->sock, 0);
      close(server_handle->sock);
    }
    free(server_handle);  /* Освобождаем память */
    server_handle = NULL; /* Обнуляем указатель */
  }
  DEBUG_PRINT(LOG_INFO, "DeInit DNS Server", "");
}

#endif