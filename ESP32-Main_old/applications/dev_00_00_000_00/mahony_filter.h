/* components/algorithms/mahony_filter.h */


#if defined(DEV_00_00_000_00)

/*
 * This file is part of Cleanflight.
 *
 * Cleanflight is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Cleanflight is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Cleanflight.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <math.h>

#include "../../components/drivers/ICM42688/driver.h"
#include "../../components/drivers/RM3100/driver.h"

typedef uint64_t timeUs_t;

#define XYZ_AXIS_COUNT 3
typedef enum {
  ALIGN_DEFAULT  = 0,  // driver-provided alignment
  CW0_DEG        = 1,
  CW90_DEG       = 2,
  CW180_DEG      = 3,
  CW270_DEG      = 4,
  CW0_DEG_FLIP   = 5,
  CW90_DEG_FLIP  = 6,
  CW180_DEG_FLIP = 7,
  CW270_DEG_FLIP = 8
} sensor_align_e;

typedef struct {
  float m[3][3];
} fpMat3_t;

typedef struct {
  float min;
  float max;
} acc_extremes_t;

typedef struct int16_flightDynamicsTrims_s {
  int16_t roll;
  int16_t pitch;
  int16_t yaw;
} flightDynamicsTrims_def_t;

typedef union flightDynamicsTrims_u {
  int16_t                   raw[3];
  flightDynamicsTrims_def_t values;
} flightDynamicsTrims_t;

typedef union {
  int16_t raw[XYZ_AXIS_COUNT];
  struct {
    // absolute angle inclination in multiple of 0.1 degree    180 deg = 1800
    int16_t roll;
    int16_t pitch;
    int16_t yaw;
  } values;
} attitudeEulerAngles_t;

/* Пакующаяся структура для настроек фильтра */
#pragma pack(push, 1)
typedef struct FilterSettings_t {
  /***************gyro_t*************** */
  bool     imu_initialized;
  uint32_t targetLooptime;
  float    gyroADCf[XYZ_AXIS_COUNT];
  float    gyroRaw[XYZ_AXIS_COUNT];
  /***************gyroDev_s*************** */
  float          scale;  // scalefactor
  float          gyroADCRaw[XYZ_AXIS_COUNT];
  float          gyroZero[XYZ_AXIS_COUNT];
  uint8_t        gyroSensorToUse;
  uint8_t        lpf;                        // Configuration value: Hardware LPF setting
  uint32_t       requestedSampleIntervalUs;  // Requested sample interval
  volatile bool  dataReady;
  uint32_t       sampleRateIntervalUs;       // Gyro driver should set this to actual sampling rate as signaled by IRQ
  sensor_align_e gyroAlign;
  /***************gyroConfig_s********************/
  uint16_t looptime;  // imu loop time in us
  uint16_t gyro_anti_aliasing_lpf_hz;
#ifdef USE_DUAL_GYRO
  uint8_t gyro_to_use;
#endif
  uint16_t gyro_main_lpf_hz;
  uint16_t gyroDynamicLpfMinHz;
  uint16_t gyroDynamicLpfMaxHz;
  uint8_t  gyroDynamicLpfCurveExpo;
  uint16_t dynamicGyroNotchQ;
  uint16_t dynamicGyroNotchMinHz;
  uint8_t  dynamicGyroNotchEnabled;
  uint8_t  dynamicGyroNotchMode;
  uint16_t dynamicGyroNotch3dQ;
  uint16_t kalman_q;
  uint8_t  kalmanEnabled;
  bool     init_gyro_cal_enabled;
  int16_t  gyro_zero_cal[XYZ_AXIS_COUNT];
  float    gravity_cmss_cal;
  float    adaptiveFilterTarget;
  uint16_t adaptiveFilterMinHz;
  uint16_t adaptiveFilterMaxHz;
  float    adaptiveFilterStdLpfHz;
  float    adaptiveFilterHpfHz;
  float    adaptiveFilterIntegratorThresholdHigh;
  float    adaptiveFilterIntegratorThresholdLow;
  uint8_t  gyroFilterMode;

  uint8_t gyroLuluSampleCount;
  bool    gyroLuluEnabled;

  /***************acc_t*************** */
  uint32_t       accTargetLooptime;
  float          accADCf[XYZ_AXIS_COUNT];  // acceleration in g
  float          accVibeSq[XYZ_AXIS_COUNT];
  float          accVibe;
  uint32_t       accClipCount;
  bool           isClipped;
  acc_extremes_t extremes[XYZ_AXIS_COUNT];
  float          maxG;

  /***************accDev_t****************/
  uint16_t       acc_1G;
  float          ADCRaw[XYZ_AXIS_COUNT];
  uint8_t        accSensorToUse;
  sensor_align_e accAlign;

  /*****************accelerometerConfig_t*******************/
  uint8_t               acc_hardware;         // Which acc hardware to use on boards with more than one device
  uint16_t              acc_lpf_hz;           // cutoff frequency for the low pass filter used on the acc z-axis for althold in Hz
  flightDynamicsTrims_t accZero;              // Accelerometer offset
  flightDynamicsTrims_t accGain;              // Accelerometer gain to read exactly 1G
  uint8_t               acc_notch_hz;         // Accelerometer notch filter frequency
  uint8_t               acc_notch_cutoff;     // Accelerometer notch filter cutoff frequency
  uint8_t               acc_soft_lpf_type;    // Accelerometer LPF type
  float                 acc_temp_correction;  // Accelerometer temperature compensation factor

  /***********compassConfig_s*************/
  int16_t mag_declination;                        // Get your magnetic declination from here : http://magnetic-declination.com/
                                                  // For example, -6deg 37min, = -637 Japan, format is [sign]dddmm (degreesminutes) default is zero.
  sensor_align_e        mag_align;                // on-board mag alignment. Ignored if externally aligned via *DeciDegrees.
  uint8_t               mag_hardware;             // Which mag hardware to use on boards with more than one device
  flightDynamicsTrims_t magZero;
  int16_t               magGain[XYZ_AXIS_COUNT];
  uint8_t               magCalibrationTimeLimit;  // Time for compass calibration (seconds)
  int16_t               rollDeciDegrees;          // Alignment for external mag on the roll (X) axis (0.1deg)
  int16_t               pitchDeciDegrees;         // Alignment for external mag on the pitch (Y) axis (0.1deg)
  int16_t               yawDeciDegrees;           // Alignment for external mag on the yaw (Z) axis (0.1deg)
  /***********mag_t*************/
  struct {
    bool useExternal;
    union {
      fpMat3_t       externalRotation;
      sensor_align_e onBoard;
    };
  } magAlign;
  uint8_t magSensorToUse;
  int16_t magADCRaw[XYZ_AXIS_COUNT];
  float   magADC[XYZ_AXIS_COUNT];

} FilterSettings_t;
#pragma pack(pop)

extern const FilterSettings_t IMU_FilterSettings_DefaultConfig;

void gyroUpdate(void);
void compassUpdate(timeUs_t currentTimeUs);
void gyroFilter(void);
void imuUpdateAccelerometer(void);
void imuUpdateAttitude(timeUs_t currentTimeUs);


#endif