// components/spi_bus/interfaces.h
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_SPI_HOST_1) || defined(CONFIG_USE_SPI_HOST_2) || defined(CONFIG_USE_SPI_HOST_3) || defined(CONFIG_USE_SPI_HOST_4) || \
    defined(CONFIG_USE_SPI_HOST_5) || defined(CONFIG_USE_SPI_HOST_6)

#include <driver/spi_master.h>
#include <esp_err.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../drivers/MCP28xxFD/driver.h"

/* ********************************************************** */
/* Инициализация SPI интерфейса */
void Init_SPI_Bus(uint8_t priority, size_t task_size);

QueueHandle_t Get_SPI_Transmit_Queue(spi_host_device_t host);

#endif