/* components/core/ota_manager/ota_manager.h */
#pragma once

#include "../../main/main.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_OTA_MANAGER)

#include <esp_err.h>

/* ********************************************************** */
/* Инициализация менеджера обновлений (OTA) */
void Init_OTA_Manager(uint8_t priority, size_t task_size);

#endif