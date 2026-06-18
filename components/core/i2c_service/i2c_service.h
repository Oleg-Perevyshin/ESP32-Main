/* components/core/i2c_service/i2c_service.h */
#pragma once
#include <driver/i2c_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdbool.h>
#include <stdint.h>

/* Структура для передачи данных по I2C */
typedef struct {
  i2c_master_dev_handle_t dev_handle;    /* Дескриптор I2C-устройства (ключевое поле) */
  uint8_t*                write_buffer;  /* Буфер для записи (NULL если только чтение) */
  size_t                  write_size;    /* Размер буфера записи */
  uint8_t*                read_buffer;   /* Буфер для чтения (NULL если только запись) */
  size_t                  read_size;     /* Размер буфера чтения */
  TickType_t              timeout_ticks; /* Таймаут в тиках FreeRTOS */
  SemaphoreHandle_t       semaphore;     /* Семафор для уведомления о завершении */
} i2c_packet_t;


/* ********************************************************** */
/* Инициализация I2C хоста */
void Init_I2C_Service(i2c_port_t port, const char* name, int sda_pin, int scl_pin, uint32_t clock_source);

/* ********************************************************** */
/* Регистрация I2C устройства */
i2c_master_dev_handle_t I2C_Register_Device(i2c_port_t port, const char* device_name, uint8_t device_address, uint32_t device_speed_hz);

/* ********************************************************** */
/* Отправка пакета в очередь I2C */
esp_err_t I2C_Device_Send(i2c_master_dev_handle_t dev_handle, i2c_packet_t* packet);
