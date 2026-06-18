/* components/modules/relay.h */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_RELAY)

#include <stddef.h>

#include "../../main/main.h"

void Init_Relay(uint8_t priority, size_t task_size);

#endif