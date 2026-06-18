/* components/resource_monitor/resource_monitor.c */
#include "resource_monitor.h"

#if defined(CONFIG_USE_RESOURCE_MONITOR)

#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sdkconfig.h>
#include <stdio.h>
#include <string.h>

#include "../common/common.h"
#include "../core/system_console/system_console.h"

#if !defined(CONFIG_FREERTOS_USE_TRACE_FACILITY) || !defined(CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS)
#error "configUSE_TRACE_FACILITY and configGENERATE_RUN_TIME_STATS must be defined as 1 in FreeRTOSConfig.h!"
#endif

typedef int (*CompareFunction)(const TaskStatus_t*, const TaskStatus_t*);


static void Task_ResourceMonitor(void* params) {
  char statbuf[800];

  while(true) {
    UBaseType_t   number_of_tasks      = uxTaskGetNumberOfTasks();
    TaskStatus_t* p_tasks_status_array = pvPortMalloc(number_of_tasks * sizeof(TaskStatus_t));

    if(p_tasks_status_array != NULL) {
      uint32_t total_run_time;
      number_of_tasks = uxTaskGetSystemState(p_tasks_status_array, number_of_tasks, &total_run_time);

      if(total_run_time > 0) {
        uint32_t runtime_core0      = 0;
        uint32_t runtime_core1      = 0;
        uint32_t idle_runtime_core0 = 0;
        uint32_t idle_runtime_core1 = 0;
        for(size_t i = 0; i < number_of_tasks; ++i) {
          BaseType_t core_id      = xTaskGetCoreID(p_tasks_status_array[i].xHandle);
          bool       is_idle_task = (strstr(p_tasks_status_array[i].pcTaskName, "IDLE") != NULL);
          if(core_id == 0) {
            if(is_idle_task) idle_runtime_core0 += p_tasks_status_array[i].ulRunTimeCounter;
            else runtime_core0 += p_tasks_status_array[i].ulRunTimeCounter;
          } else if(core_id == 1) {
            if(is_idle_task) idle_runtime_core1 += p_tasks_status_array[i].ulRunTimeCounter;
            else runtime_core1 += p_tasks_status_array[i].ulRunTimeCounter;
          }
        }

        /* Нагрузка = (время не-IDLE задач) / (общее время - IDLE время) */
        float cpu0_percent          = (runtime_core0 * 100.0) / (runtime_core0 + idle_runtime_core0);
        float cpu1_percent          = (runtime_core1 * 100.0) / (runtime_core1 + idle_runtime_core1);

        /* Расчет использования памяти */
        size_t heap_free            = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
        size_t heap_total           = heap_caps_get_total_size(MALLOC_CAP_DEFAULT);
        float  memory_usage_percent = 100.0 - ((float) heap_free / heap_total * 100.0);

        DEBUG_PRINT(LOG_DEBUG, "Resource Monitor", "CPU0: %.1f%% | CPU1: %.1f%% | MEM: %.1f%%", cpu0_percent, cpu1_percent, memory_usage_percent);
        vPortFree(p_tasks_status_array);
      }
    }

    vTaskGetRunTimeStats(statbuf);
    DEBUG_PRINT(LOG_DEBUG, "Task Stats", "\n%s", statbuf);
    vTaskDelay(pdMS_TO_TICKS(5000));
  }
}

void Init_Resource_Monitor(void) {
  /* Задача для роботы с реле */
  if(xTaskCreate(Task_ResourceMonitor, "Task Resource Monitor", configMINIMAL_STACK_SIZE * 4, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
    fatal_error("Init Resource Monitor", "Task Not Created");
  }

  DEBUG_PRINT(LOG_INFO, "Init Resource Monitor", "");
}

#endif