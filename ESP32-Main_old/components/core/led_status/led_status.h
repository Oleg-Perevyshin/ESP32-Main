/* components/led_status/led_status.h */
#pragma once

#include "../../main/main.h"

#if CONFIG_USE_STATUS_LED_MODE > 0

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>


/* Установка цвета и мигания светодиода Статус */
/**
 * @brief Установка параметров светодиода Статус
 *
 * @param event_type Событие, вызвовшее смену состояния (Off, Error, Warning, All)
 * @param on_time Время включенного состояния
 */
void set_status_led(event_debug_log_t event, uint32_t time1, uint32_t time2, uint32_t time3, uint32_t time4);

/* ********************************************************** */
/**
 * @brief Инициализация задачи управления светодиодом статуса
 *
 * @param led_io Пин IO куда подключен светодиод
 * @param is_addressable Флаг используемого светодиода (true - адресный, false - обычный)
 *
 * @return Функция возвращает состояние инициализации
 */
void Init_Status_Led(uint8_t priority, size_t task_size, bool is_addressable);

#endif