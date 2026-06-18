/* components/drivers/ICM42688/config.h */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#pragma pack(push, 1)
typedef union {
  struct {
    uint32_t IDLE                  : 1;  // PWR_MGMT0
    uint32_t TEMP_DIS              : 1;  // PWR_MGMT0
    uint32_t INT1_MODE             : 1;  // INT_CONFIG
    uint32_t INT1_DRIVE_CIRCUIT    : 1;  // INT_CONFIG
    uint32_t INT1_POLARITY         : 1;  // INT_CONFIG
    uint32_t UI_FSYNC_INT1_EN      : 1;  // INT_SOURCE0
    uint32_t PLL_RDY_INT1_EN       : 1;  // INT_SOURCE0
    uint32_t RESET_DONE_INT1_EN    : 1;  // INT_SOURCE0
    uint32_t UI_DRDY_INT1_EN       : 1;  // INT_SOURCE0
    uint32_t FIFO_THS_INT1_EN      : 1;  // INT_SOURCE0
    uint32_t FIFO_FULL_INT1_EN     : 1;  // INT_SOURCE0
    uint32_t UI_AGC_RDY_INT1_EN    : 1;  // INT_SOURCE0
    uint32_t INT2_MODE             : 1;  // INT_CONFIG
    uint32_t INT2_DRIVE_CIRCUIT    : 1;  // INT_CONFIG
    uint32_t INT2_POLARITY         : 1;  // INT_CONFIG
    uint32_t UI_FSYNC_INT2_EN      : 1;  // INT_SOURCE3
    uint32_t PLL_RDY_INT2_EN       : 1;  // INT_SOURCE3
    uint32_t RESET_DONE_INT2_EN    : 1;  // INT_SOURCE3
    uint32_t UI_DRDY_INT2_EN       : 1;  // INT_SOURCE3
    uint32_t FIFO_THS_INT2_EN      : 1;  // INT_SOURCE3
    uint32_t FIFO_FULL_INT2_EN     : 1;  // INT_SOURCE3
    uint32_t UI_AGC_RDY_INT2_EN    : 1;  // INT_SOURCE3
    uint32_t SPI_AP_4WIRE          : 1;  // INTF_CONFIG4
    uint32_t SPI_SLEW_RATE         : 3;  // DRIVE_CONFIG
    uint32_t SPI_MODE              : 1;  // DEVICE_CONFIG
    uint32_t UI_DRDY_INT_CLEAR     : 2;  // INT_CONFIG0
    uint32_t INT_TPULSE_DURATION   : 1;  // INT_CONFIG1
    uint32_t INT_TDEASSERT_DISABLE : 1;  // INT_CONFIG1
    uint32_t INT_ASYNC_RESET       : 1;  // INT_CONFIG1
  } bitfield;
  uint32_t word;
} CONST_SETTINGS_t;

typedef union {
  struct {
    uint32_t FILT_BW  : 3;   // GYRO_CONFIG1
    uint32_t DATA     : 16;  // TEMP_DATA1+TEMP_DATA0
    uint32_t reserved : 13;
  } bitfield;
  uint32_t word;
} TEMP_SENSOR_t;

typedef union {
  struct {
    uint32_t ACCEL_MODE        : 2;  // PWR_MGMT0
    uint32_t ACCEL_FS_SEL      : 3;  // ACCEL_CONFIG0
    uint32_t ACCEL_ODR         : 4;  // ACCEL_CONFIG0
    uint32_t ACCEL_AAF_DIS     : 1;  // ACCEL_CONFIG_STATIC2
    uint32_t ACCEL_AAF_Delt    : 6;  // ACCEL_CONFIG_STATIC2
    uint32_t ACCEL_UI_FILT_ORD : 2;  // ACCEL_CONFIG1
    uint32_t ACCEL_UI_FILT_BW  : 4;  // GYRO_ACCEL_CONFIG0
    uint32_t reserved          : 10;
  } bitfield;
  uint32_t word;
} ACCEL_SETTINGS_t;

typedef union {
  struct {
    uint32_t GYRO_MODE        : 2;  // PWR_MGMT0
    uint32_t GYRO_FS_SEL      : 3;  // GYRO_CONFIG0
    uint32_t GYRO_ODR         : 4;  // GYRO_CONFIG0
    uint32_t GYRO_NF_DIS      : 1;  // GYRO_CONFIG_STATIC2
    uint32_t GYRO_AAF_DIS     : 1;  // GYRO_CONFIG_STATIC2
    uint32_t GYRO_AAF_Delt    : 6;  // GYRO_CONFIG_STATIC3
    uint32_t GYRO_NF_BW_SEL   : 3;  // GYRO_CONFIG_STATIC10
    uint32_t GYRO_UI_FILT_ORD : 2;  // GYRO_CONFIG1
    uint32_t GYRO_UI_FILT_BW  : 4;  // GYRO_ACCEL_CONFIG0
    uint32_t reserved         : 6;
  } bitfield;
  uint32_t word;
} GYRO_SETTINGS_t;

