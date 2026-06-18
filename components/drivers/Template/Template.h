/* components/drivers/Template/Template.h */
#pragma once

#include <stddef.h>
#include <stdint.h>


/* ********************************************************** */
/* Структура настроек модуля */
typedef struct {
  uint32_t count;
/* ... */ } template_cfg_t;
extern template_cfg_t template;


/**
 * @brief Инициализация компонента
 * @param group_name имя группы в конфигурации (например "Template")
 */
void Init_Template_Config(const char* group_name);
