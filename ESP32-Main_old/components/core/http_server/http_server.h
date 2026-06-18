/* components/http_server/http_server.h */
#pragma once

#include "../../main/main.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_SERVER)

#include <esp_err.h>
#include <esp_http_server.h>
#include <esp_vfs.h>

/* ********************************************************** */
/* Экземпляры серверов */
extern httpd_handle_t http_server;

/* Структура контекста сервера */
#define SCRATCH_BUFSIZE (4096)
struct server_context_t {
  char base_path[ESP_VFS_PATH_MAX + 1];
  char scratch[SCRATCH_BUFSIZE];
  bool authenticated;
};
extern struct server_context_t server_context;


/* ********************************************************** */
/* Инициализация Web Сервера */
void Init_HTTP_Server(uint8_t priority, size_t task_size);

/* Инициализация WebSocket Server */
esp_err_t Init_WebSocket_Server(void);

/* Отправка сообщения через WebSocket */
esp_err_t websocket_server_send_to_queue(websockets_encrypted_message_t* message);

/* Обработчик запросов Websocket '/ws' (регистрация URI производится в http_server.c) */
esp_err_t ws_handler(httpd_req_t* req);

#endif