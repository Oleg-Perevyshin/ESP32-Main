/* components/utilities/mahony_filter.h */

#pragma once

#include <math.h>

#include "ICM42688.h"
#include "RM3100.h"

#define XYZ_AXIS_COUNT 3

typedef enum {
  ALIGN_DEFAULT  = 0,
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

typedef union {
  int32_t raw[XYZ_AXIS_COUNT];
  struct {
    // absolute angle inclination in multiple of 0.1 degree    180 deg = 1800
    int32_t roll;
    int32_t pitch;
    int32_t yaw;
  } values;
} attitudeEulerAngles_t;

/* Пакующаяся структура для настроек фильтра */
#pragma pack(push, 1)
typedef struct FilterSettings_t {
  /***************gyro****************/
  bool           imu_initialized;
  uint32_t       targetLooptime;
  float          scale;                      // scalefactor
  float          gyroZero[XYZ_AXIS_COUNT];
  uint8_t        lpf;                        // Configuration value: Hardware LPF setting
  uint32_t       requestedSampleIntervalUs;  // Requested sample interval
  uint32_t       sampleRateIntervalUs;       // Gyro driver should set this to actual sampling rate as signaled by IRQ
  sensor_align_e gyroAlign;
  uint16_t       looptime;                   // imu loop time in us
  uint16_t       gyro_anti_aliasing_lpf_hz;
  uint16_t       gyro_main_lpf_hz;
  uint16_t       dynamicGyroNotchQ;
  uint16_t       dynamicGyroNotchMinHz;
  uint8_t        dynamicGyroNotchEnabled;
  uint8_t        dynamicGyroNotchMode;
  uint16_t       dynamicGyroNotch3dQ;
  uint16_t       kalman_q;
  uint8_t        kalmanEnabled;
  bool           init_gyro_cal_enabled;
  int16_t        gyro_zero_cal[XYZ_AXIS_COUNT];
  uint8_t        gyroFilterMode;
  uint8_t        gyroLuluSampleCount;
  bool           gyroLuluEnabled;

  /***************acc****************/
  uint32_t       accTargetLooptime;
  float          accVibeSq[XYZ_AXIS_COUNT];
  float          accVibe;
  uint32_t       accClipCount;
  bool           isClipped;
  acc_extremes_t extremes[XYZ_AXIS_COUNT];
  uint16_t       acc_1G;
  sensor_align_e accAlign;
  uint16_t       acc_lpf_hz;         // cutoff frequency for the low pass filter used on the acc z-axis for althold in Hz
  uint8_t        acc_notch_hz;       // Accelerometer notch filter frequency
  uint8_t        acc_notch_cutoff;   // Accelerometer notch filter cutoff frequency
  uint8_t        acc_soft_lpf_type;  // Accelerometer LPF type

  /***********compass*************/
  int16_t mag_declination;                 // Get your magnetic declination from here : http://magnetic-declination.com/
                                           // For example, -6deg 37min, = -637 Japan, format is [sign]dddmm (degreesminutes) default is zero.
  sensor_align_e mag_align;                // on-board mag alignment. Ignored if externally aligned via *DeciDegrees.
  uint8_t        magCalibrationTimeLimit;  // Time for compass calibration (seconds)
  int16_t        rollDeciDegrees;          // Alignment for external mag on the roll (X) axis (0.1deg)
  int16_t        pitchDeciDegrees;         // Alignment for external mag on the pitch (Y) axis (0.1deg)
  int16_t        yawDeciDegrees;           // Alignment for external mag on the yaw (Z) axis (0.1deg)
  struct {
    bool useExternal;
    union {
      fpMat3_t       externalRotation;
      sensor_align_e onBoard;
    };
  } magAlign;
  attitudeEulerAngles_t attitude;
} FilterSettings_t;
#pragma pack(pop)

/* ********************************************************** */
/* Структура настроек модуля и экземпляр конфигурации */
typedef struct {
  float   extern_target[4]; /* Углы Pitch, Roll, Yaw */
  int16_t accZero[3];
  int16_t accGain[3];
  int16_t magZero[3];
  int16_t magGain[3];
} mahony_config_t;
extern mahony_config_t mahony_config;

/* ********************************************************** */
/* Инициализация  */
void Init_Orientation();

void  AccStartCalibration(void);
void  CompassCalibStart(void);
float GetMahonyPitchAngle(void);
float GetMahonyRollAngle(void);
float GetMahonyYawAngle(void);

/* Функция регистрации конфигурации */
void Init_Mahony_Config(const char* group_name);
