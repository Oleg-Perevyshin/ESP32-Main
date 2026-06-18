/* components/imu/icm42688/driver.c */

#include "driver.h"

#if defined(CONFIG_USE_ICM42688)

#include <driver/spi_master.h>
#include <esp_err.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "../../common/common.h"
#include "../../core/system_console/system_console.h"
#include "../../interfaces/interfaces.h"

/*
 * The most significat byte is placed at the lowest address
 * in other words, the most significant byte is "first", on even indexes
 */
#define int16_val_big_endian(v, idx)   ((int16_t) (((uint8_t) v[2 * idx] << 8) | v[2 * idx + 1]))

/************************************************/
/* Константы */
#define SPI_TimeOut                    50  // time delay to SPI Receive-Transmit function
#define NOT_SET                        -123

/////////////////////////////////////////////////////////////
////////////////////14.1 DEVICE_CONFIG///////////////////////
/////////////////////////////////////////////////////////////
#define SPI_MODE_03_VAL                0b00000000  // Mode 0 and Mode 3
#define SPI_MODE_12_VAL                0b00000001  // Mode 1 and Mode 2
#define SOFT_RESET_DIS                 0b00000000  // 0: Normal (default)
#define SOFT_RESET_EN                  0b00000001  // 1: Enable reset

/////////////////////////////////////////////////////////////
/////////////////////14.2 DRIVE_CONFIG///////////////////////
/////////////////////////////////////////////////////////////
#define SPI_SLEW_RATE20_60             0b00000000  // 000: 20ns-60ns
#define SPI_SLEW_RATE12_36             0b00000001  // 001: 12ns-36ns
#define SPI_SLEW_RATE6_18              0b00000010  // 010: 6ns-18ns
#define SPI_SLEW_RATE4_12              0b00000011  // 011: 4ns-12ns
#define SPI_SLEW_RATE2_6               0b00000100  // 100: 2ns-6ns
#define SPI_SLEW_RATE2                 0b00000101  // 101: < 2ns

/////////////////////////////////////////////////////////////
///////////////////////14.3 INT_CONFIG///////////////////////
/////////////////////////////////////////////////////////////
// INT2 interrupt mode
#define INT2_PulsedMode                0b00000000  // 0: Pulsed mode
#define INT2_LatchedMode               0b00000001  // 1: Latched mode
// INT2 drive circuit
#define INT2_OpenDrain                 0b00000000  // 0: Open drain
#define INT2_PushPull                  0b00000001  // 1: Push pull
// INT2 interrupt polarity
#define INT2_ActiveLowPolarity         0b00000000  // 0: Active low (default)
#define INT2_ActiveHighPolarity        0b00000001  // 0: Active low (default)
// INT1 interrupt mode
#define INT1_PulsedMode                0b00000000  // 0: Pulsed mode
#define INT1_LatchedMode               0b00000001  // 1: Latched mode
// INT1 drive circuit
#define INT1_OpenDrain                 0b00000000  // 0: Open drain
#define INT1_PushPull                  0b00000001  // 1: Push pull
// INT1 interrupt polarity
#define INT1_ActiveLowPolarity         0b00000000  // 0: Active low (default)
#define INT1_ActiveHighPolarity        0b00000001  // 1: Active high

/////////////////////////////////////////////////////////////
///////////////////////14.36 PWR_MGMT0///////////////////////
/////////////////////////////////////////////////////////////
#define TEMP_SENSOR_EN                 0b00000000  // Temperature sensor is enabled (default) 14.36 datasheet
#define TEMP_SENSOR_DIS                0b00000001  // Temperature sensor is disabled 14.36 datasheet
// break
#define IDLE_MODE_ON                   0b00000001  // RC oscillator is powered on even if Accel and Gyro are powered off.
#define IDLE_MODE_OFF                  0b00000000  // (default) When Accel and Gyro are powered off, the chip will go to OFF state

// break
#define GYRO_MODE_OFF                  0b00000000  // Turns gyroscope off 14.36 datasheet
#define GYRO_MODE_STAND_BY             0b00000001  // Places gyroscope in Standby Mode 14.36 datasheet
#define GYRO_MODE_LOW_NOISE            0b00000011  // Places gyroscope in Low Noise (LN) Mode Mode 14.36 datasheet
/* Gyroscope needs to be kept ON for a minimum of 45ms. When transitioning
from OFF to any of the other modes, do not issue any register writes for 200µs. */
// break
#define ACCEL_MODE_OFF_DEFAULT         0b00000000  // Turns accelerometer off 14.36 datasheet (default)
#define ACCEL_MODE_OFF                 0b00000001  // Turns accelerometer off 14.36 datasheet
#define ACCEL_MODE_LOW_POWER           0b00000010  // Places accelerometer in Low Power (LP) Mode 14.36 datasheet
#define ACCEL_MODE_LOW_NOISE           0b00000011  // Places accelerometer in Low Noise (LN) Mode 14.36 datasheet
/* When transitioning from OFF to any of the other modes, do not issue any register writes for 200µs. */

////////////////////////////////////////////////////////////////
///////////////////////14.37 GYRO_CONFIG0///////////////////////
////////////////////////////////////////////////////////////////
// Full scale select for gyroscope UI interface output
#define GYRO_FS_SEL_2k_DPS             0b00000000  // ±2000dps (default)
#define GYRO_FS_SEL_1k_DPS             0b00000001  // ±1000dps
#define GYRO_FS_SEL_500_DPS            0b00000010  // ±500dps
#define GYRO_FS_SEL_250_DPS            0b00000011  // ±250dps
#define GYRO_FS_SEL_125_DPS            0b00000100  // ±125dps
#define GYRO_FS_SEL_62_DPS             0b00000101  // ±62.5dps
#define GYRO_FS_SEL_31_DPS             0b00000110  // ±31.25dps
#define GYRO_FS_SEL_15_DPS             0b00000111  // ±15.625dps
// Gyroscope ODR selection for UI interface output
#define GYRO_ODR_32kHz                 0b00000001  // 32kHz
#define GYRO_ODR_16kHz                 0b00000010  // 16kHz
#define GYRO_ODR_8kHz                  0b00000011  // 8kHz
#define GYRO_ODR_4kHz                  0b00000100  // 4kHz
#define GYRO_ODR_2kHz                  0b00000101  // 2kHz
#define GYRO_ODR_1kHz                  0b00000110  // 1kHz (default)
#define GYRO_ODR_200Hz                 0b00000111  // 200Hz
#define GYRO_ODR_100Hz                 0b00001000  // 100Hz
#define GYRO_ODR_50Hz                  0b00001001  // 50Hz
#define GYRO_ODR_25Hz                  0b00001010  // 25Hz
#define GYRO_ODR_12Hz                  0b00001011  // 12.5kHz
#define GYRO_ODR_500Hz                 0b00001111  // 500Hz

////////////////////////////////////////////////////////////////
//////////////////////14.38 ACCEL_CONFIG0///////////////////////
////////////////////////////////////////////////////////////////
// Full scale select for accelerometer UI interface output
#define ACCEL_FS_SEL_16g               0b00000000  // 16g(default)
#define ACCEL_FS_SEL_8g                0b00000001  // 8g
#define ACCEL_FS_SEL_4g                0b00000010  // 4g
#define ACCEL_FS_SEL_2g                0b00000011  // 2g
// Accelerometer ODR selection for UI interface output
#define ACCEL_ODR_32kHz                0b00000001  // 32kHz (LN mode)
#define ACCEL_ODR_16kHz                0b00000010  // 16kHz (LN mode)
#define ACCEL_ODR_8kHz                 0b00000011  // 8kHz (LN mode)
#define ACCEL_ODR_4kHz                 0b00000100  // 4kHz (LN mode)
#define ACCEL_ODR_2kHz                 0b00000101  // 2kHz (LN mode)
#define ACCEL_ODR_1kHz                 0b00000110  // 1kHz (LN mode)(default)
#define ACCEL_ODR_200Hz                0b00000111  // 200Hz (LP or LN mode)
#define ACCEL_ODR_100Hz                0b00001000  // 100Hz (LP or LN mode)
#define ACCEL_ODR_50Hz                 0b00001001  // 50Hz (LP or LN mode)
#define ACCEL_ODR_25Hz                 0b00001010  // 25Hz (LP or LN mode)
#define ACCEL_ODR_12Hz                 0b00001011  // 12.5Hz (LP or LN mode)
#define ACCEL_ODR_6Hz                  0b00001100  // 6.25Hz (LP mode)
#define ACCEL_ODR_3Hz                  0b00001101  // 3.125Hz (LP mode)
#define ACCEL_ODR_1Hz                  0b00001110  // 1.562Hz (LP mode)
#define ACCEL_ODR_500Hz                0b00001111  // 500Hz (LP or LNmode)


////////////////////////////////////////////////////////////////
///////////////////////14.39 GYRO_CONFIG1///////////////////////
////////////////////////////////////////////////////////////////
#define TEMP_FILT_BW_4000Hz            0b00000000  // 000: DLPF BW = 4000Hz; DLPF Latency = 0.125ms (default)
#define TEMP_FILT_BW_170Hz             0b00000001  // 001: DLPF BW = 170Hz;  DLPF Latency = 1ms
#define TEMP_FILT_BW_82Hz              0b00000010  // 010: DLPF BW = 82Hz;   DLPF Latency = 2ms
#define TEMP_FILT_BW_40Hz              0b00000011  // 011: DLPF BW = 40Hz;   DLPF Latency = 4ms
#define TEMP_FILT_BW_20Hz              0b00000100  // 100: DLPF BW = 20Hz;   DLPF Latency = 8ms
#define TEMP_FILT_BW_10Hz              0b00000101  // 101: DLPF BW = 10Hz;   DLPF Latency = 16ms
#define TEMP_FILT_BW_5Hz               0b00000110  // 110: DLPF BW = 5Hz;    DLPF Latency = 32ms
#define TEMP_FILT_BW_5Hz_SEC           0b00000111  // 111: DLPF BW = 5Hz;    DLPF Latency = 32ms
// Selects order of GYRO UI filter
#define GYRO_UI_FILT_ORD_1             0b00000000  // 00: 1st Order
#define GYRO_UI_FILT_ORD_2             0b00000001  // 01: 2nd Order
#define GYRO_UI_FILT_ORD_3             0b00000010  // 10: 3rd Order
// Selects order of GYRO DEC2_M2 Filter
#define GYRO_DEC2_M2_ORDER             0b00000010  // 10: 3rd Order



////////////////////////////////////////////////////////////////
/////////////////14.40 GYRO_ACCEL_CONFIG0///////////////////////
////////////////////////////////////////////////////////////////
// Bandwidth for Accel LPF
#define ACCEL_UI_FILT_BW_0             0b00000000  // LN Mode: 0 BW=ODR/2;                       LP Mode: 0 Reserved
#define ACCEL_UI_FILT_BW_1             0b00000001  // LN Mode: 1 BW=max(400Hz, ODR)/4 (default); LP Mode: 1 1x AVG filter (default)
#define ACCEL_UI_FILT_BW_2             0b00000010  // LN Mode: 2 BW=max(400Hz, ODR)/5;           LP Mode: 2 to 5 Reserved
#define ACCEL_UI_FILT_BW_3             0b00000011  // LN Mode: 3 BW=max(400Hz, ODR)/8
#define ACCEL_UI_FILT_BW_4             0b00000100  // LN Mode: 4 BW=max(400Hz, ODR)/10
#define ACCEL_UI_FILT_BW_5             0b00000101  // LN Mode: 5 BW=max(400Hz, ODR)/16
#define ACCEL_UI_FILT_BW_6             0b00000110  // LN Mode: 6 BW=max(400Hz, ODR)/20;          LP Mode: 6 16x AVG filter
#define ACCEL_UI_FILT_BW_7             0b00000111  // LN Mode: 7 BW=max(400Hz, ODR)/40;          LP Mode: 7 to 15 Reserved
#define ACCEL_UI_FILT_BW_14            0b00001110  // LN Mode: 14 Low Latency option: Trivial decimation @ ODR of Dec2 filter output. Dec2 runs at max(400Hz, ODR)
#define ACCEL_UI_FILT_BW_15            0b00001111  // LN Mode: 15 Low Latency option: Trivial decimation @ ODR of Dec2 filter output. Dec2 runs at max(200Hz, 8*ODR)
// Bandwidth for Gyro LPF
#define GYRO_UI_FILT_BW_0              0b00000000  // LN Mode: 0 BW=ODR/2
#define GYRO_UI_FILT_BW_1              0b00000001  // LN Mode: 1 BW=max(400Hz, ODR)/4 (default)
#define GYRO_UI_FILT_BW_2              0b00000010  // LN Mode: 2 BW=max(400Hz, ODR)/5
#define GYRO_UI_FILT_BW_3              0b00000011  // LN Mode: 3 BW=max(400Hz, ODR)/8
#define GYRO_UI_FILT_BW_4              0b00000100  // LN Mode: 4 BW=max(400Hz, ODR)/10
#define GYRO_UI_FILT_BW_5              0b00000101  // LN Mode: 5 BW=max(400Hz, ODR)/16
#define GYRO_UI_FILT_BW_6              0b00000110  // LN Mode: 6 BW=max(400Hz, ODR)/20
#define GYRO_UI_FILT_BW_7              0b00000111  // LN Mode: 7 BW=max(400Hz, ODR)/40
#define GYRO_UI_FILT_BW_14             0b00001110  // LN Mode: 14 Low Latency option: Trivial decimation @ ODR of Dec2 filter output. Dec2 runs at max(400Hz, ODR)
#define GYRO_UI_FILT_BW_15             0b00001111  // LN Mode: 15 Low Latency option: Trivial decimation @ ODR of Dec2 filter output. Dec2 runs at max(200Hz, 8*ODR)

