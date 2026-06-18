/* components/http_client/http_client.h */
#pragma once

#include "../../main/main.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_CLIENT)

#include <esp_err.h>
#include <stdbool.h>

extern http_client_mode_t flag_http_client_task;

/* Флаг работы подрежима обновления прошивки модуля LoRa */
#if defined(LORA_INTERFACE)
extern uint8_t flag_lora_update;
#endif

extern char**   VerFWs;
extern uint32_t version_count;

/* ********************************************************** */
/* Инициализация HTTP клиента */
void Init_HTTP_Client(uint8_t priority, size_t task_size);

/* Инициализация WS клиента */
void Init_WebSocket_Client(bool is_https);

/* Отправка сообщения через WebSocket */
esp_err_t websocket_client_send_to_queue(websockets_encrypted_message_t* message);

/* Проверка подключения устройства к серверу */
void check_websocket_connect();

/* Отключение от WS */
void websocket_disconnect();

#endif