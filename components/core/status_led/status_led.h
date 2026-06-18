/* components/status_led/status_led.h */
#pragma once

#include <driver/gpio.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>


/* Уровень логирования */
typedef enum {
  EVENT_LOG_COLOR_OFF     = 1, /* Выключить индикацию */
  EVENT_LOG_COLOR_ERROR   = 2, /* Задать цвета для события */
  EVENT_LOG_COLOR_WARNING = 3, /* Задать цвета для события */
  EVENT_LOG_COLOR_INFO    = 4, /* Задать цвета для события */
  EVENT_LOG_COLOR_DEBUG   = 5  /* Задать цвета для события */
} event_log_color_t;
#define SHORT 100
#define LONG  400

/**
 * @brief Установка цвета и мигания светодиода Статус
 * @param event_type Событие, вызвовшее смену состояния (Off, Error, Warning, All)
 * @param on_time Время включенного состояния
 */
void Set_Status_Led(event_log_color_t event, uint32_t time1, uint32_t time2, uint32_t time3, uint32_t time4);

/* ********************************************************** */
/**
 * @brief Инициализация задачи управления светодиодом статуса
 * @param led_pin Пин куда подключен светодиод
 * @param led_count Количество светодиодов
 * @param is_addressable Флаг используемого светодиода (true - адресный, false - обычный)
 */
void Init_Status_Led(gpio_num_t led_pin, uint8_t led_count, bool is_addressable);