////////////////////////////////////////////////////////////////
//////////////////////14.41 ACCEL_CONFIG1///////////////////////
////////////////////////////////////////////////////////////////
// Selects order of ACCEL UI filter
#define ACCEL_UI_FILT_ORD_1st          0b00000000  // 00: 1st Order
#define ACCEL_UI_FILT_ORD_2nd          0b00000001  // 01: 2nd Order
#define ACCEL_UI_FILT_ORD_3rd          0b00000010  // 10: 3rd Order
// Order of Accelerometer DEC2_M2 filter
#define ACCEL_DEC2_M2_ORDER            0b00000010  // 10: 3rd order


////////////////////////////////////////////////////////////////
////////////////////////14.49 INT_CONFIG0///////////////////////
////////////////////////////////////////////////////////////////
// Data Ready Interrupt Clear Option (latched mode)
#define DataReadyIntrptClearBRdef      0b00000000  // 00: Clear on Status Bit Read (default)
#define DataReadyIntrptClearBR         0b00000001  // 01: Clear on Status Bit Read
#define DataReadyIntrptClearCSR        0b00000010  // 10: Clear on Sensor Register Read
#define DataReadyIntrptClearBT_SR      0b00000011  // 11: Clear on Status Bit Read AND on Sensor Register read
// FIFO Threshold Interrupt Clear Option (latched mode)
#define FIFO_ThresholdIntrptClearBRdef 0b00000000  // 00: Clear on Status Bit Read (default)
#define FIFO_IntrptClearBR             0b00000001  // 01: Clear on Status Bit Read
#define FIFO_IntrptClear1Byte          0b00000010  // 10: Clear on FIFO data 1Byte Read
#define FIFO_IntrptClearBR1Byte        0b00000011  // 11: Clear on Status Bit Read AND on FIFO data 1 byte read
// FIFO Full Interrupt Clear Option (latched mode)
#define FIFO_FULL_INT_CLEAR_BRdef      0b00000000  // 00: Clear on Status Bit Read (default)
#define FIFO_FULL_INT_CLEAR_BR         0b00000001  // 01: Clear on Status Bit Read
#define FIFO_FULL_INT_CLEAR_1Byte      0b00000010  // 10: Clear on FIFO data 1Byte Read
#define FIFO_FULL_INT_CLEAR_BR1Byte    0b00000011  // 11: Clear on Status Bit Read AND on FIFO data 1 byte read


////////////////////////////////////////////////////////////////
////////////////////////14.50 INT_CONFIG1///////////////////////
////////////////////////////////////////////////////////////////
// Interrupt pulse duration
#define INT_TPULSE_DURATION_100        0b00000000  // 0: Interrupt pulse duration is 100µs. Use only if ODR < 4kHz. (Default)
#define INT_TPULSE_DURATION_8          0b00000001  // 1: Interrupt pulse duration is 8 µs. Required if ODR ≥ 4kHz, optional for ODR < 4kHz.
// Interrupt de-assertion duration
#define INT_TDEASSERT_SET_MODE         0b00000000  // 0: (default) The interrupt de-assertion duration is set to a minimum of 100µs. Use only if ODR < 4kHz. (Default)
#define INT_TDEASSERT_DISABLE_MODE     0b00000001  // 1: Disables de-assert duration. Required if ODR ≥ 4kHz, optional for ODR <4kHz.
//
#define INT_ASYNC_RESET_MODE           0b00000000  // User should change setting to 0 from default setting of 1, for proper INT1 and INT2 pin operation


////////////////////////////////////////////////////////////////
////////////////////////14.51 INT_SOURCE0///////////////////////
////////////////////////////////////////////////////////////////
#define UI_FSYNK_ToINT1_DISABLE        0b00000000  // 0: UI FSYNC interrupt not routed to INT1
#define UI_FSYNK_ToINT1_ENABLE         0b00000001  // 1: UI FSYNC interrupt routed to INT1
#define PLL_RDY_INT1_DISABLE           0b00000000  // 0: PLL ready interrupt not routed to INT1
#define PLL_RDY_INT1_ENABLE            0b00000001  // 1: PLL ready interrupt routed to INT1
#define RESET_DONE_INT1_DISABLE        0b00000000  // 0: Reset done interrupt not routed to INT1
#define RESET_DONE_INT1_ENABLE         0b00000001  // 1: Reset done interrupt routed to INT1
#define UI_DRDY_INT1_DISABLE           0b00000000  // 0: UI data ready interrupt not routed to INT1
#define UI_DRDY_INT1_ENABLE            0b00000001  // 1: UI data ready interrupt routed to INT1
#define FIFO_THS_INT1_DISABLE          0b00000000  // 0: FIFO threshold interrupt not routed to INT1
#define FIFO_THS_INT1_ENABLE           0b00000001  // 1: FIFO threshold interrupt routed to INT1
#define FIFO_FULL_INT1_DISABLE         0b00000000  // 0: FIFO full interrupt not routed to INT1
#define FIFO_FULL_INT1_ENABLE          0b00000001  // 1: FIFO full interrupt routed to INT1
#define UI_AGC_RDY_INT1_DISABLE        0b00000000  // 0: UI AGC ready interrupt not routed to INT1
#define UI_AGC_RDY_INT1_ENABLE         0b00000001  // 1: UI AGC ready interrupt routed to INT1


////////////////////////////////////////////////////////////////
////////////////////////14.53 INT_SOURCE3///////////////////////
////////////////////////////////////////////////////////////////
#define UI_FSYNK_ToINT2_DISABLE        0b00000000  // 0: UI FSYNC interrupt not routed to INT2
#define UI_FSYNK_ToINT2_ENABLE         0b00000001  // 1: UI FSYNC interrupt routed to INT2
#define PLL_RDY_INT2_DISABLE           0b00000000  // 0: PLL ready interrupt not routed to INT2
#define PLL_RDY_INT2_ENABLE            0b00000001  // 1: PLL ready interrupt routed to INT2
#define RESET_DONE_INT2_DISABLE        0b00000000  // 0: Reset done interrupt not routed to INT2
#define RESET_DONE_INT2_ENABLE         0b00000001  // 1: Reset done interrupt routed to INT2
#define UI_DRDY_INT2_DISABLE           0b00000000  // 0: UI data ready interrupt not routed to INT2
#define UI_DRDY_INT2_ENABLE            0b00000001  // 1: UI data ready interrupt routed to INT2
#define FIFO_THS_INT2_DISABLE          0b00000000  // 0: FIFO threshold interrupt not routed to INT2
#define FIFO_THS_INT2_ENABLE           0b00000001  // 1: FIFO threshold interrupt routed to INT2
#define FIFO_FULL_INT2_DISABLE         0b00000000  // 0: FIFO full interrupt not routed to INT2
#define FIFO_FULL_INT2_ENABLE          0b00000001  // 1: FIFO full interrupt routed to INT2
#define UI_AGC_RDY_INT2_DISABLE        0b00000000  // 0: UI AGC ready interrupt not routed to INT2
#define UI_AGC_RDY_INT2_ENABLE         0b00000001  // 1: UI AGC ready interrupt routed to INT2


////////////////////////////////////////////////////////////////
///////////////////////14.59 REG_BANK_SEL///////////////////////
////////////////////////////////////////////////////////////////
#define BANK_0                         0b00000000  // bank0(default) 14.59 REG_BANK_SEL
#define BANK_1                         0b00000001  // bank1 14.59 REG_BANK_SEL
#define BANK_2                         0b00000010  // bank2 14.59 REG_BANK_SEL
#define BANK_3                         0b00000011  // bank3 14.59 REG_BANK_SEL
#define BANK_4                         0b00000100  // bank4 14.59 REG_BANK_SEL

////////////////////////////////////////////////////////////////
//////////////////////15.1 SENSOR_CONFIG0///////////////////////
////////////////////////////////////////////////////////////////
#define ZG_DISABLE_FALSE               0b00000001  // 0: Z gyroscope is on
#define ZG_DISABLE_TRUE                0b00000000  // 1: Z gyroscope is disabled
#define YG_DISABLE_FALSE               0b00000001  // 0: Y gyroscope is on
#define YG_DISABLE_TRUE                0b00000000  // 1: Y gyroscope is disabled
#define XG_DISABLE_FALSE               0b00000001  // 0: X gyroscope is on
#define XG_DISABLE_TRUE                0b00000000  // 1: X gyroscope is disabled
#define ZA_DISABLE_FALSE               0b00000001  // 0: Z accelerometer is on
#define ZA_DISABLE_TRUE                0b00000000  // 1: Z accelerometer is disabled
#define YA_DISABLE_FALSE               0b00000001  // 0: Y accelerometer is on
#define YA_DISABLE_TRUE                0b00000000  // 1: Y accelerometer is disabled
#define XA_DISABLE_FALSE               0b00000001  // 0: X accelerometer is on
#define XA_DISABLE_TRUE                0b00000000  // 1: X accelerometer is disabled

////////////////////////////////////////////////////////////////
//////////////////15.10 GYRO_CONFIG_STATIC10////////////////////
////////////////////////////////////////////////////////////////
#define GYRO_NF_BW_1449Hz              0b00000000  // Notch Filter Bandwidth 1449 Hz. (chapter 5.2)
#define GYRO_NF_BW_680Hz               0b00000001  // Notch Filter Bandwidth 680 Hz. (chapter 5.2)
#define GYRO_NF_BW_329Hz               0b00000010  // Notch Filter Bandwidth 329 Hz. (chapter 5.2)
#define GYRO_NF_BW_162Hz               0b00000011  // Notch Filter Bandwidth 162 Hz. (chapter 5.2)
#define GYRO_NF_BW_80Hz                0b00000100  // Notch Filter Bandwidth 80 Hz. (chapter 5.2)
#define GYRO_NF_BW_40Hz                0b00000101  // Notch Filter Bandwidth 40 Hz. (chapter 5.2)
#define GYRO_NF_BW_20Hz                0b00000110  // Notch Filter Bandwidth 20 Hz. (chapter 5.2)
#define GYRO_NF_BW_10Hz                0b00000111  // Notch Filter Bandwidth 10 Hz. (chapter 5.2)


////////////////////////////////////////////////////////////////
//////////////////15.2 GYRO_CONFIG_STATIC2//////////////////////
////////////////////////////////////////////////////////////////
#define GYRO_AAF_ENABLE                0b00000000  // Enable gyroscope ANTI-ALIAS FILTER
#define GYRO_AAF_DISABLE               0b00000001  // Disable gyroscope ANTI-ALIAS FILTER
#define GYRO_NF_ENABLE                 0b00000000  // Enable Notch Filter 15.2
#define GYRO_NF_DISABLE                0b00000001  // Disable Notch Filter

