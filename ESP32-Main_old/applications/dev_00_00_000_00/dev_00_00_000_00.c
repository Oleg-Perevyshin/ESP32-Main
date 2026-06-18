/* applications/dev_00_00_000_00/dev_00_00_000_00.c */

#include "dev_00_00_000_00.h"

#if defined(DEV_00_00_000_00)

#include <freertos/FreeRTOS.h>
#include <math.h>

#include "../components/common/common.h"
#include "../components/core/system_console/system_console.h"
#include "../components/modules/gnss.h"

/* Структура выходных данных ориентации */
typedef struct {
  float   q0, q1, q2, q3;    // Кватернион ориентации
  float   roll, pitch, yaw;  // Углы Эйлера (в радианах)
  float   heading;           // Heading из GPS (градусы)
  float   lat, lon, alt;     // Позиция из GNSS
  float   speed;             // Скорость из GNSS
  uint8_t fix_state;         // Состояние фиксации GNSS
} orientation_output_t;

/* Глобальная переменная для хранения результата */
extern SemaphoreHandle_t ICM42688_Int_Semaphore;

void Device_InitDefaults(Device_00_00_000_00_t* device) {
  device->ICM42688       = ICM42688_DefaultConfig;
  device->FilterSettings = IMU_FilterSettings_DefaultConfig;
  device->RM3100         = RM3100_DefaultConfig;
}

void mahony_init(void);

/* Получение данных магнитометра */
static void Task_Magn(void* arg) {
  // TickType_t xLastWakeTime = xTaskGetTickCount();
  uint16_t print_counter = 0;
  while(1) {
    switch(flag_magnetometer_task) {
      case SINGLE_MODE_TASK: flag_magnetometer_task = NVS_IDLE_TASK; break;

      case CONTINUOUS_MODE_TASK:
        uint8_t rm3100status = RM3100GetStatus();
        if(!(rm3100status & (1 << 7))) continue;
        timeUs_t currentTimeUs = (timeUs_t) esp_timer_get_time();
        compassUpdate(currentTimeUs);
        print_counter++;
        if(print_counter == 10) {
          // DEBUG_PRINT(LOG_DEBUG, "Task Magn", "X:%d, Y:%d, Z:%d", config.Device_00_00_000_00.FilterSettings.magADCRaw[0],
          //             config.Device_00_00_000_00.FilterSettings.magADCRaw[1], config.Device_00_00_000_00.FilterSettings.magADCRaw[2]);
          print_counter = 0;
        }
        break;

      case DEFAULT_CONFIG_TASK:
        config.Device_00_00_000_00.RM3100 = RM3100_DefaultConfig;
        flag_nvs_task                     = NVS_SAVE_CONFIG_TASK;
        RM3100Configuration();
        break;

      case ACTION_TASK: RM3100_ActionProcess(); break;

      case CRASH_TASK: break;

      default: flag_magnetometer_task = IDLE_TASK; break;
    }

    // uint16_t   period_ms   = RM3100_TmrcToPeriodMs(config.Device_00_00_000_00.FilterSettings.settings.bitfield.cmm_data_rate);
    // TickType_t delay_ticks = pdMS_TO_TICKS(period_ms);
    // if(delay_ticks == 0) delay_ticks = 1;  // защита от assert
    // vTaskDelayUntil(&xLastWakeTime, delay_ticks);
    vTaskDelay(1);  // Минимальная delay ~1 мс, polling ~1000 Гц
  }

  DEBUG_PRINT(LOG_ERROR, "Magn", "Task Stopped");
  vTaskDelete(NULL);
}

/* Получение данных акселерометра и гироскопа */
static void Task_IMU(void* arg) {
  uint8_t print_counter = 0;
  while(1) {
    if(xSemaphoreTake(ICM42688_Int_Semaphore, portMAX_DELAY) == pdTRUE) {
      /* Update actual hardware readings */
      gyroUpdate();
      print_counter++;
      if(print_counter == 100) {
        // DEBUG_PRINT(LOG_DEBUG, "Read ACCGYRO", "Ax(raw): %d, Ay(raw): %d, Az(raw): %d | Gx(raw): %d, Gy(raw): %d, Gz(raw): %d",
        //             config.Device_00_00_000_00.FilterSettings.gyroADCRaw[0], config.Device_00_00_000_00.FilterSettings.gyroADCRaw[1],
        //             config.Device_00_00_000_00.FilterSettings.gyroADCRaw[2], config.Device_00_00_000_00.FilterSettings.ADCRaw[0],
        //             config.Device_00_00_000_00.FilterSettings.ADCRaw[1], config.Device_00_00_000_00.FilterSettings.ADCRaw[2]);
        print_counter = 0;
      }
    }
  }

  DEBUG_PRINT(LOG_ERROR, "IMU", "Task Stopped");
  vTaskDelete(NULL);
}

/*******************************************/
static void Task_Orientation(void* arg) {
  TickType_t       xLastWakeTime;
  const TickType_t xFrequency = 1;  // каждый 4 тика = 1 мс = 1000 Гц
  xLastWakeTime               = xTaskGetTickCount();

  while(1) {
    // Получаем текущее время в микросекундах
    timeUs_t currentTimeUs = (timeUs_t) esp_timer_get_time();

    gyroFilter();

    imuUpdateAccelerometer();
    imuUpdateAttitude(currentTimeUs);

    vTaskDelayUntil(&xLastWakeTime, xFrequency);
  }

  DEBUG_PRINT(LOG_ERROR, "Magn", "Task Stopped");
  vTaskDelete(NULL);
}

void Init_Orientation(uint8_t priority, size_t task_size) {
  config.Device_00_00_000_00.FilterSettings = IMU_FilterSettings_DefaultConfig;

  mahony_init();
  /* Создание задачи IMU */
  // if(xTaskCreate(Task_IMU, "IMU", task_size, NULL, priority, NULL) != pdPASS) { fatal_error("Init IMU", "Task IMU Not Created"); }

  /* Создание задачи Magn */
  if(xTaskCreate(Task_Magn, "Magn", task_size, NULL, priority, NULL) != pdPASS) { fatal_error("Init Magn", "Task Magn Not Created"); }

  /* Создание задачи Ориентации */
  if(xTaskCreate(Task_Orientation, "Task Orientation", task_size, NULL, priority, NULL) != pdPASS) {
    fatal_error("Init Orientation", "Task Orientation Not Created");
  }

  DEBUG_PRINT(LOG_INFO, "Init Orientation", "Init is done");
  vTaskDelay(pdMS_TO_TICKS(25));
}


#endif