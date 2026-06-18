/* components/http_server/dns_server.h */
#pragma once

#include "../../main/main.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_SERVER)

/* Настраиваем и запускаем DNS-сервер, который будет отвечать на все запросы A (IPv4) */
void start_dns_server(void);

/* Останавливаем и уничтожаем задачу и структуры DNS-сервера */
void stop_dns_server(void);

#endif