/* components/imu/icm42688/header.h */

#pragma once

#include <driver/gpio.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "spi_service.h"

#pragma pack(push, 1)
typedef union _PWR_MGMT0 {
  struct {
    uint8_t ACCEL_MODE    : 2;  // Биты 1:0
    uint8_t GYRO_MODE     : 2;  // Биты 3:2
    uint8_t IDLE          : 1;  // Бит 4
    uint8_t TEMP_DIS      : 1;  // Бит 5
    uint8_t unimplemented : 2;  // Биты 7:6
  } bF;
  uint8_t byte;
} PWR_MGMT0_t;

typedef union _GYRO_CONFIG0 {
  struct {
    uint8_t GYRO_ODR      : 4;
    uint8_t unimplemented : 1;
    uint8_t GYRO_FS_SEL   : 3;
  } bF;
  uint8_t byte;
} GYRO_CONFIG0_t;

typedef union _GYRO_CONFIG_STATIC2 {
  struct {
    uint8_t GYRO_NF_DIS   : 1;
    uint8_t GYRO_AAF_DIS  : 1;
    uint8_t unimplemented : 6;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC2_t;

typedef union _GYRO_CONFIG_STATIC3 {
  struct {
    uint8_t GYRO_AAF_DELT : 6;
    uint8_t unimplemented : 2;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC3_t;

typedef union _GYRO_CONFIG_STATIC4 {
  struct {
    uint8_t GYRO_AAF_DELTSQR : 8;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC4_t;

typedef union _GYRO_CONFIG_STATIC5 {
  struct {
    uint8_t GYRO_AAF_DELTSQR  : 4;
    uint8_t GYRO_AAF_BITSHIFT : 4;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC5_t;

typedef union _GYRO_CONFIG_STATIC6 {
  struct {
    uint8_t GYRO_X_NF_COSWZ : 8;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC6_t;

typedef union _GYRO_CONFIG_STATIC7 {
  struct {
    uint8_t GYRO_Y_NF_COSWZ : 8;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC7_t;

typedef union _GYRO_CONFIG_STATIC8 {
  struct {
    uint8_t GYRO_Z_NF_COSWZ : 8;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC8_t;

typedef union _GYRO_CONFIG_STATIC9 {
  struct {
    uint8_t GYRO_X_NF_COSWZ     : 1;
    uint8_t GYRO_Y_NF_COSWZ     : 1;
    uint8_t GYRO_Z_NF_COSWZ     : 1;
    uint8_t GYRO_X_NF_COSWZ_SEL : 1;
    uint8_t GYRO_Y_NF_COSWZ_SEL : 1;
    uint8_t GYRO_Z_NF_COSWZ_SEL : 1;
    uint8_t unimplemented       : 1;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC9_t;

typedef union _GYRO_CONFIG_STATIC10 {
  struct {
    uint8_t unimplemented1 : 4;
    uint8_t GYRO_NF_BW_SEL : 3;
    uint8_t unimplemented2 : 1;
  } bF;
  uint8_t byte;
} GYRO_CONFIG_STATIC10_t;

typedef union _GYRO_CONFIG1 {
  struct {
    uint8_t GYRO_DEC2_M2_ORD : 2;
    uint8_t GYRO_UI_FILT_ORD : 2;
    uint8_t unimplemented    : 1;
    uint8_t TEMP_FILT_BW     : 3;
  } bF;
  uint8_t byte;
} GYRO_CONFIG1_t;

typedef union _GYRO_ACCEL_CONFIG0 {
  struct {
    uint8_t GYRO_UI_FILT_BW  : 4;
    uint8_t ACCEL_UI_FILT_BW : 4;
  } bF;
  uint8_t byte;
} GYRO_ACCEL_CONFIG0_t;

typedef union _OFFSET_USER0 {
  struct {
    uint8_t GYRO_X_OFFUSER : 8;
  } bF;
  uint8_t byte;
} OFFSET_USER0_t;

typedef union _OFFSET_USER1 {
  struct {
    uint8_t GYRO_X_OFFUSER : 4;
    uint8_t GYRO_Y_OFFUSER : 4;
  } bF;
  uint8_t byte;
} OFFSET_USER1_t;

typedef union _OFFSET_USER2 {
  struct {
    uint8_t GYRO_Y_OFFUSER : 8;
  } bF;
  uint8_t byte;
} OFFSET_USER2_t;

typedef union _OFFSET_USER3 {
  struct {
    uint8_t GYRO_Z_OFFUSER : 8;
  } bF;
  uint8_t byte;
} OFFSET_USER3_t;

typedef union _OFFSET_USER4 {
  struct {
    uint8_t GYRO_Z_OFFUSER  : 4;
    uint8_t ACCEL_X_OFFUSER : 4;
  } bF;
  uint8_t byte;
} OFFSET_USER4_t;

typedef union _OFFSET_USER5 {
  struct {
    uint8_t ACCEL_X_OFFUSER : 8;
  } bF;
  uint8_t byte;
} OFFSET_USER5_t;

typedef union _OFFSET_USER6 {
  struct {
    uint8_t ACCEL_Y_OFFUSER : 8;
  } bF;
  uint8_t byte;
} OFFSET_USER6_t;

typedef union _OFFSET_USER7 {
  struct {
    uint8_t ACCEL_Y_OFFUSER : 4;
    uint8_t ACCEL_Z_OFFUSER : 4;
  } bF;
  uint8_t byte;
} OFFSET_USER7_t;

typedef union _OFFSET_USER8 {
  struct {
    uint8_t ACCEL_Z_OFFUSER : 8;
  } bF;
  uint8_t byte;
} OFFSET_USER8_t;

typedef union _ACCEL_CONFIG0 {
  struct {
    uint8_t ACCEL_ODR     : 4;
    uint8_t unimplemented : 1;
    uint8_t ACCEL_FS_SEL  : 3;
  } bF;
  uint8_t byte;
} ACCEL_CONFIG0_t;

typedef union _ACCEL_CONFIG_STATIC2 {
  struct {
    uint8_t ACCEL_AAF_DIS  : 1;
    uint8_t ACCEL_AAF_DELT : 6;
    uint8_t unimplemented  : 1;
  } bF;
  uint8_t byte;
} ACCEL_CONFIG_STATIC2_t;

typedef union _ACCEL_CONFIG1 {
  struct {
    uint8_t unimplemented1    : 1;
    uint8_t ACCEL_DEC2_M2_ORD : 2;
    uint8_t ACCEL_UI_FILT_ORD : 2;
    uint8_t unimplemented2    : 3;
  } bF;
  uint8_t byte;
} ACCEL_CONFIG1_t;

typedef union _SENSOR_CONFIG0 {
  struct {
    uint8_t XA_DISABLE    : 1;
    uint8_t YA_DISABLE    : 1;
    uint8_t ZA_DISABLE    : 1;
    uint8_t XG_DISABLE    : 1;
    uint8_t YG_DISABLE    : 1;
    uint8_t ZG_DISABLE    : 1;
    uint8_t unimplemented : 2;
  } bF;
  uint8_t byte;
} SENSOR_CONFIG0_t;

typedef union _INT_CONFIG {
  struct {
    uint8_t INT1_POLARITY      : 1;
    uint8_t INT1_DRIVE_CIRCUIT : 1;
    uint8_t INT1_MODE          : 1;
    uint8_t INT2_POLARITY      : 1;
    uint8_t INT2_DRIVE_CIRCUIT : 1;
    uint8_t INT2_MODE          : 1;
    uint8_t unimplemented      : 2;
  } bF;
  uint8_t byte;
} INT_CONFIG_t;

typedef union _INT_SOURCE0 {
  struct {
    uint8_t UI_AGC_RDY_INT1_EN : 1;
    uint8_t FIFO_FULL_INT1_EN  : 1;
    uint8_t FIFO_THS_INT1_EN   : 1;
    uint8_t UI_DRDY_INT1_EN    : 1;
    uint8_t RESET_DONE_INT1_EN : 1;
    uint8_t PLL_RDY_INT1_EN    : 1;
    uint8_t UI_FSYNC_INT1_EN   : 1;
    uint8_t unimplemented      : 1;
  } bF;
  uint8_t byte;
} INT_SOURCE0_t;

typedef union _INT_SOURCE3 {
  struct {
    uint8_t UI_AGC_RDY_INT2_EN : 1;
    uint8_t FIFO_FULL_INT2_EN  : 1;
    uint8_t FIFO_THS_INT2_EN   : 1;
    uint8_t UI_DRDY_INT2_EN    : 1;
    uint8_t RESET_DONE_INT2_EN : 1;
    uint8_t PLL_RDY_INT2_EN    : 1;
    uint8_t UI_FSYNC_INT2_EN   : 1;
    uint8_t unimplemented      : 1;
  } bF;
  uint8_t byte;
} INT_SOURCE3_t;

typedef union _INTF_CONFIG4 {
  struct {
    uint8_t unimplemented1 : 1;
    uint8_t SPI_AP_4WIRE   : 1;
    uint8_t unimplemented2 : 4;
    uint8_t I3C_BUS_MODE   : 1;
    uint8_t unimplemented3 : 1;
  } bF;
  uint8_t byte;
} INTF_CONFIG4_t;

typedef union _DRIVE_CONFIG {
  struct {
    uint8_t SPI_SLEW_RATE : 3;
    uint8_t I2C_SLEW_RATE : 3;
    uint8_t unimplemented : 2;
  } bF;
  uint8_t byte;
} DRIVE_CONFIG_t;

typedef union _DEVICE_CONFIG {
  struct {
    uint8_t SOFT_RESET_CONFIG : 1;
    uint8_t unimplemented1    : 3;
    uint8_t SPI_MODE          : 1;
    uint8_t unimplemented2    : 3;
  } bF;
  uint8_t byte;
} DEVICE_CONFIG_t;

typedef union _INT_CONFIG0 {
  struct {
    uint8_t FIFO_FULL_INT_CLEAR : 2;
    uint8_t FIFO_THS_INT_CLEAR  : 2;
    uint8_t UI_DRDY_INT_CLEAR   : 2;
    uint8_t unimplemented       : 2;
  } bF;
  uint8_t byte;
} INT_CONFIG0_t;

typedef union _INT_CONFIG1 {
  struct {
    uint8_t unimplemented1        : 4;
    uint8_t INT_ASYNC_RESET       : 1;
    uint8_t INT_TDEASSERT_DISABLE : 1;
    uint8_t INT_TPULSE_DURATION   : 1;
    uint8_t unimplemented2        : 1;
  } bF;
  uint8_t byte;
} INT_CONFIG1_t;

typedef union _ACCEL_CONFIG_STATIC3 {
  struct {
    uint8_t ACCEL_AAF_DELTSQR : 8;
  } bF;
  uint8_t byte;
} ACCEL_CONFIG_STATIC3_t;

typedef union _ACCEL_CONFIG_STATIC4 {
  struct {
    uint8_t ACCEL_AAF_DELTSQR  : 4;
    uint8_t ACCEL_AAF_BITSHIFT : 4;
  } bF;
  uint8_t byte;
} ACCEL_CONFIG_STATIC4_t;

typedef union _CLKDIV {
  struct {
    uint8_t CLKDIV        : 6;
    uint8_t unimplemented : 2;
  } bF;
  uint8_t byte;
} CLKDIV_t;

typedef union _INTF_CONFIG0 {
  struct {
    uint8_t UI_SIFS_CFG            : 2;
    uint8_t unimplemented          : 2;
    uint8_t SENSOR_DATA_ENDIAN     : 1;
    uint8_t FIFO_COUNT_ENDIAN      : 1;
    uint8_t FIFO_COUNT_REC         : 1;
    uint8_t FIFO_HOLD_LAST_DATA_EN : 1;
  } bF;
  uint8_t byte;
} INTF_CONFIG0_t;
#pragma pack(pop)

/************************************************************************************/
/* Инициализация чип селекта ICM42688 */
void ICM42688_IO_Init(void);

/* 1. Первая команда, после физического подключения IMU к контроллеру, которую нужно сделать
 * Сброс регистров до базовых значений*/
void ICM42688_Soft_Reset(void);  // function to reset sensor
/* 2. Вторая команда - настройках регистров */
void Init_ICM42688(gpio_num_t int_pin);

/* Функции для индетификации IMU */
void ICM42688_ReadWhoAmI(void);

/* Функции для получения измерений IMU */
// float getTemperature(main_config_t* cfg);
// float getAccel(main_config_t* cfg);
// float getGyro(main_config_t* cfg);

/* Вспомогательные функции по настройке IMU */
void ICM42688_Set_Gyro_Filters(void);
void ICM42688_Set_Accel_Filters(void);
void ICM42688_Set_UIFilter(void);
void ICM42688_AxisON(void);
void ICM42688_Set_Interrupt(void);
void ICM42688_Set_User_Offset(void);

int8_t IMU_Read_Measurements(void);
void   ICM42688_Read_Gyro(void);

void SetConstSettings(void);
void SetTempSensor(void);
void SetAccelSettings(void);
void SetGyroSettings(void);
void SetGyroAxisX(void);
void SetGyroAxisY(void);
void SetGyroAxisZ(void);
void SetAccelAxisX(void);
void SetAccelAxisY(void);
void SetAccelAxisZ(void);

/* ********************************************************** */
/* Регистрация устройства на шине SPI */
void Register_ICM42688_SPI(spi_host_device_t host_id, gpio_num_t cs_pin);

/* Функция регистрации конфигурации */
void Init_ICM42688_Config(const char* group_name);
