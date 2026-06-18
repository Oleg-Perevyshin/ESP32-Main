/* components/core/spi_service/spi_service.h */
#pragma once
#include <driver/spi_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdbool.h>
#include <stdint.h>


/* Структура для передачи данных по SPI */
typedef struct {
  spi_transaction_ext_t transaction;
  spi_device_handle_t   spi_handle; /* Дескриптор SPI-устройства */
  SemaphoreHandle_t     semaphore;  /* Семафор для уведомления о завершении */
} spi_packet_t;


/* Инициализация SPI хоста */
void Init_SPI_Service(spi_host_device_t host_id, const char* name, int mosi_pin, int miso_pin, int sclk_pin);

/* Регистрация SPI устройства */
spi_device_handle_t SPI_Register_Device(spi_host_device_t host_id, const char* device_name, const spi_device_interface_config_t* device_config);

/* Отправка пакета в очередь SPI */
esp_err_t SPI_Device_Send(spi_device_handle_t device_handle, spi_packet_t* packet);