////////////////////////////////////////////////////////////////
////////////////////15.17 INTF_CONFIG4//////////////////////////
////////////////////////////////////////////////////////////////
#define SPI_AP_3WIRE_MODE              0b00000000  // 0: AP interface uses 3-wire SPI mode
#define SPI_AP_4WIRE_MODE              0b00000001  // 1: AP interface uses 4-wire SPI mode(default)


////////////////////////////////////////////////////////////////
////////////////16.1 ACCEL_CONFIG_STATIC2///////////////////////
////////////////////////////////////////////////////////////////
#define ACCEL_AAF_ENABLE               0b00000000  // Ensable ANTI-ALIAS FILTER
#define ACCEL_AAF_DISABLE              0b00000001  // Disable ANTI-ALIAS FILTER


////////////////////////////////////////////////////////////////
////////5.4 USER PROGRAMMABLE OFFSET 18.18 - 18.26//////////////
////////////////////////////////////////////////////////////////
#define ZERO_USER_OFFSET               0x000  // now offset


/************************************************/
/* Адреса регистров */

// Accesible from all user banks
#define REG_BANK_SEL                   0x76
// break
#define UB0_REG_WHO_AM_I               0x75  // регистр хранит device ID
#define WHO_AM_I                       0x47  // expected value in UB0_REG_WHO_AM_I reg


// User Bank 0
#define UB0_REG_DEVICE_CONFIG          0x11
// break
#define UB0_REG_DRIVE_CONFIG           0x13
#define UB0_REG_INT_CONFIG             0x14
// break
#define UB0_REG_FIFO_CONFIG            0x16
// break
#define UB0_REG_TEMP_DATA1             0x1D
#define UB0_REG_TEMP_DATA0             0x1E
#define UB0_REG_ACCEL_DATA_X1          0x1F
#define UB0_REG_ACCEL_DATA_X0          0x20
#define UB0_REG_ACCEL_DATA_Y1          0x21
#define UB0_REG_ACCEL_DATA_Y0          0x22
#define UB0_REG_ACCEL_DATA_Z1          0x23
#define UB0_REG_ACCEL_DATA_Z0          0x24
#define UB0_REG_GYRO_DATA_X1           0x25
#define UB0_REG_GYRO_DATA_X0           0x26
#define UB0_REG_GYRO_DATA_Y1           0x27
#define UB0_REG_GYRO_DATA_Y0           0x28
#define UB0_REG_GYRO_DATA_Z1           0x29
#define UB0_REG_GYRO_DATA_Z0           0x2A
#define UB0_REG_TMST_FSYNCH            0x2B
#define UB0_REG_TMST_FSYNCL            0x2C
#define UB0_REG_INT_STATUS             0x2D
#define UB0_REG_FIFO_COUNTH            0x2E
#define UB0_REG_FIFO_COUNTL            0x2F
#define UB0_REG_FIFO_DATA              0x30
#define UB0_REG_APEX_DATA0             0x31
#define UB0_REG_APEX_DATA1             0x32
#define UB0_REG_APEX_DATA2             0x33
#define UB0_REG_APEX_DATA3             0x34
#define UB0_REG_APEX_DATA4             0x35
#define UB0_REG_APEX_DATA5             0x36
#define UB0_REG_INT_STATUS2            0x37
#define UB0_REG_INT_STATUS3            0x38
// break
#define UB0_REG_SIGNAL_PATH_RESET      0x4B
#define UB0_REG_INTF_CONFIG0           0x4C
#define UB0_REG_INTF_CONFIG1           0x4D
#define UB0_REG_PWR_MGMT0              0x4E
#define UB0_REG_GYRO_CONFIG0           0x4F
#define UB0_REG_ACCEL_CONFIG0          0x50
#define UB0_REG_GYRO_CONFIG1           0x51
#define UB0_REG_GYRO_ACCEL_CONFIG0     0x52
#define UB0_REG_ACCEL_CONFIG1          0x53
#define UB0_REG_TMST_CONFIG            0x54
// break
#define UB0_REG_APEX_CONFIG0           0x56
#define UB0_REG_SMD_CONFIG             0x57
// break
#define UB0_REG_FIFO_CONFIG1           0x5F
#define UB0_REG_FIFO_CONFIG2           0x60
#define UB0_REG_FIFO_CONFIG3           0x61
#define UB0_REG_FSUNC_CONFIG           0x62
#define UB0_REG_INT_CONFIG0            0x63
#define UB0_REG_INT_CONFIG1            0x64
#define UB0_REG_INT_SOURCE0            0x65
#define UB0_REG_INT_SOURCE1            0x66
// break
#define UB0_REG_INT_SOURCE3            0x68
#define UB0_REG_INT_SOURCE4            0x69
// break
#define UB0_REG_FIFO_LOST_PKT0         0x6C
#define UB0_REG_FIFO_LOST_PKT1         0x6D
// break
#define UB0_REG_SELF_TEST_CONFIG       0x70



// User Bank 1
#define UB1_REG_SENSOR_CONFIG0         0x03
// break
#define UB1_REG_GYRO_CONFIG_STATIC2    0x0B
#define UB1_REG_GYRO_CONFIG_STATIC3    0x0C
#define UB1_REG_GYRO_CONFIG_STATIC4    0x0D
#define UB1_REG_GYRO_CONFIG_STATIC5    0x0E
#define UB1_REG_GYRO_CONFIG_STATIC6    0x0F
#define UB1_REG_GYRO_CONFIG_STATIC7    0x10
#define UB1_REG_GYRO_CONFIG_STATIC8    0x11
#define UB1_REG_GYRO_CONFIG_STATIC9    0x12
#define UB1_REG_GYRO_CONFIG_STATIC10   0x13
// break
#define UB1_REG_XG_ST_DATA             0x5F
#define UB1_REG_YG_ST_DATA             0x60
#define UB1_REG_ZG_ST_DATA             0x61
#define UB1_REG_TMSTVAL0               0x62
#define UB1_REG_TMSTVAL1               0x63
#define UB1_REG_TMSTVAL2               0x64
// break
#define UB1_REG_INTF_CONFIG4           0x7A
#define UB1_REG_INTF_CONGIG5           0x7B
#define UB1_REG_INTF_CONGIG6           0x7C



// User Bank 2
#define UB2_REG_ACCEL_CONFIG_STATIC2   0x03
#define UB2_REG_ACCEL_CONFIG_STATIC3   0x04
#define UB2_REG_ACCEL_CONFIG_STATIC4   0x05
// break
#define UB2_REG_XA_ST_DATA             0x3B
#define UB2_REG_YA_ST_DATA             0x3C
#define UB2_REG_ZA_ST_DATA             0x3D

// User Bank 3
#define UB3_REG_CLKDIV                 0x2A

// User Bank 4
#define UB4_REG_APEX_CONFIG1           0x40
#define UB4_REG_APEX_CONFIG2           0x41
#define UB4_REG_APEX_CONFIG3           0x42
#define UB4_REG_APEX_CONFIG4           0x43
#define UB4_REG_APEX_CONFIG5           0x44
#define UB4_REG_APEX_CONFIG6           0x45
#define UB4_REG_APEX_CONFIG7           0x46
#define UB4_REG_APEX_CONFIG8           0x47
#define UB4_REG_APEX_CONFIG9           0x48
// break
#define UB4_REG_ACCEL_WOM_X_THR        0x4A
#define UB4_REG_ACCEL_WOM_Y_THR        0x4B
#define UB4_REG_ACCEL_WOM_Z_THR        0x4C
#define UB4_REG_INT_SOURCE6            0x4D
#define UB4_REG_INT_SOURCE7            0x4E
#define UB4_REG_INT_SOURCE8            0x4F
#define UB4_REG_INT_SOURCE9            0x50
#define UB4_REG_INT_SOURCE10           0x51
// break
#define UB4_REG_OFFSET_USER0           0x77
#define UB4_REG_OFFSET_USER1           0x78
#define UB4_REG_OFFSET_USER2           0x79
#define UB4_REG_OFFSET_USER3           0x7A
#define UB4_REG_OFFSET_USER4           0x7B
#define UB4_REG_OFFSET_USER5           0x7C
#define UB4_REG_OFFSET_USER6           0x7D
#define UB4_REG_OFFSET_USER7           0x7E
#define UB4_REG_OFFSET_USER8           0x7F

/************************************************/
/* Глобальная переменная для хранения SPI дескриптора */
spi_device_handle_t ICM42688_SPI_Handle = NULL;
/* Хэндлер семафора для ICM42688 модуля */
SemaphoreHandle_t ICM42688_SPI_SemaphoreHandler;

/* ********************************************************** */
/* Семафор для работы прерывания IMU */
SemaphoreHandle_t ICM42688_Int_Semaphore;

void ICM42688_Enable_SPI_Mode0(void);
void ICM42688_Set_Accel_Filters(void);
void ICM42688_Set_Gyro_Filters(void);
void ICM42688_Configure(void);

/* ------------------ Внутренний массив для IMU ------------------ */
#if defined(CONFIG_USE_ICM42688)
nvs_entry_t imu_entries[] = {
    {"Action", &config.Device_00_00_000_00.ICM42688.Action, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.Action), NULL},
    {"ConstSettings", &config.Device_00_00_000_00.ICM42688.ConstSettings.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.ConstSettings.word),
     SetConstSettings},
    {"TempSensor", &config.Device_00_00_000_00.ICM42688.TempSensor.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.TempSensor.word),
     SetTempSensor},
    {"AccelSettings", &config.Device_00_00_000_00.ICM42688.AccelSettings.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.AccelSettings.word),
     SetAccelSettings},
    {"GyroSettings", &config.Device_00_00_000_00.ICM42688.GyroSettings.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.GyroSettings.word),
     SetGyroSettings},
    {"GyroAxisX", &config.Device_00_00_000_00.ICM42688.GyroAxisX.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.GyroAxisX.word), SetGyroAxisX},
    {"GyroAxisY", &config.Device_00_00_000_00.ICM42688.GyroAxisY.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.GyroAxisY.word), SetGyroAxisY},
    {"GyroAxisZ", &config.Device_00_00_000_00.ICM42688.GyroAxisZ.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.GyroAxisZ.word), SetGyroAxisZ},
    {"AccelAxisX", &config.Device_00_00_000_00.ICM42688.AccelAxisX.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.AccelAxisX.word),
     SetAccelAxisX},
    {"AccelAxisY", &config.Device_00_00_000_00.ICM42688.AccelAxisY.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.AccelAxisY.word),
     SetAccelAxisY},
    {"AccelAxisZ", &config.Device_00_00_000_00.ICM42688.AccelAxisZ.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.AccelAxisZ.word),
     SetAccelAxisZ},
    {"GyroNF", &config.Device_00_00_000_00.ICM42688.GyroNF.word, NVS_TYPE_U32, sizeof(config.Device_00_00_000_00.ICM42688.GyroNF.word), SetGyroSettings},

    {NULL, NULL, 0, 0, NULL} /* Завершающий элемент */
};
#endif

