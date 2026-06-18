/* components/drivers/MCP2518FD/CANFD_Driver.h */
#pragma once
#include <driver/gpio.h>
#include <esp_err.h>

#include "MCP2518FD_Utils.h"
#include "spi_service.h"

/* ********************************************************** */
/* Регистрация устройства на шине SPI */
void Register_CANFD_SPI(spi_host_device_t host_id, gpio_num_t cs_pin);

/* Инициализация устройства */
void Init_CANFD(gpio_num_t int_pin);

/* ********************************************************** */
/* Структура настроек модуля и экземпляр конфигурации */
typedef struct {
  CAN_BITTIME_SETUP SpeedMode;
  uint8_t           TxAttempts;
} mcp2518fd_config_t;
extern mcp2518fd_config_t mcp2518fd_config;

/* Функция регистрации конфигурации */
void Init_CANFD_Config(const char* group_name);

/* Отправка пакета */
esp_err_t CANFD_Transmit(uint32_t base_id, const uint8_t* value, size_t value_length);
