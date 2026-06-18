/* components/modules/ext_storage.h */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_W25N01)

#include <stddef.h>

#include "../../main/main.h"

#if defined(CONFIG_USE_W25N01)
#include "../drivers/W25N01/driver.h"
#endif

void Init_Ext_Storage(uint8_t priority, size_t task_size);

#endif