#pragma pack(push, 1)
/************************************************/
const ICM42688_t ICM42688_DefaultConfig = {
    .Action        = 0,
    .ConstSettings = {.bitfield =
                          {
                              .IDLE                  = IDLE_MODE_OFF,               // PWR_MGMT0: RC oscillator off
                              .TEMP_DIS              = TEMP_SENSOR_EN,              // PWR_MGMT0: Temp sensor enabled
                              .INT1_MODE             = INT1_PulsedMode,             // INT_CONFIG: Pulsed mode
                              .INT1_DRIVE_CIRCUIT    = INT1_PushPull,               // INT_CONFIG: Open drain
                              .INT1_POLARITY         = INT1_ActiveLowPolarity,      // INT_CONFIG: Active low
                              .UI_FSYNC_INT1_EN      = UI_FSYNK_ToINT2_DISABLE,     // INT_SOURCE0: disabled
                              .PLL_RDY_INT1_EN       = PLL_RDY_INT1_DISABLE,        // INT_SOURCE0: disabled
                              .RESET_DONE_INT1_EN    = RESET_DONE_INT1_DISABLE,     // INT_SOURCE0: disabled
                              .UI_DRDY_INT1_EN       = UI_DRDY_INT1_ENABLE,         // INT_SOURCE0: enabled
                              .FIFO_THS_INT1_EN      = FIFO_THS_INT1_DISABLE,       // INT_SOURCE0: disabled
                              .FIFO_FULL_INT1_EN     = FIFO_FULL_INT1_DISABLE,      // INT_SOURCE0: disabled
                              .UI_AGC_RDY_INT1_EN    = UI_AGC_RDY_INT1_DISABLE,     // INT_SOURCE0: disabled
                              .INT2_MODE             = INT2_PulsedMode,             // INT_CONFIG: Pulsed mode
                              .INT2_DRIVE_CIRCUIT    = INT2_OpenDrain,              // INT_CONFIG: Open drain
                              .INT2_POLARITY         = INT2_ActiveLowPolarity,      // INT_CONFIG: Active low
                              .UI_FSYNC_INT2_EN      = UI_FSYNK_ToINT2_DISABLE,     // INT_SOURCE3: disabled
                              .PLL_RDY_INT2_EN       = PLL_RDY_INT2_DISABLE,        // INT_SOURCE3: disabled
                              .RESET_DONE_INT2_EN    = RESET_DONE_INT2_DISABLE,     // INT_SOURCE3: disabled
                              .UI_DRDY_INT2_EN       = UI_DRDY_INT2_DISABLE,        // INT_SOURCE3: disabled
                              .FIFO_THS_INT2_EN      = FIFO_THS_INT2_DISABLE,       // INT_SOURCE3: disabled
                              .FIFO_FULL_INT2_EN     = FIFO_FULL_INT2_DISABLE,      // INT_SOURCE3: disabled
                              .UI_AGC_RDY_INT2_EN    = UI_AGC_RDY_INT2_DISABLE,     // INT_SOURCE3: disabled
                              .SPI_AP_4WIRE          = SPI_AP_4WIRE_MODE,           // INTF_CONFIG4: default 4-wire mode
                              .SPI_SLEW_RATE         = SPI_SLEW_RATE2,              // DRIVE_CONFIG: <2ns (default)
                              .SPI_MODE              = SPI_MODE_03_VAL,             // DEVICE_CONFIG: Mode0/3 default
                              .UI_DRDY_INT_CLEAR     = DataReadyIntrptClearCSR,     // INT_CONFIG0: Clear on Status Bit Read (default)
                              .INT_TPULSE_DURATION   = INT_TPULSE_DURATION_8,       // INT_CONFIG1: 100µs (default)
                              .INT_TDEASSERT_DISABLE = INT_TDEASSERT_DISABLE_MODE,  // INT_CONFIG1: de-assertion enabled (default)
                              .INT_ASYNC_RESET       = INT_ASYNC_RESET_MODE,        // INT_CONFIG1: set to 0 for proper INT operation
                          }},

    .TempSensor    = {.bitfield =
                          {
                              .FILT_BW = TEMP_FILT_BW_4000Hz,  // default: DLPF BW = 4000Hz (000)
                              .DATA    = 0,                    // default reset value
                       }},

    .AccelSettings = {.bitfield =
                          {
                              .ACCEL_MODE        = ACCEL_MODE_LOW_NOISE,   // OFF (default)
                              .ACCEL_FS_SEL      = ACCEL_FS_SEL_16g,       // ±16g (default)
                              .ACCEL_ODR         = ACCEL_ODR_1kHz,         // 1 kHz LN mode (default)
                              .ACCEL_AAF_DIS     = ACCEL_AAF_ENABLE,       // Anti-alias filter enabled (default)
                              .ACCEL_AAF_Delt    = 1,                      // полоса пропускания
                              .ACCEL_UI_FILT_ORD = ACCEL_UI_FILT_ORD_1st,  // 2st order (default)
                              .ACCEL_UI_FILT_BW  = ACCEL_UI_FILT_BW_1,     // BW=max(400Hz,ODR)/4 (default)
                              .reserved          = 0                       // reserved bits
                          }},

    .GyroSettings  = {.bitfield =
                          {
                              .GYRO_MODE        = GYRO_MODE_LOW_NOISE,  // OFF (default)
                              .GYRO_FS_SEL      = GYRO_FS_SEL_2k_DPS,   // ±2000 dps (default)
                              .GYRO_ODR         = GYRO_ODR_4kHz,        // 1 kHz (default)
                              .GYRO_NF_DIS      = GYRO_NF_DISABLE,      // Notch filter enabled (default)
                              .GYRO_AAF_DIS     = GYRO_AAF_ENABLE,      // Anti-alias filter enabled (default)
                              .GYRO_AAF_Delt    = 6,                    // Полоса пропускания 258 Hz, практически как в INAV
                              .GYRO_NF_BW_SEL   = 0,                    // 1449 Hz (default)
                              .GYRO_UI_FILT_ORD = GYRO_UI_FILT_ORD_1,   // 1st order (default)
                              .GYRO_UI_FILT_BW  = GYRO_UI_FILT_BW_1     // BW=max(400Hz,ODR)/4 (default)
                         }},

    .GyroAxisX     = {.bitfield =
                          {
                              .ENABLE   = XG_DISABLE_FALSE,  // X gyro enabled (default)
                              .DATA     = 0x00,
                              .OFFSET   = ZERO_USER_OFFSET,
                              .reserved = 0,
                      }},

    .GyroAxisY     = {.bitfield =
                          {
                              .ENABLE   = YG_DISABLE_FALSE,  // Y gyro enabled (default)
                              .DATA     = 0x00,
                              .OFFSET   = ZERO_USER_OFFSET,
                              .reserved = 0,
                      }},

    .GyroAxisZ     = {.bitfield =
                          {
                              .ENABLE   = ZG_DISABLE_FALSE,  // Z gyro enabled (default)
                              .DATA     = 0x00,
                              .OFFSET   = ZERO_USER_OFFSET,
                              .reserved = 0,
                      }},

    .AccelAxisX    = {.bitfield =
                          {
                              .ENABLE   = XA_DISABLE_FALSE,  // X accel enabled (default)
                              .DATA     = 0x00,
                              .OFFSET   = ZERO_USER_OFFSET,
                              .reserved = 0,
                       }},

    .AccelAxisY    = {.bitfield =
                          {
                              .ENABLE   = YA_DISABLE_FALSE,  // Y accel enabled (default)
                              .DATA     = 0x00,
                              .OFFSET   = ZERO_USER_OFFSET,
                              .reserved = 0,
                       }},

    .AccelAxisZ    = {.bitfield =
                          {
                              .ENABLE   = ZA_DISABLE_FALSE,  // Z accel enabled (default)
                              .DATA     = 0x00,
                              .OFFSET   = ZERO_USER_OFFSET,
                              .reserved = 0,
                       }},

    .GyroNF        = {.bitfield =
                          {
                              .Fdesired = 0,  // default notch freq X
                   }},

};
#pragma pack(pop)

/* ********************************************************** */
/* Отправка данных по SPI через очередь */
uint8_t ICM42688_Send_to_Queue(uint8_t is_read, uint8_t address, const uint8_t* tx_data, uint16_t tx_size, uint8_t* rx_data, uint16_t rx_size,
                               uint8_t reg_bank) {
  if(ICM42688_SPI_Handle == NULL) return STATUS_ERR;

  /* --- Выбор банка --- */
  uint8_t      bank_select_tx[2] = {REG_BANK_SEL, reg_bank};
  spi_device_t bank_device       = {.data_rx    = NULL,
                                    .data_tx    = bank_select_tx,
                                    .tx_len     = 2,
                                    .rx_len     = 0,
                                    .length     = 2 * 8,
                                    .spi_handle = ICM42688_SPI_Handle,
                                    .semaphore  = ICM42688_SPI_SemaphoreHandler};

  QueueHandle_t q                = Get_SPI_Transmit_Queue(CONFIG_USE_ICM42688_SPI_HOST);
  if(xQueueSend(q, &bank_device, pdMS_TO_TICKS(100)) != pdPASS) return STATUS_ERR;
  if(xSemaphoreTake(ICM42688_SPI_SemaphoreHandler, pdMS_TO_TICKS(10)) != pdTRUE) return STATUS_ERR;

  /* --- Основная транзакция --- */
  spi_device_t spi_device = {0};
  spi_device.spi_handle   = ICM42688_SPI_Handle;
  spi_device.semaphore    = ICM42688_SPI_SemaphoreHandler;

  if(is_read) {
    /* Чтение: заголовок через поле command, данные в rx_buffer */
    spi_device.data_rx      = rx_data;
    spi_device.data_tx      = NULL;
    spi_device.tx_len       = 0;
    spi_device.rx_len       = rx_size;
    spi_device.length       = rx_size * 8;
    spi_device.command      = (0x80 | (address & 0x7F));
    spi_device.command_bits = 8;
    spi_device.address_bits = 0;
    spi_device.dummy_bits   = 0;
  } else {
    /* Запись: заголовок + данные в tx_buffer */
    uint16_t total_tx_size = 1 + tx_size;
    uint8_t* full_tx       = malloc(total_tx_size);
    if(!full_tx) return STATUS_ERR;

    full_tx[0] = (address & 0x7F);  // R/W=0
    if(tx_size > 0) memcpy(&full_tx[1], tx_data, tx_size);

    spi_device.data_rx      = NULL;
    spi_device.data_tx      = full_tx;
    spi_device.tx_len       = total_tx_size;
    spi_device.rx_len       = 0;
    spi_device.length       = total_tx_size * 8;
    spi_device.command_bits = 0;
    spi_device.address_bits = 0;
    spi_device.dummy_bits   = 0;
  }

  uint8_t result = STATUS_ERR;
  if(xQueueSend(q, &spi_device, pdMS_TO_TICKS(100)) == pdPASS) {
    if(xSemaphoreTake(ICM42688_SPI_SemaphoreHandler, pdMS_TO_TICKS(10)) == pdTRUE) { result = STATUS_OK; }
  }

  /* Освобождаем память только если была запись */
  if(!is_read && spi_device.data_tx) free(spi_device.data_tx);

  return result;
}

/************************************************************************************/
/* Инициализация чип селекта ICM42688 */
// void ICM42688_IO_Init(void) {
//   gpio_reset_pin(CONFIG_USE_ICM42688_SPI_CS_PIN);
//   gpio_set_direction(CONFIG_USE_ICM42688_SPI_CS_PIN, GPIO_MODE_OUTPUT);
//   gpio_set_pull_mode(CONFIG_USE_ICM42688_SPI_CS_PIN, GPIO_PULLUP_ENABLE);
//   gpio_set_level(CONFIG_USE_ICM42688_SPI_CS_PIN, 1);
// }


