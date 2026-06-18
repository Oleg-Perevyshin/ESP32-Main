/* components/core/gp_out/gp_out.h */
#pragma once

#include <driver/gpio.h>
#include <esp_err.h>
#include <stddef.h>
#include <stdint.h>

/* ********************************************************** */
/* Структура конфигурации выхода */
typedef struct {
  gpio_num_t  pin;           /* Номер пина */
  const char* config_key;    /* Базовый ключ в конфиге (без суффикса) */
  uint8_t     active_level;  /* Активный уровень (0 или 1) */
  uint8_t     default_state; /* Состояние по умолчанию (1-выкл, 2-вкл) */
  uint32_t    default_delay; /* Таймаут по умолчанию в секундах */
} gpo_config_t;


/**
 * @brief Инициализация модуля управления выходами
 * @param group_name имя группы в конфигурации (например "GPO")
 * @param configs массив конфигураций выходов, последний элемент должен иметь pin = GPIO_NUM_NC
 */
void Init_GPO_Config(const char* group_name, const gpo_config_t* configs);
