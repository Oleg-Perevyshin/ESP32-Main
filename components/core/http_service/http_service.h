/* components/core/http_service/http_service.h */
#pragma once

#include <esp_err.h>
#include <esp_event.h>
#include <esp_http_server.h>
#include <esp_vfs.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "api_service.h"
#include "common.h"
#include "config_service.h"
#include "esp_err.h"
#include "file_system.h"
#include "system_console.h"
#include "update_service.h"
#include "wifi_service.h"


/* ********************************************************** */
/* SSL Сертификат (isrg_root_x1.pem находится в /main) */
extern const uint8_t isrg_root_x1_pem_start[] asm("_binary_isrg_root_x1_pem_start");
extern const uint8_t isrg_root_x1_pem_end[] asm("_binary_isrg_root_x1_pem_end");
#define ISRG_ROOT_X1_PEM ((const char*) isrg_root_x1_pem_start)

/* ********************************************************** */
/* КЛИЕНТ */
/* Структура результата */
typedef struct {
  int      status_code;
  uint32_t crc32;
  size_t   total_file_size;
  size_t   bytes_received;
  size_t   total_size;
} http_result_t;

/* Callback для HTTP клиента */
typedef void (*http_callback_t)(void* arg, http_result_t* result);
typedef void (*http_progress_callback_t)(uint8_t percent);

esp_err_t HTTP_Get_ServerStatus();
void      HTTP_Download_Firmware();

/* Инициализация HTTP Clients */
void Init_HTTP_Client();

/* ********************************************************** */
/* СЕРВЕР */
/* Структура контекста сервера */
#define SCRATCH_BUFSIZE (4096)
struct server_context_t {
  char base_path[ESP_VFS_PATH_MAX + 1];
  char scratch[SCRATCH_BUFSIZE];
  bool authenticated;
};
extern struct server_context_t server_context;

/* Инициализация Web Сервера */
void Init_HTTP_Server(uint8_t priority, size_t task_size);

/* ********************************************************** */
/* Настраиваем и запускаем DNS-сервер, который будет отвечать на все запросы A (IPv4) */
void start_dns_server(void);

/* Останавливаем и уничтожаем задачу и структуры DNS-сервера */
void stop_dns_server(void);

/* ********************************************************** */
/* Инициализация Web Socket */
void Init_WebSocket();

/* Формируем сообщение -> отправляем в очередь -> отправляем в Web Socket */
/* {"HEADER":"header","ARGUMENT":"argument","VALUE":{"DevSN":"...", "ModSN":"...", "Title":"...", "Message":"...", ...}} */
esp_err_t WS_Send(void* meta_data, JSON* value, const char* log_level, const char* title, const char* message);


/* ********************************************************** */
/* Инициализация Сервиса UDP */
void Init_UDP_Service(uint8_t priority, size_t task_size);
