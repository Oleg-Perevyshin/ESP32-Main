/* components/core/gp_in/gp_in.h */
#pragma once
#include <driver/gpio.h>
#include <esp_err.h>
#include <hal/adc_types.h>
#include <stddef.h>
#include <stdint.h>

/* ********************************************************** */
typedef enum { DIGITAL = 0, ANALOG = 1 } gpi_type_t;
typedef enum { PULL_NONE = 0, PULL_UP = 1, PULL_DOWN = 2, PULL_UPDOWN = 3 } gpi_pull_t;
typedef struct {
  gpio_num_t  pin;        /* Номер пина */
  const char* config_key; /* Базовый ключ в конфиге, например "GPI.R1" */
  uint8_t     input_type; /* 0 - Digital, 1 - Analog */
  gpi_pull_t  pull_mode;  /* 0=none, 1=up, 2=down */
  uint16_t    adc_atten;  /* Делитель для аналоговых: ADC_ATTEN_DB_0/2_5/6/12 */
} gpi_config_t;

/* ********************************************************** */
/**
 * @brief Инициализация модуля управления входами
 * @param group_name имя группы в конфигурации (например "GPI")
 * @param configs массив конфигураций входов, последний элемент должен иметь pin = GPIO_NUM_NC
 */
void Init_GPI_Config(const char* group_name, const gpi_config_t* configs);
