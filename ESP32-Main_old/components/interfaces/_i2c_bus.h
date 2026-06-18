// components/i2c_bus/interfaces.h
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_USE_I2C_HOST_0) || defined(CONFIG_USE_I2C_HOST_1)

#include <driver/i2c_master.h>
#include <freertos/FreeRTOS.h>
#include <stdio.h>

/* ********************************************************** */
/* Инициализация I2C интерфейса */
void Init_I2C_Bus(uint8_t priority, size_t task_size);

QueueHandle_t           Get_I2C_Transmit_Queue(i2c_port_t port);
i2c_master_bus_handle_t Get_I2C_Bus_Handle(i2c_port_t port);

#endif