typedef union _GYRO_AXIS_X {
  struct {
    uint32_t ENABLE   : 1;   // SENSOR_CONFIG0
    int32_t  DATA     : 16;  // GYRO_DATA_X1+X0
    int32_t  OFFSET   : 12;  // OFFSET_USER0+USER1
    uint32_t reserved : 3;
  } bitfield;
  uint32_t word;
} GYRO_AXIS_X_t;

typedef union _GYRO_AXIS_Y {
  struct {
    uint32_t ENABLE   : 1;   // SENSOR_CONFIG0
    int32_t  DATA     : 16;  // GYRO_DATA_Y1+Y0
    int32_t  OFFSET   : 12;  // OFFSET_USER2+USER3
    uint32_t reserved : 3;
  } bitfield;
  uint32_t word;
} GYRO_AXIS_Y_t;

typedef union _GYRO_AXIS_Z {
  struct {
    uint32_t ENABLE   : 1;   // SENSOR_CONFIG0
    int32_t  DATA     : 16;  // GYRO_DATA_Z1+Z0
    int32_t  OFFSET   : 12;  // OFFSET_USER4+USER5
    uint32_t reserved : 3;
  } bitfield;
  uint32_t word;
} GYRO_AXIS_Z_t;

typedef union _ACCEL_AXIS_X {
  struct {
    uint32_t ENABLE   : 1;   // SENSOR_CONFIG0
    int32_t  DATA     : 16;  // ACCEL_DATA_X1+X0
    int32_t  OFFSET   : 12;  // OFFSET_USER5+USER6
    uint32_t reserved : 3;
  } bitfield;
  uint32_t word;
} ACCEL_AXIS_X_t;

typedef union _ACCEL_AXIS_Y {
  struct {
    uint32_t ENABLE   : 1;   // SENSOR_CONFIG0
    int32_t  DATA     : 16;  // ACCEL_DATA_Y1+Y0
    int32_t  OFFSET   : 12;  // OFFSET_USER6+USER7
    uint32_t reserved : 3;
  } bitfield;
  uint32_t word;
} ACCEL_AXIS_Y_t;

typedef union _ACCEL_AXIS_Z {
  struct {
    uint32_t ENABLE   : 1;   // SENSOR_CONFIG0
    int32_t  DATA     : 16;  // ACCEL_DATA_Z1+Z0
    int32_t  OFFSET   : 12;  // OFFSET_USER7+USER8
    uint32_t reserved : 3;
  } bitfield;
  uint32_t word;
} ACCEL_AXIS_Z_t;

typedef union _GYRO_NF_Fdesired {
  struct {
    uint32_t Fdesired : 32;  // Notch filter fdesired (1 - 3000 Hz)
  } bitfield;
  uint32_t word;
} GYRO_NF_t;

typedef struct imu_config_t {
  uint32_t         Action;
  CONST_SETTINGS_t ConstSettings;
  TEMP_SENSOR_t    TempSensor;
  ACCEL_SETTINGS_t AccelSettings;
  GYRO_SETTINGS_t  GyroSettings;
  GYRO_AXIS_X_t    GyroAxisX;
  GYRO_AXIS_Y_t    GyroAxisY;
  GYRO_AXIS_Z_t    GyroAxisZ;
  ACCEL_AXIS_X_t   AccelAxisX;
  ACCEL_AXIS_Y_t   AccelAxisY;
  ACCEL_AXIS_Z_t   AccelAxisZ;
  GYRO_NF_t        GyroNF; /* 5.2 */
  struct imu_data {
    float acc[3];
    float acc_raw[3];
    float gyro[3];
    float gyro_raw[3];
    // float    acc_x;
    // float    acc_y;
    // float    acc_z;
    // float    acc_raw_x;
    // float    acc_raw_y;
    // float    acc_raw_z;
    // float    gyro_x;
    // float    gyro_y;
    // float    gyro_z;
    // float    gyro_raw_x;
    // float    gyro_raw_y;
    // float    gyro_raw_z;
    uint64_t timestamp;
  } imuData;
  uint8_t registerBank;
} imu_config_t;
#pragma pack(pop)
