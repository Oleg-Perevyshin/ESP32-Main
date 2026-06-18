/* components/modules/ext_storage.h */

#include "ext_storage.h"

#if defined(CONFIG_USE_W25N01)

/* ********************************************************** */
/* Инициализация внешнего хранилища */
void Init_Ext_Storage(uint8_t priority, size_t task_size) {
  vTaskDelay(pdMS_TO_TICKS(25));

#if defined(CONFIG_USE_W25N01)
  Init_W25N01(priority, task_size);
#endif
}

#endif