/* Обработчик прерывания IMU */
static void IRAM_ATTR icm42688_int_handler(void* arg) {
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;
  xSemaphoreGiveFromISR(ICM42688_Int_Semaphore, &xHigherPriorityTaskWoken);
  // if(xHigherPriorityTaskWoken) portYIELD_FROM_ISR();
  portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void Init_ICM42688(uint8_t priority, size_t task_size) {
  esp_err_t ret                       = ESP_FAIL;

  config.Device_00_00_000_00.ICM42688 = ICM42688_DefaultConfig;

  /* Создаем семафор для прерываний */
  ICM42688_Int_Semaphore              = xSemaphoreCreateBinary();
  if(ICM42688_Int_Semaphore == NULL) fatal_error("Init_ICM42688", "Failed Create Int Semaphore");

  /* Создаем семафор для SPI */
  ICM42688_SPI_SemaphoreHandler = xSemaphoreCreateBinary();
  if(ICM42688_SPI_SemaphoreHandler == NULL) fatal_error("Init_ICM42688", "Failed Create SPI Semaphore");

  /* Настройка прерываний */
  gpio_install_isr_service(ESP_INTR_FLAG_LEVEL3);
  gpio_config_t io_conf = {
      .intr_type    = GPIO_INTR_NEGEDGE,
      .mode         = GPIO_MODE_INPUT,
      .pin_bit_mask = (1ULL << CONFIG_USE_ICM42688_SPI_INT_PIN),
      // .pull_up_en   = GPIO_PULLUP_ENABLE,
      .pull_up_en   = GPIO_PULLUP_DISABLE,  // <--- ИСПРАВИТЬ!
  };
  gpio_config(&io_conf);

  /* Регистрируем и инициализируем устройство на шине */
  spi_device_interface_config_t device_config = {
      .command_bits     = 0,                            /* Количество бит (0-16) в фазе команды (только если SPI_TRANS_VARIABLE_CMD не используется) */
      .address_bits     = 0,                            /* Количество бит (0-64) в адресной фазе (только если SPI_TRANS_VARIABLE_ADDR не используется) */
      .dummy_bits       = 0,                            /* Количество фиктивных битов, вставляемых между фазой адреса и данными */
      .mode             = 0,                            /* Режим SPI (CPOL, CPHA) (0 = 0,0; 1 = 0,1; 2 = 1,0; 3 = 1,1) */
      .duty_cycle_pos   = 128,                          /* Коэффициент заполнения положительного тактового сигнала с шагом 1/256 */
      .cs_ena_pretrans  = 0,                            /* Количество циклов (0–16) перед транзакции при которых пин CS будет 0 (только полудуплексный режим) */
      .cs_ena_posttrans = 0,                            /* Количество циклов (0–16) после транзакции при которых пин CS будет 0 */
      .clock_speed_hz   = CONFIG_USE_ICM42688_SPI_FREQ, /* Частота тактирования SPI */
      .input_delay_ns   = 0,                            /* Время, необходимое между подтверждением SCK и MISO (желательно указать при SCK более 8MHz) */
      .sample_point     = SPI_SAMPLING_POINT_PHASE_0,   /* Настройка точки выборки принимающего бита spi master */
      .spics_io_num     = CONFIG_USE_ICM42688_SPI_CS_PIN, /* Пин выбора чипа */
      .flags            = 0,                              /* Побитовое ИЛИ флагов SPI_DEVICE_* */
      .queue_size       = 3,                              /* Сколько транзакций может находиться в очереди с помощью spi_device_queue_trans одновременно */
      .pre_cb           = NULL,                           /* Обратный вызов перед передачей (вызывается в контексте прерывания и должен находиться в IRAM) */
      .post_cb          = NULL,                           /* Обратный вызов после передачи (вызывается в контексте прерывания и должен находиться в IRAM) */
  };
  ret = spi_bus_add_device(CONFIG_USE_ICM42688_SPI_HOST, &device_config, &ICM42688_SPI_Handle);
  if(ret != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Init_ICM42688", "Failed Add Device, Code: 0x%02X", ret);
    fatal_error("Init_ICM42688", "SPI Bus Add Device");
  }
  vTaskDelay(pdMS_TO_TICKS(50));

  /* Установка обработчика прерываний */
  gpio_isr_handler_add(CONFIG_USE_ICM42688_SPI_INT_PIN, icm42688_int_handler, NULL);

  ICM42688_Configure();

  vTaskDelay(pdMS_TO_TICKS(100));
  ICM42688_ReadWhoAmI();
}

void SetConstSettings(void) {
  /* INT_CONFIG */
  INT_CONFIG_t INT_CONFIG;
  INT_CONFIG.bF.INT1_POLARITY      = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT1_POLARITY;
  INT_CONFIG.bF.INT1_DRIVE_CIRCUIT = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT1_DRIVE_CIRCUIT;
  INT_CONFIG.bF.INT1_MODE          = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT1_MODE;
  INT_CONFIG.bF.INT2_POLARITY      = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT2_POLARITY;
  INT_CONFIG.bF.INT2_DRIVE_CIRCUIT = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT2_DRIVE_CIRCUIT;
  INT_CONFIG.bF.INT2_MODE          = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT2_MODE;
  if(ICM42688_Send_to_Queue(0, UB0_REG_INT_CONFIG, &INT_CONFIG.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Int_Config", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* INT_SOURCE0 */
  INT_SOURCE0_t INT_SOURCE0;
  INT_SOURCE0.bF.UI_AGC_RDY_INT1_EN = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.UI_AGC_RDY_INT1_EN;
  INT_SOURCE0.bF.FIFO_FULL_INT1_EN  = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.FIFO_FULL_INT1_EN;
  INT_SOURCE0.bF.FIFO_THS_INT1_EN   = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.FIFO_THS_INT1_EN;
  INT_SOURCE0.bF.UI_DRDY_INT1_EN    = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.UI_DRDY_INT1_EN;
  INT_SOURCE0.bF.RESET_DONE_INT1_EN = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.RESET_DONE_INT1_EN;
  INT_SOURCE0.bF.PLL_RDY_INT1_EN    = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.PLL_RDY_INT1_EN;
  INT_SOURCE0.bF.UI_FSYNC_INT1_EN   = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.UI_FSYNC_INT1_EN;
  if(ICM42688_Send_to_Queue(0, UB0_REG_INT_SOURCE0, &INT_SOURCE0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Int_Source0", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* INT_SOURCE3 */
  INT_SOURCE3_t INT_SOURCE3;
  INT_SOURCE3.bF.UI_AGC_RDY_INT2_EN = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.UI_AGC_RDY_INT2_EN;
  INT_SOURCE3.bF.FIFO_FULL_INT2_EN  = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.FIFO_FULL_INT2_EN;
  INT_SOURCE3.bF.FIFO_THS_INT2_EN   = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.FIFO_THS_INT2_EN;
  INT_SOURCE3.bF.UI_DRDY_INT2_EN    = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.UI_DRDY_INT2_EN;
  INT_SOURCE3.bF.RESET_DONE_INT2_EN = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.RESET_DONE_INT2_EN;
  INT_SOURCE3.bF.PLL_RDY_INT2_EN    = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.PLL_RDY_INT2_EN;
  INT_SOURCE3.bF.UI_FSYNC_INT2_EN   = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.UI_FSYNC_INT2_EN;
  if(ICM42688_Send_to_Queue(0, UB0_REG_INT_SOURCE3, &INT_SOURCE3.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Int_Source3", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* INTF_CONFIG4 */
  INTF_CONFIG4_t INTF_CONFIG4;
  INTF_CONFIG4.bF.SPI_AP_4WIRE = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.SPI_AP_4WIRE;
  if(ICM42688_Send_to_Queue(0, UB1_REG_INTF_CONFIG4, &INTF_CONFIG4.byte, 1, NULL, 0, BANK_1) != STATUS_OK) fatal_error("ICM42688_Intf_Config4", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* DRIVE_CONFIG */
  DRIVE_CONFIG_t DRIVE_CONFIG;
  DRIVE_CONFIG.bF.SPI_SLEW_RATE = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.SPI_SLEW_RATE;
  if(ICM42688_Send_to_Queue(0, UB0_REG_DRIVE_CONFIG, &DRIVE_CONFIG.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Drive_Config", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* DEVICE_CONFIG */
  DEVICE_CONFIG_t DEVICE_CONFIG;
  DEVICE_CONFIG.bF.SPI_MODE          = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.SPI_MODE;
  DEVICE_CONFIG.bF.SOFT_RESET_CONFIG = SOFT_RESET_DIS;
  if(ICM42688_Send_to_Queue(0, UB0_REG_DEVICE_CONFIG, &DEVICE_CONFIG.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Device_Config", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* INT_CONFIG0 */
  INT_CONFIG0_t INT_CONFIG0;
  INT_CONFIG0.bF.FIFO_FULL_INT_CLEAR = FIFO_FULL_INT_CLEAR_BRdef;       // default
  INT_CONFIG0.bF.FIFO_THS_INT_CLEAR  = FIFO_ThresholdIntrptClearBRdef;  // default
  INT_CONFIG0.bF.UI_DRDY_INT_CLEAR   = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.UI_DRDY_INT_CLEAR;
  INT_CONFIG0.bF.unimplemented       = 0;
  if(ICM42688_Send_to_Queue(0, UB0_REG_INT_CONFIG0, &INT_CONFIG0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Int_Config0", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* INT_CONFIG1 */
  INT_CONFIG1_t INT_CONFIG1;
  INT_CONFIG1.bF.INT_ASYNC_RESET       = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT_ASYNC_RESET;
  INT_CONFIG1.bF.INT_TDEASSERT_DISABLE = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT_TDEASSERT_DISABLE;
  INT_CONFIG1.bF.INT_TPULSE_DURATION   = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.INT_TPULSE_DURATION;
  INT_CONFIG1.bF.unimplemented1        = 0;
  INT_CONFIG1.bF.unimplemented2        = 0;
  if(ICM42688_Send_to_Queue(0, UB0_REG_INT_CONFIG1, &INT_CONFIG1.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Int_Config1", "");
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetTempSensor(void) {
  /* GYRO_CONFIG1 (TEMP_FILT_BW) */
  GYRO_CONFIG1_t GYRO_CONFIG1;
  GYRO_CONFIG1.bF.TEMP_FILT_BW     = config.Device_00_00_000_00.ICM42688.TempSensor.bitfield.FILT_BW;
  GYRO_CONFIG1.bF.GYRO_DEC2_M2_ORD = GYRO_DEC2_M2_ORDER;  // default
  GYRO_CONFIG1.bF.GYRO_UI_FILT_ORD = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_UI_FILT_ORD;
  GYRO_CONFIG1.bF.unimplemented    = 0;
  if(ICM42688_Send_to_Queue(0, UB0_REG_GYRO_CONFIG1, &GYRO_CONFIG1.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Gyro_Config1", "");
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetAccelSettings(void) {
  /* PWR_MGMT0 (ACCEL_MODE) */
  // PWR_MGMT0_t PWR_MGMT0;
  // PWR_MGMT0.bF.IDLE          = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.IDLE;
  // PWR_MGMT0.bF.TEMP_DIS      = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.TEMP_DIS;
  // PWR_MGMT0.bF.ACCEL_MODE    = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_MODE;
  // PWR_MGMT0.bF.GYRO_MODE     = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_MODE;
  // PWR_MGMT0.bF.unimplemented = 0;
  // if(ICM42688_Send_to_Queue(0, UB0_REG_PWR_MGMT0, &PWR_MGMT0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_PwrMgmt0", "");
  // vTaskDelay(pdMS_TO_TICKS(50));

  /* ACCEL_CONFIG0 (FS_SEL + ODR) */
  ACCEL_CONFIG0_t ACCEL_CONFIG0;
  ACCEL_CONFIG0.bF.ACCEL_FS_SEL  = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_FS_SEL;
  ACCEL_CONFIG0.bF.ACCEL_ODR     = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_ODR;
  ACCEL_CONFIG0.bF.unimplemented = 0;
  if(ICM42688_Send_to_Queue(0, UB0_REG_ACCEL_CONFIG0, &ACCEL_CONFIG0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Accel_Config0", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* ACCEL_CONFIG1 (UI_FILT_ORD) */
  ACCEL_CONFIG1_t ACCEL_CONFIG1;
  ACCEL_CONFIG1.bF.ACCEL_UI_FILT_ORD = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_UI_FILT_ORD;
  ACCEL_CONFIG1.bF.ACCEL_DEC2_M2_ORD = ACCEL_DEC2_M2_ORDER;  // default
  ACCEL_CONFIG1.bF.unimplemented1    = 0;
  ACCEL_CONFIG1.bF.unimplemented2    = 0;
  if(ICM42688_Send_to_Queue(0, UB0_REG_ACCEL_CONFIG1, &ACCEL_CONFIG1.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Accel_Config1", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* GYRO_ACCEL_CONFIG0 (ACCEL_UI_FILT_BW + keep GYRO_UI_FILT_BW) */
  GYRO_ACCEL_CONFIG0_t GYRO_ACCEL_CONFIG0;
  GYRO_ACCEL_CONFIG0.bF.ACCEL_UI_FILT_BW = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_UI_FILT_BW;
  GYRO_ACCEL_CONFIG0.bF.GYRO_UI_FILT_BW  = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_UI_FILT_BW;
  if(ICM42688_Send_to_Queue(0, UB0_REG_GYRO_ACCEL_CONFIG0, &GYRO_ACCEL_CONFIG0.byte, 1, NULL, 0, BANK_0) != STATUS_OK)
    fatal_error("ICM42688_GyroAccel_Config0", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* Accel filters */
  ICM42688_Set_Accel_Filters();
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetGyroSettings(void) {
  /* PWR_MGMT0 (GYRO_MODE) */
  // PWR_MGMT0_t PWR_MGMT0;
  // PWR_MGMT0.bF.IDLE          = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.IDLE;
  // PWR_MGMT0.bF.TEMP_DIS      = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.TEMP_DIS;
  // PWR_MGMT0.bF.ACCEL_MODE    = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_MODE;
  // PWR_MGMT0.bF.GYRO_MODE     = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_MODE;
  // PWR_MGMT0.bF.unimplemented = 0;
  // if(ICM42688_Send_to_Queue(0, UB0_REG_PWR_MGMT0, &PWR_MGMT0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_PwrMgmt0", "");
  // vTaskDelay(pdMS_TO_TICKS(50));

  /* GYRO_CONFIG0 (FS_SEL + ODR) */
  GYRO_CONFIG0_t GYRO_CONFIG0;
  GYRO_CONFIG0.bF.GYRO_FS_SEL   = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_FS_SEL;
  GYRO_CONFIG0.bF.GYRO_ODR      = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_ODR;
  GYRO_CONFIG0.bF.unimplemented = 0;
  if(ICM42688_Send_to_Queue(0, UB0_REG_GYRO_CONFIG0, &GYRO_CONFIG0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Gyro_Config0", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* GYRO_CONFIG_STATIC10 (NF_BW_SEL) */
  GYRO_CONFIG_STATIC10_t GYRO_CONFIG_STATIC10;
  GYRO_CONFIG_STATIC10.bF.GYRO_NF_BW_SEL = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_NF_BW_SEL;
  GYRO_CONFIG_STATIC10.bF.unimplemented1 = 0;
  GYRO_CONFIG_STATIC10.bF.unimplemented2 = 0;
  if(ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC10, &GYRO_CONFIG_STATIC10.byte, 1, NULL, 0, BANK_1) != STATUS_OK)
    fatal_error("ICM42688_Gyro_ConfigStatic10", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* GYRO_CONFIG1 (UI_FILT_ORD + keep TEMP_FILT_BW) */
  GYRO_CONFIG1_t GYRO_CONFIG1;
  GYRO_CONFIG1.bF.GYRO_UI_FILT_ORD = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_UI_FILT_ORD;
  GYRO_CONFIG1.bF.GYRO_DEC2_M2_ORD = GYRO_DEC2_M2_ORDER;  // default
  GYRO_CONFIG1.bF.unimplemented    = 0;
  GYRO_CONFIG1.bF.TEMP_FILT_BW     = config.Device_00_00_000_00.ICM42688.TempSensor.bitfield.FILT_BW;
  if(ICM42688_Send_to_Queue(0, UB0_REG_GYRO_CONFIG1, &GYRO_CONFIG1.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Gyro_Config1", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  /* GYRO_ACCEL_CONFIG0 (GYRO_UI_FILT_BW + keep ACCEL_UI_FILT_BW) */
  GYRO_ACCEL_CONFIG0_t GYRO_ACCEL_CONFIG0;
  GYRO_ACCEL_CONFIG0.bF.GYRO_UI_FILT_BW  = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_UI_FILT_BW;
  GYRO_ACCEL_CONFIG0.bF.ACCEL_UI_FILT_BW = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_UI_FILT_BW;
  if(ICM42688_Send_to_Queue(0, UB0_REG_GYRO_ACCEL_CONFIG0, &GYRO_ACCEL_CONFIG0.byte, 1, NULL, 0, BANK_0) != STATUS_OK)
    fatal_error("ICM42688_GyroAccel_Config0", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  ICM42688_Set_Gyro_Filters();
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetSensorConfig0(void) {
  SENSOR_CONFIG0_t SENSOR_CONFIG0;

  SENSOR_CONFIG0.bF.XA_DISABLE    = (config.Device_00_00_000_00.ICM42688.AccelAxisX.bitfield.ENABLE ? 0 : 1);
  SENSOR_CONFIG0.bF.YA_DISABLE    = (config.Device_00_00_000_00.ICM42688.AccelAxisY.bitfield.ENABLE ? 0 : 1);
  SENSOR_CONFIG0.bF.ZA_DISABLE    = (config.Device_00_00_000_00.ICM42688.AccelAxisZ.bitfield.ENABLE ? 0 : 1);

  SENSOR_CONFIG0.bF.XG_DISABLE    = (config.Device_00_00_000_00.ICM42688.GyroAxisX.bitfield.ENABLE ? 0 : 1);
  SENSOR_CONFIG0.bF.YG_DISABLE    = (config.Device_00_00_000_00.ICM42688.GyroAxisY.bitfield.ENABLE ? 0 : 1);
  SENSOR_CONFIG0.bF.ZG_DISABLE    = (config.Device_00_00_000_00.ICM42688.GyroAxisZ.bitfield.ENABLE ? 0 : 1);

  SENSOR_CONFIG0.bF.unimplemented = 0;

  ICM42688_Send_to_Queue(0, UB1_REG_SENSOR_CONFIG0, &SENSOR_CONFIG0.byte, 1, NULL, 0, BANK_1);
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetGyroAxisX(void) {
  SetSensorConfig0();
  vTaskDelay(pdMS_TO_TICKS(50));

  OFFSET_USER0_t OFFSET_USER0;
  OFFSET_USER1_t OFFSET_USER1;

  int16_t gx_off                 = config.Device_00_00_000_00.ICM42688.GyroAxisX.bitfield.OFFSET;
  int16_t gy_off                 = config.Device_00_00_000_00.ICM42688.GyroAxisY.bitfield.OFFSET;

  OFFSET_USER0.bF.GYRO_X_OFFUSER = gx_off & 0xFF;
  OFFSET_USER1.bF.GYRO_X_OFFUSER = (gx_off >> 8) & 0x0F;
  OFFSET_USER1.bF.GYRO_Y_OFFUSER = (gy_off >> 8) & 0x0F;

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER0, &OFFSET_USER0.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER1, &OFFSET_USER1.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetGyroAxisY(void) {
  SetSensorConfig0();
  vTaskDelay(pdMS_TO_TICKS(50));

  OFFSET_USER2_t OFFSET_USER2;
  OFFSET_USER1_t OFFSET_USER1;

  int16_t gy_off                 = config.Device_00_00_000_00.ICM42688.GyroAxisY.bitfield.OFFSET;
  int16_t gx_off                 = config.Device_00_00_000_00.ICM42688.GyroAxisX.bitfield.OFFSET;

  OFFSET_USER2.bF.GYRO_Y_OFFUSER = gy_off & 0xFF;
  OFFSET_USER1.bF.GYRO_Y_OFFUSER = (gy_off >> 8) & 0x0F;
  OFFSET_USER1.bF.GYRO_X_OFFUSER = (gx_off >> 8) & 0x0F;

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER2, &OFFSET_USER2.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER1, &OFFSET_USER1.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetGyroAxisZ(void) {
  SetSensorConfig0();
  vTaskDelay(pdMS_TO_TICKS(50));

  OFFSET_USER3_t OFFSET_USER3;
  OFFSET_USER4_t OFFSET_USER4;

  int16_t gz_off                  = config.Device_00_00_000_00.ICM42688.GyroAxisZ.bitfield.OFFSET;
  int16_t ax_off                  = config.Device_00_00_000_00.ICM42688.AccelAxisX.bitfield.OFFSET;

  OFFSET_USER3.bF.GYRO_Z_OFFUSER  = gz_off & 0xFF;
  OFFSET_USER4.bF.GYRO_Z_OFFUSER  = (gz_off >> 8) & 0x0F;
  OFFSET_USER4.bF.ACCEL_X_OFFUSER = (ax_off >> 8) & 0x0F;

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER3, &OFFSET_USER3.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER4, &OFFSET_USER4.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetAccelAxisX(void) {
  SetSensorConfig0();
  vTaskDelay(pdMS_TO_TICKS(50));

  OFFSET_USER5_t OFFSET_USER5;
  OFFSET_USER4_t OFFSET_USER4;

  int16_t ax_off                  = config.Device_00_00_000_00.ICM42688.AccelAxisX.bitfield.OFFSET;
  int16_t gz_off                  = config.Device_00_00_000_00.ICM42688.GyroAxisZ.bitfield.OFFSET;

  OFFSET_USER5.bF.ACCEL_X_OFFUSER = ax_off & 0xFF;
  OFFSET_USER4.bF.ACCEL_X_OFFUSER = (ax_off >> 8) & 0x0F;
  OFFSET_USER4.bF.GYRO_Z_OFFUSER  = (gz_off >> 8) & 0x0F;

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER5, &OFFSET_USER5.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER4, &OFFSET_USER4.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetAccelAxisY(void) {
  SetSensorConfig0();
  vTaskDelay(pdMS_TO_TICKS(50));

  OFFSET_USER6_t OFFSET_USER6;
  OFFSET_USER7_t OFFSET_USER7;

  int16_t ay_off                  = config.Device_00_00_000_00.ICM42688.AccelAxisY.bitfield.OFFSET;
  int16_t az_off                  = config.Device_00_00_000_00.ICM42688.AccelAxisZ.bitfield.OFFSET;

  OFFSET_USER6.bF.ACCEL_Y_OFFUSER = ay_off & 0xFF;
  OFFSET_USER7.bF.ACCEL_Y_OFFUSER = (ay_off >> 8) & 0x0F;
  OFFSET_USER7.bF.ACCEL_Z_OFFUSER = (az_off >> 8) & 0x0F;

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER6, &OFFSET_USER6.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER7, &OFFSET_USER7.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
}

void SetAccelAxisZ(void) {
  SetSensorConfig0();
  vTaskDelay(pdMS_TO_TICKS(50));

  OFFSET_USER8_t OFFSET_USER8;
  OFFSET_USER7_t OFFSET_USER7;

  int16_t az_off                  = config.Device_00_00_000_00.ICM42688.AccelAxisZ.bitfield.OFFSET;
  int16_t ay_off                  = config.Device_00_00_000_00.ICM42688.AccelAxisY.bitfield.OFFSET;

  OFFSET_USER8.bF.ACCEL_Z_OFFUSER = az_off & 0xFF;
  OFFSET_USER7.bF.ACCEL_Z_OFFUSER = (az_off >> 8) & 0x0F;
  OFFSET_USER7.bF.ACCEL_Y_OFFUSER = (ay_off >> 8) & 0x0F;

  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER8, &OFFSET_USER8.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
  ICM42688_Send_to_Queue(0, UB4_REG_OFFSET_USER7, &OFFSET_USER7.byte, 1, NULL, 0, BANK_4);
  vTaskDelay(pdMS_TO_TICKS(50));
}

int8_t ICM42688_Read_All(void) {
  uint8_t rx[14]     = {0};

  uint8_t int_status = 0;
  // Проверяем статус готовности данных
  if(ICM42688_Send_to_Queue(1, UB0_REG_INT_STATUS, NULL, 0, &int_status, 1, BANK_0) != STATUS_OK) {
    DEBUG_PRINT(LOG_ERROR, "ICM42688_Read_All", "Failed to read INT_STATUS");
    return -1;
  }

  // Проверяем, что данные готовы (бит UI_DRDY)
  if(!(int_status & 0x08)) {
    // DEBUG_PRINT(LOG_WARNING, "ICM42688_Read_All", "Data not ready yet");
    return -1;
  }

  // Добавляем задержку перед чтением для стабилизации
  // vTaskDelay(pdMS_TO_TICKS(1));

  if(ICM42688_Send_to_Queue(1, UB0_REG_TEMP_DATA1, NULL, 0, rx, sizeof(rx), BANK_0) != STATUS_OK) {
    DEBUG_PRINT(LOG_ERROR, "ICM42688_Read_All", "Read failed");
    return -1;
  }

  /* Температура: пишем только сырые 16 бит в DATA, не трогаем word */
  // config.Device_00_00_000_00.ICM42688.TempSensor.bitfield.DATA = (int16_t) ((rx[0] << 8) | rx[1]);

  /* Если нужна пересчитанная температура — держим её отдельно (локально или в отдельном поле) */
  // float   temp_c                           = ((float) config.Device_00_00_000_00.ICM42688.TempSensor.bitfield.DATA) / 132.48f + 25.0f;
  // int32_t temp_tenths                      = (int32_t) roundf(temp_c * 10.0f); /* десятые градуса, отдельно от union */

  /* Акселерометр: сырые данные */
  // config.Device_00_00_000_00.ICM42688.AccelAxisX.bitfield.DATA = (int16_t) ((rx[2] << 8) | rx[3]);
  // config.Device_00_00_000_00.ICM42688.AccelAxisY.bitfield.DATA = (int16_t) ((rx[4] << 8) | rx[5]);
  // config.Device_00_00_000_00.ICM42688.AccelAxisZ.bitfield.DATA = (int16_t) ((rx[6] << 8) | rx[7]);

  /* Гироскоп: сырые данные */
  // config.Device_00_00_000_00.ICM42688.GyroAxisX.bitfield.DATA  = (int16_t) ((rx[8] << 8) | rx[9]);
  // config.Device_00_00_000_00.ICM42688.GyroAxisY.bitfield.DATA  = (int16_t) ((rx[10] << 8) | rx[11]);
  // config.Device_00_00_000_00.ICM42688.GyroAxisZ.bitfield.DATA  = (int16_t) ((rx[12] << 8) | rx[13]);

  config.Device_00_00_000_00.FilterSettings.ADCRaw[0]     = (float) int16_val_big_endian(rx, 1);
  config.Device_00_00_000_00.FilterSettings.ADCRaw[1]     = (float) int16_val_big_endian(rx, 2);
  config.Device_00_00_000_00.FilterSettings.ADCRaw[2]     = (float) int16_val_big_endian(rx, 3);

  config.Device_00_00_000_00.FilterSettings.gyroADCRaw[0] = (float) int16_val_big_endian(rx, 4);
  config.Device_00_00_000_00.FilterSettings.gyroADCRaw[1] = (float) int16_val_big_endian(rx, 5);
  config.Device_00_00_000_00.FilterSettings.gyroADCRaw[2] = (float) int16_val_big_endian(rx, 6);

  // /* Масштабирование гироскопа (локальные значения) */
  // static const struct {
  //   uint8_t fs_sel;
  //   float   scale;
  // } gyro_table[]   = {{GYRO_FS_SEL_2k_DPS, 16.4f},   {GYRO_FS_SEL_1k_DPS, 32.8f},   {GYRO_FS_SEL_500_DPS, 65.5f},
  //                     {GYRO_FS_SEL_250_DPS, 131.0f}, {GYRO_FS_SEL_125_DPS, 262.0f}, {GYRO_FS_SEL_62_DPS, 524.3f},
  //                     {GYRO_FS_SEL_31_DPS, 1048.6f}, {GYRO_FS_SEL_15_DPS, 2097.2f}, {0xFF, 16.4f}};

  // float gyro_scale = 16.4f;
  // for(uint8_t i = 0; gyro_table[i].fs_sel != 0xFF; i++) {
  //   if(config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_FS_SEL == gyro_table[i].fs_sel) {
  //     gyro_scale = gyro_table[i].scale;
  //     break;
  //   }
  // }

  // config.Device_00_00_000_00.ICM42688.GX = (float) config.Device_00_00_000_00.ICM42688.GyroAxisX.bitfield.DATA / gyro_scale;
  // config.Device_00_00_000_00.ICM42688.GY = (float) config.Device_00_00_000_00.ICM42688.GyroAxisY.bitfield.DATA / gyro_scale;
  // config.Device_00_00_000_00.ICM42688.GZ = (float) config.Device_00_00_000_00.ICM42688.GyroAxisZ.bitfield.DATA / gyro_scale;

  // /* --- Масштабирование акселерометра (локальные значения) --- */
  // static const struct {
  //   uint8_t fs_sel;
  //   float   scale;
  // } accel_table[]   = {{ACCEL_FS_SEL_16g, 2048.0f}, {ACCEL_FS_SEL_8g, 4096.0f}, {ACCEL_FS_SEL_4g, 8192.0f}, {ACCEL_FS_SEL_2g, 16384.0f}, {0xFF, 2048.0f}};

  // float accel_scale = 2048.0f;
  // for(uint8_t i = 0; accel_table[i].fs_sel != 0xFF; i++) {
  //   if(config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_FS_SEL == accel_table[i].fs_sel) {
  //     accel_scale = accel_table[i].scale;
  //     break;
  //   }
  // }

  // config.Device_00_00_000_00.ICM42688.AX = (float) config.Device_00_00_000_00.ICM42688.AccelAxisX.bitfield.DATA / accel_scale;
  // config.Device_00_00_000_00.ICM42688.AY = (float) config.Device_00_00_000_00.ICM42688.AccelAxisY.bitfield.DATA / accel_scale;
  // config.Device_00_00_000_00.ICM42688.AZ = (float) config.Device_00_00_000_00.ICM42688.AccelAxisZ.bitfield.DATA / accel_scale;

  // Логирование
  static uint16_t cnt                                     = 0;
  if(++cnt == 400) {
    // DEBUG_PRINT(LOG_DEBUG, "DATA", "A: %.1f, %.1f, %.1f | G: %.1f, %.1f, %.1f | T: %.1f", ax_g, ay_g, az_g, gx_dps, gy_dps, gz_dps, temp_c);
    // DEBUG_PRINT(LOG_DEBUG, "Read ACCGYRO", "Ax(raw): %.1f, Ay(raw): %.1f, Az(raw): %.1f | Gx(raw): %.1f, Gy(raw): %.1f, Gz(raw): %.1f",
    //             config.Device_00_00_000_00.ICM42688.ADCRaw[0], config.Device_00_00_000_00.ICM42688.ADCRaw[1],
    //             config.Device_00_00_000_00.ICM42688.ADCRaw[2], config.Device_00_00_000_00.ICM42688.gyroADCRaw[0],
    //             config.Device_00_00_000_00.ICM42688.gyroADCRaw[1], config.Device_00_00_000_00.ICM42688.gyroADCRaw[2]);

    cnt = 0;
  }
  return 0;
}

void ICM42688_Configure(void) {
  /* Программный сброс конфигурации */
  DEVICE_CONFIG_t DEVICE_CONFIG;
  DEVICE_CONFIG.bF.SOFT_RESET_CONFIG = SOFT_RESET_EN;
  DEVICE_CONFIG.bF.SPI_MODE          = config.Device_00_00_000_00.ICM42688.ConstSettings.bitfield.SPI_MODE;
  if(ICM42688_Send_to_Queue(0, UB0_REG_DEVICE_CONFIG, &DEVICE_CONFIG.byte, 1, NULL, 0, BANK_0) != STATUS_OK) { fatal_error("ICM42688_Soft_Reset", ""); };
  vTaskDelay(pdMS_TO_TICKS(50));

  ICM42688_Enable_SPI_Mode0();  // ← ЭТО ОБЯЗАТЕЛЬНО ПЕРВЫМ

  /* 12.9 REGISTER VALUES MODIFICATION. PWR_MGMT0 */
  PWR_MGMT0_t PWR_MGMT0;
  PWR_MGMT0.bF.IDLE       = IDLE_MODE_OFF;
  PWR_MGMT0.bF.TEMP_DIS   = TEMP_SENSOR_EN;
  PWR_MGMT0.bF.ACCEL_MODE = ACCEL_MODE_OFF;
  PWR_MGMT0.bF.GYRO_MODE  = GYRO_MODE_OFF;
  if(ICM42688_Send_to_Queue(0, UB0_REG_PWR_MGMT0, &PWR_MGMT0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Power_Management", "");
  vTaskDelay(pdMS_TO_TICKS(50));

  // Смотреть инициализацию датчика в даташит icm42688,
  // стра. 44, где говорится про нее. После различных
  // настроек нужно удерживать задержку. Если в тупую
  // настроить датчик и сразу считать данные, то данные
  // будут garbage

  SetConstSettings();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetTempSensor();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetAccelSettings();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetGyroSettings();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetGyroAxisX();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetGyroAxisY();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetGyroAxisZ();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetAccelAxisX();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetAccelAxisY();
  vTaskDelay(pdMS_TO_TICKS(1));
  SetAccelAxisZ();

  /* 12.9 REGISTER VALUES MODIFICATION. PWR_MGMT0 */
  PWR_MGMT0.bF.IDLE       = IDLE_MODE_OFF;
  PWR_MGMT0.bF.TEMP_DIS   = TEMP_SENSOR_EN;
  PWR_MGMT0.bF.ACCEL_MODE = ACCEL_MODE_LOW_NOISE;
  PWR_MGMT0.bF.GYRO_MODE  = GYRO_MODE_LOW_NOISE;
  if(ICM42688_Send_to_Queue(0, UB0_REG_PWR_MGMT0, &PWR_MGMT0.byte, 1, NULL, 0, BANK_0) != STATUS_OK) fatal_error("ICM42688_Power_Management", "");
  vTaskDelay(pdMS_TO_TICKS(500));
}

void ICM42688_ReadWhoAmI(void) {
  uint8_t rx_data[1] = {0};

  if(ICM42688_Send_to_Queue(1, UB0_REG_WHO_AM_I, NULL, 0, rx_data, 1, BANK_0) == STATUS_OK) {
    // DEBUG_PRINT(LOG_DEBUG, "ICM42688", "WHO_AM_I Response: %02X", rx_data[0]);
    if(rx_data[0] != WHO_AM_I) { DEBUG_PRINT(LOG_ERROR, "ICM42688", "Expected: 0x47, Got: %02X", rx_data[0]); }
  }
}

void ICM42688_Enable_SPI_Mode0(void) {
  INTF_CONFIG0_t intf_cfg;

  /* --- Читаем текущий INTF_CONFIG0 (Bank 0) --- */
  if(ICM42688_Send_to_Queue(1,                             // is_read = 1
                            UB0_REG_INTF_CONFIG0,          // address = 0x4C
                            NULL, 0,                       // tx_data, tx_size
                            (uint8_t*) &intf_cfg.byte, 1,  // rx_data, rx_size = 1 байт
                            BANK_0) != STATUS_OK)          // reg_bank = 0
  {
    DEBUG_PRINT(LOG_ERROR, "IMU", "Failed to read INTF_CONFIG0");
    return;
  }

  /* --- Модифицируем только нужные биты --- */
  intf_cfg.bF.UI_SIFS_CFG            = 3;  // 11b → I²C отключён, разрешены Mode 0 и Mode 3 (рекомендуется!)
  // intf_cfg.bF.UI_SIFS_CFG         = 1; // альтернативно 01b → разрешены все 4 режима + I²C отключён
  intf_cfg.bF.SENSOR_DATA_ENDIAN     = 1;  // Little-endian (очень рекомендуется для ESP32, проще работать)
  intf_cfg.bF.FIFO_COUNT_ENDIAN      = 1;  // Little-endian для счётчика FIFO
  intf_cfg.bF.FIFO_COUNT_REC         = 1;  // Рекомендуется в TDK AN-000166 (FIFO count in records)
  intf_cfg.bF.FIFO_HOLD_LAST_DATA_EN = 0;  // По желанию (0 = стандартное поведение)

  /* --- Записываем обратно --- */
  if(ICM42688_Send_to_Queue(0,                                        // is_read = 0 (запись)
                            UB0_REG_INTF_CONFIG0, &intf_cfg.byte, 1,  // tx_data, tx_size = 1 байт
                            NULL, 0, BANK_0) != STATUS_OK) {
    DEBUG_PRINT(LOG_ERROR, "IMU", "Failed to write INTF_CONFIG0");
    return;
  }

  vTaskDelay(pdMS_TO_TICKS(10));  // Обязательная задержка после изменения интерфейса
}

/* Настройка фильтров для гироскопа: AAF + Notch */
void ICM42688_Set_Gyro_Filters(void) {
  /* --- Разрешение/запрет AAF и Notch --- */
  GYRO_CONFIG_STATIC2_t GYRO_CONFIG_STATIC2;
  GYRO_CONFIG_STATIC2.bF.GYRO_AAF_DIS  = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_AAF_DIS;
  GYRO_CONFIG_STATIC2.bF.GYRO_NF_DIS   = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_NF_DIS;
  GYRO_CONFIG_STATIC2.bF.unimplemented = 0;
  if(ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC2, &GYRO_CONFIG_STATIC2.byte, 1, NULL, 0, BANK_1) != STATUS_OK) {
    DEBUG_PRINT(LOG_ERROR, "ICM42688_Set_Gyro_Filters", "");
  };

  /* --- AAF фильтр (по delt) --- */
  if(config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_AAF_DIS == GYRO_AAF_ENABLE) {
    uint8_t  delt     = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_AAF_Delt;
    uint16_t deltsqr  = 0;
    uint8_t  bitshift = 0;

    static const struct {
      uint8_t  delt;
      uint16_t deltsqr;
      uint8_t  bitshift;
    } aaf_table[] = {{1, 1, 15},    {2, 4, 13},    {3, 9, 12},    {4, 16, 11},   {5, 25, 10},   {6, 36, 10},   {7, 49, 9},    {8, 64, 9},
                     {9, 81, 9},    {10, 100, 8},  {11, 122, 8},  {12, 144, 8},  {13, 170, 8},  {14, 196, 7},  {15, 224, 7},  {16, 256, 7},
                     {17, 288, 7},  {18, 324, 7},  {19, 360, 6},  {20, 400, 6},  {21, 440, 6},  {22, 488, 6},  {23, 528, 6},  {24, 576, 6},
                     {25, 624, 6},  {26, 680, 6},  {27, 736, 5},  {28, 784, 5},  {29, 848, 5},  {30, 896, 5},  {31, 960, 5},  {32, 1024, 5},
                     {33, 1088, 5}, {34, 1152, 5}, {35, 1232, 5}, {36, 1296, 5}, {37, 1376, 4}, {38, 1440, 4}, {39, 1536, 4}, {40, 1600, 4},
                     {41, 1696, 4}, {42, 1760, 4}, {43, 1856, 4}, {44, 1952, 4}, {45, 2016, 4}, {46, 2112, 4}, {47, 2208, 4}, {48, 2304, 4},
                     {49, 2400, 4}, {50, 2496, 4}, {51, 2592, 4}, {52, 2720, 4}, {53, 2816, 3}, {54, 2944, 3}, {55, 3008, 3}, {56, 3136, 3},
                     {57, 3264, 3}, {58, 3392, 3}, {59, 3456, 3}, {60, 3584, 3}, {61, 3712, 3}, {62, 3840, 3}, {63, 3968, 3}, {0, 0, 0}};

    for(uint8_t i = 0; aaf_table[i].delt != 0; i++) {
      if(aaf_table[i].delt == delt) {
        deltsqr  = aaf_table[i].deltsqr;
        bitshift = aaf_table[i].bitshift;
        break;
      }
    }

    /* GYRO_CONFIG_STATIC3: DELT */
    GYRO_CONFIG_STATIC3_t GYRO_CONFIG_STATIC3;
    GYRO_CONFIG_STATIC3.bF.GYRO_AAF_DELT = config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_AAF_Delt;
    GYRO_CONFIG_STATIC3.bF.unimplemented = 0;
    ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC3, &GYRO_CONFIG_STATIC3.byte, 1, NULL, 0, BANK_1);

    /* GYRO_CONFIG_STATIC4: DELTSQR LSB */
    GYRO_CONFIG_STATIC4_t GYRO_CONFIG_STATIC4;
    GYRO_CONFIG_STATIC4.bF.GYRO_AAF_DELTSQR = (uint8_t) (deltsqr & 0xFF);
    ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC4, &GYRO_CONFIG_STATIC4.byte, 1, NULL, 0, BANK_1);

    /* GYRO_CONFIG_STATIC5: DELTSQR MSB + BITSHIFT */
    GYRO_CONFIG_STATIC5_t GYRO_CONFIG_STATIC5;
    GYRO_CONFIG_STATIC5.bF.GYRO_AAF_DELTSQR  = (uint8_t) ((deltsqr >> 8) & 0x0F);
    GYRO_CONFIG_STATIC5.bF.GYRO_AAF_BITSHIFT = (uint8_t) (bitshift & 0x0F);
    ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC5, &GYRO_CONFIG_STATIC5.byte, 1, NULL, 0, BANK_1);
  }

  /* Notch фильтр */
  if(config.Device_00_00_000_00.ICM42688.GyroSettings.bitfield.GYRO_NF_DIS == GYRO_NF_ENABLE) {
    /* --- CLKDIV --- */
    CLKDIV_t clkdiv;
    clkdiv.bF.CLKDIV        = 24;  // делитель (пример)
    clkdiv.bF.unimplemented = 0;
    ICM42688_Send_to_Queue(0, UB3_REG_CLKDIV, &clkdiv.byte, 1, NULL, 0, BANK_3);

    /* --- Расчёт COSWZ для целевой частоты из конфига --- */
    float Fdrv           = 19.2e6f / (clkdiv.bF.CLKDIV * 10.0f);
    float fdesired       = (float) config.Device_00_00_000_00.ICM42688.GyroNF.bitfield.Fdesired;  // значение 1–3000 Гц
    float COSWZ          = cosf(2.0f * M_PI * fdesired / Fdrv);

    int     NF_COSWZ     = 0;                                                                     /* 9 бит с знаком, масштаб 256 */
    uint8_t NF_COSWZ_SEL = 0;                                                                     /* селектор масштабирования */

    if(fabsf(COSWZ) <= 0.875f) {
      NF_COSWZ     = (int) roundf(COSWZ * 256.0f);
      NF_COSWZ_SEL = 0;
    } else {
      NF_COSWZ_SEL = 1;
      if(COSWZ > 0.875f) {
        NF_COSWZ = (int) roundf(8.0f * (1.0f - COSWZ) * 256.0f);
      } else {
        NF_COSWZ = (int) roundf(-8.0f * (1.0f + COSWZ) * 256.0f);
      }
    }

    /* --- Разделяем 9‑битное значение --- */
    uint8_t nf_lsb = (uint8_t) (NF_COSWZ & 0xFF);
    uint8_t nf_msb = (uint8_t) ((NF_COSWZ >> 8) & 0x01);

    /* STATIC6/7/8: младшие 8 бит COSWZ */
    GYRO_CONFIG_STATIC6_t reg6;
    reg6.bF.GYRO_X_NF_COSWZ = nf_lsb;
    GYRO_CONFIG_STATIC7_t reg7;
    reg7.bF.GYRO_Y_NF_COSWZ = nf_lsb;
    GYRO_CONFIG_STATIC8_t reg8;
    reg8.bF.GYRO_Z_NF_COSWZ = nf_lsb;

    ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC6, &reg6.byte, 1, NULL, 0, BANK_1);
    ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC7, &reg7.byte, 1, NULL, 0, BANK_1);
    ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC8, &reg8.byte, 1, NULL, 0, BANK_1);

    /* STATIC9: старшие биты COSWZ и селекторы для всех осей */
    GYRO_CONFIG_STATIC9_t reg9;
    reg9.byte                   = 0;
    reg9.bF.GYRO_X_NF_COSWZ     = nf_msb;
    reg9.bF.GYRO_Y_NF_COSWZ     = nf_msb;
    reg9.bF.GYRO_Z_NF_COSWZ     = nf_msb;
    reg9.bF.GYRO_X_NF_COSWZ_SEL = NF_COSWZ_SEL;
    reg9.bF.GYRO_Y_NF_COSWZ_SEL = NF_COSWZ_SEL;
    reg9.bF.GYRO_Z_NF_COSWZ_SEL = NF_COSWZ_SEL;
    reg9.bF.unimplemented       = 0;

    ICM42688_Send_to_Queue(0, UB1_REG_GYRO_CONFIG_STATIC9, &reg9.byte, 1, NULL, 0, BANK_1);
  }
}

/* Настройка фильтра для акселерометра. 5.3 ANTI-ALIAS FILTER */
void ICM42688_Set_Accel_Filters(void) {
  /* Таблица параметров AAF фильтра для ICM42688 */
  static const struct {
    uint8_t  delt;     /* ACCEL/GYRO_AAF_DELT */
    uint16_t deltsqr;  /* ACCEL/GYRO_AAF_DELTSQR */
    uint8_t  bitshift; /* ACCEL/GYRO_AAF_BITSHIFT */
  } aaf_table[] = {
      {1, 1, 15},    {2, 4, 13},    {3, 9, 12},    {4, 16, 11},   {5, 25, 10},   {6, 36, 10},   {7, 49, 9},    {8, 64, 9},    {9, 81, 9},    {10, 100, 8},
      {11, 122, 8},  {12, 144, 8},  {13, 170, 8},  {14, 196, 7},  {15, 224, 7},  {16, 256, 7},  {17, 288, 7},  {18, 324, 7},  {19, 360, 6},  {20, 400, 6},
      {21, 440, 6},  {22, 488, 6},  {23, 528, 6},  {24, 576, 6},  {25, 624, 6},  {26, 680, 6},  {27, 736, 5},  {28, 784, 5},  {29, 848, 5},  {30, 896, 5},
      {31, 960, 5},  {32, 1024, 5}, {33, 1088, 5}, {34, 1152, 5}, {35, 1232, 5}, {36, 1296, 5}, {37, 1376, 4}, {38, 1440, 4}, {39, 1536, 4}, {40, 1600, 4},
      {41, 1696, 4}, {42, 1760, 4}, {43, 1856, 4}, {44, 1952, 4}, {45, 2016, 4}, {46, 2112, 4}, {47, 2208, 4}, {48, 2304, 4}, {49, 2400, 4}, {50, 2496, 4},
      {51, 2592, 4}, {52, 2720, 4}, {53, 2816, 3}, {54, 2944, 3}, {55, 3008, 3}, {56, 3136, 3}, {57, 3264, 3}, {58, 3392, 3}, {59, 3456, 3}, {60, 3584, 3},
      {61, 3712, 3}, {62, 3840, 3}, {63, 3968, 3}, {0, 0, 0} /* Завершающий элемент */
  };

  /* Если AAF включён */
  if(config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_AAF_DIS == ACCEL_AAF_ENABLE) {
    uint8_t  delt     = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_AAF_Delt;
    uint16_t deltsqr  = 0;
    uint8_t  bitshift = 0;

    /* Ищем параметры по delt */
    for(uint8_t i = 0; aaf_table[i].delt != 0; i++) {
      if(aaf_table[i].delt == delt) {
        deltsqr  = aaf_table[i].deltsqr;
        bitshift = aaf_table[i].bitshift;
        break;
      }
    }

    /* ACCEL_CONFIG_STATIC2: DIS + DELT */
    ACCEL_CONFIG_STATIC2_t ACCEL_CONFIG_STATIC2;
    ACCEL_CONFIG_STATIC2.bF.ACCEL_AAF_DIS  = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_AAF_DIS;
    ACCEL_CONFIG_STATIC2.bF.ACCEL_AAF_DELT = config.Device_00_00_000_00.ICM42688.AccelSettings.bitfield.ACCEL_AAF_Delt;
    ACCEL_CONFIG_STATIC2.bF.unimplemented  = 0;
    ICM42688_Send_to_Queue(0, UB2_REG_ACCEL_CONFIG_STATIC2, &ACCEL_CONFIG_STATIC2.byte, 1, NULL, 0, BANK_2);

    /* ACCEL_CONFIG_STATIC3: DELTSQR LSB */
    ACCEL_CONFIG_STATIC3_t ACCEL_CONFIG_STATIC3;
    ACCEL_CONFIG_STATIC3.bF.ACCEL_AAF_DELTSQR = deltsqr & 0xFF;
    ICM42688_Send_to_Queue(0, UB2_REG_ACCEL_CONFIG_STATIC3, &ACCEL_CONFIG_STATIC3.byte, 1, NULL, 0, BANK_2);

    /* ACCEL_CONFIG_STATIC4: DELTSQR MSB + BITSHIFT */
    ACCEL_CONFIG_STATIC4_t ACCEL_CONFIG_STATIC4;
    ACCEL_CONFIG_STATIC4.bF.ACCEL_AAF_DELTSQR  = (deltsqr >> 8) & 0x0F;  // верхние 4 бита
    ACCEL_CONFIG_STATIC4.bF.ACCEL_AAF_BITSHIFT = bitshift & 0x0F;        // 4 бита битшифта
    ICM42688_Send_to_Queue(0, UB2_REG_ACCEL_CONFIG_STATIC4, &ACCEL_CONFIG_STATIC4.byte, 1, NULL, 0, BANK_2);
  }
}

#endif