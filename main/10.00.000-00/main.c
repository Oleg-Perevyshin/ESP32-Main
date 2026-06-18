/* main/10.00.000-00/main.c */
#include <driver/gpio.h>
#include <esp_event.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include "CANFD_Driver.h"
#include "ICM42688.h"
#include "RM3100.h"
#include "api_service.h"
#include "config_service.h"
#include "ext_modules.h"
#include "file_system.h"
#include "http_service.h"
#include "i2c_service.h"
#include "mahony_filter.h"
#include "module_service.h"
#include "poe_canfd.h"
#include "spi_service.h"
#include "status_led.h"
#include "system_console.h"
#include "update_service.h"
#include "wifi_service.h"

/* ********************************************************** */
/* Интеграция содержимого файлов в прошивку */
extern const char web_ui_yaml_gz_start[] asm("_binary_web_ui_yaml_gz_start");
extern const char web_ui_yaml_gz_end[] asm("_binary_web_ui_yaml_gz_end");

/* ********************************************************** */
/* Распаковка CBOR map в motion_data_t */
bool UnpackCBORMotionModCfg(cbor_t* parser, motion_data_t* motor) {
  if(!parser || !motor) return false;

  /* Читаем начало map */
  size_t map_count;
  if(!cbor_decode_map_start(parser, &map_count)) {
    SC_LOG_W("Unpack Motion Config", "Failed to decode map start");
    return false;
  }

  SC_LOG_D("Unpack Motion Config", "Map has %d items", map_count);

  /* Проходим по всем ключам map */
  for(size_t i = 0; i < map_count; i++) {
    /* Читаем ключ (строка) */
    const char* key;
    size_t      key_len;
    if(!cbor_decode_string(parser, &key, &key_len)) {
      SC_LOG_W("Unpack Motion Config", "Failed to decode key");
      return false;
    }

    /* Читаем значение в зависимости от ключа */
    if(strncmp(key, "CFG.RunCnt", key_len) == 0) {
      uint32_t run_cnt;
      if(!cbor_decode_uint(parser, &run_cnt)) return false;
      motor->RunCnt = run_cnt;
    } else if(strncmp(key, "CFG.DevSN", key_len) == 0) {
      const char* sn_str;
      size_t      sn_len;
      if(!cbor_decode_string(parser, &sn_str, &sn_len)) return false;
      if(sn_len < sizeof(motor->DevSN)) {
        memcpy(motor->DevSN, sn_str, sn_len);
        motor->DevSN[sn_len] = '\0';
      }
    } else if(strncmp(key, "CFG.DevName", key_len) == 0) {
      const char* name_str;
      size_t      name_len;
      if(!cbor_decode_string(parser, &name_str, &name_len)) return false;
      if(name_len < sizeof(motor->DevName)) {
        memcpy(motor->DevName, name_str, name_len);
        motor->DevName[name_len] = '\0';
      }
    } else if(strncmp(key, "CFG.SCLogLevel", key_len) == 0) {
      uint32_t log_level;
      if(!cbor_decode_uint(parser, &log_level) || log_level > UINT8_MAX) return false;
      motor->SCLogLevel = (uint8_t) log_level;
    } else if(strncmp(key, "CFG.DevID", key_len) == 0) {
      const char* dev_id_str;
      size_t      dev_id_len;
      if(!cbor_decode_string(parser, &dev_id_str, &dev_id_len)) return false;
      if(dev_id_len < sizeof(motor->CatDevID)) {
        memcpy(motor->CatDevID, dev_id_str, dev_id_len);
        motor->CatDevID[dev_id_len] = '\0';
      }
    } else if(strncmp(key, "CFG.DevFW", key_len) == 0) {
      uint32_t dev_fw;
      if(!cbor_decode_uint(parser, &dev_fw)) return false;
      motor->DevFW = dev_fw;
    } else if(strncmp(key, "CFG.RetBusID", key_len) == 0) {
      uint32_t bus_id;
      if(!cbor_decode_uint(parser, &bus_id) || bus_id > UINT8_MAX) return false;
      motor->BusDevID = (uint8_t) bus_id;
    } else if(strncmp(key, "CFG.TrgBusID", key_len) == 0) {
      uint32_t trg_id;
      if(!cbor_decode_uint(parser, &trg_id) || trg_id > UINT8_MAX) return false;
      motor->TrgBusID = (uint8_t) trg_id;
    } else {
      /* Неизвестный ключ — пропускаем значение */
      if(!cbor_skip_value(parser)) return false;
      SC_LOG_W("Unpack Motion Config", "Unknown key: %.*s", (int) key_len, key);
    }
  }

  return true;
}

/* Обработчик получения модуль конфига */
void OnModuleConfigReceived(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(meta_data->format != CBOR_FORMAT) {
    SC_LOG_W("OnModuleConfigReceived", "Expected CBOR format");
    return;
  }
  cbor_t* parser        = (cbor_t*) data;
  uint8_t return_bus_id = meta_data->RetBusID;
  SC_LOG_I("OnModuleConfigReceived", "Processing config for bus_id: %d", return_bus_id);
  /* Ищем модуль в ModList */
  const char* bind_key = NULL;
  for(int i = 0; i < mcfg.ModCnt; i++) {
    if(mcfg.ModList[i].ModBusID == return_bus_id) {
      bind_key = mcfg.ModList[i].ModBindKey;
      SC_LOG_I("OnModuleConfigReceived", "Found module: bus=%d, bind_key='%s'", return_bus_id, bind_key);
      break;
    }
  }
  if(!bind_key) {
    SC_LOG_W("OnModuleConfigReceived", "No module with bus_id %d in ModList", return_bus_id);
    return;
  }
  /* Находим данные мотора */
  motion_data_t* motor = Module_FindInstance(bind_key);
  if(!motor) {
    SC_LOG_W("OnModuleConfigReceived", "No motor data for bind_key '%s'", bind_key);
    return;
  }
  /* Распаковываем параметры */
  if(!UnpackCBORMotionModCfg(parser, motor)) {
    SC_LOG_E("OnModuleConfigReceived", "Failed to unpack config for %s", bind_key);
    return;
  }
  SC_LOG_I("OnModuleConfigReceived", "Updated %s config", bind_key);
}

/* Запуск мотора */
void MotorInit(iface_t source_request, meta_data_t* meta_data, void* data) {
  if(meta_data->h_code == H_SET) {
    const char* value = (const char*) data;
    JSON*       root  = GetRootData(value);
    if(!root) return SC_LOG_W("API SET MotorInit", "Failed Parse JSON");
    JSON* motor_name = JSON_GetObjectItem(root, "Motor");
    if(JSON_IsType(motor_name, JSON_CHECK_STRING)) {
      meta_data->TrgBusID = 0;
      for(uint8_t i = 0; i < mcfg.ModCnt; i++) {
        if(strcmp(mcfg.ModList[i].ModBindKey, motor_name->value_str) == 0) {
          meta_data->TrgBusID = mcfg.ModList[i].ModBusID;
          source_request      = mcfg.ModList[i].ModIface;
        }
      }
      if(!meta_data->TrgBusID) {
        SC_LOG_W("MotorInit", "Not Valid Bind Key Name");
        return;
      }
      meta_data->RetBusID = mcfg.DevBusID;
      meta_data->h_code   = H_SET;
      meta_data->a_code   = A_MOTION_INIT;
      SC_LOG_D("API SET MotorInit", "source: %d, id: %d", source_request, meta_data->TrgBusID);
      print_iface(source_request, meta_data, NULL, LOG_INFO, "", "");
    }
    if(root) JSON_Delete(root);
  } else if(meta_data->h_code == H_OK) {
    /* Получаем bus_id мотора, который ответил */
    uint8_t motor_bus_id = meta_data->RetBusID;

    /* Находим bind_key по bus_id */
    const char* bind_key = get_bind_key_by_bus_id(motor_bus_id);
    if(bind_key) {
      motion_data_t* motor = Module_FindInstance(bind_key);
      if(motor) {
        motor->initialized = true;
        SC_LOG_I("MotorInit", "Motor '%s' (bus:%d) initialized successfully!", bind_key, motor_bus_id);
      } else {
        SC_LOG_W("MotorInit", "No motion data for bind_key '%s'", bind_key);
      }
    } else {
      SC_LOG_W("MotorInit", "No bind_key for bus_id %d", motor_bus_id);
    }
    return;
  }
}

/* Запуск калибровки акселерометра */
void AccCalibInit(iface_t source_request, meta_data_t* meta_data, void* data) { AccStartCalibration(); }

/* Запуск калибровки магнетометра */
void MagnCalibInit(iface_t source_request, meta_data_t* meta_data, void* data) { CompassCalibStart(); }

/* ********************************************************** */
/* Главная задача */
static void app_task(void* pvParameters) {
  uint8_t roll_bus_id = 0, pitch_bus_id = 0, yaw_bus_id = 0;

  while(1) {
    /* Каждую секунду проверяем, появились ли модули */
    roll_bus_id  = Module_FindBusIdByBindKey("Roll");
    pitch_bus_id = Module_FindBusIdByBindKey("Pitch");
    yaw_bus_id   = Module_FindBusIdByBindKey("Yaw");

    /* Если все три найдены — выходим из цикла ожидания */
    if(roll_bus_id && pitch_bus_id && yaw_bus_id) {
      SC_LOG_I("App Task", "All motors found: Roll=%d, Pitch=%d, Yaw=%d", roll_bus_id, pitch_bus_id, yaw_bus_id);
      break;
    }

    SC_LOG_D("App Task", "Waiting for motors... Roll=%d Pitch=%d Yaw=%d", roll_bus_id, pitch_bus_id, yaw_bus_id);


    float yaw   = GetMahonyYawAngle() / 1000.0f;
    float pitch = GetMahonyPitchAngle() / 1000.0f;
    float roll  = GetMahonyRollAngle() / 1000.0f;
    SC_LOG_D("Angles", "R: %.3f°, P: %.3f°, Y: %.3f°", roll, pitch, yaw);

    vTaskDelay(pdMS_TO_TICKS(250));
  }

  bool roll_init = false, pitch_init = false, yaw_init = false;
  while(1) {
    motion_data_t* roll  = Module_FindInstance("Roll");
    motion_data_t* pitch = Module_FindInstance("Pitch");
    motion_data_t* yaw   = Module_FindInstance("Yaw");

    if(roll) roll_init = roll->initialized;
    if(pitch) pitch_init = pitch->initialized;
    if(yaw) yaw_init = yaw->initialized;

    if(roll_init && pitch_init && yaw_init) {
      SC_LOG_I("App Task", "All motors initialized! Starting control loop...");
      break;
    }

    SC_LOG_D("App Task", "Waiting init: Roll=%d Pitch=%d Yaw=%d", roll_init, pitch_init, yaw_init);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }

  while(1) {
    static attitudeEulerAngles_t prev_angles    = {.raw = {0, 0, 0}};
    static int32_t               continuous_yaw = 0;  // Накопленный угол без ограничений
    static uint16_t              counter        = 0;

    counter++;
    if(counter == 150) {
      SC_LOG_D("Angles", "R: %.3f°, P: %.3f°, Y: %.3f°", ext_mod_cfg.motor_roll.pos, ext_mod_cfg.motor_pitch.pos, ext_mod_cfg.motor_yaw.pos);
      counter = 0;
    }

    // if(prev_angles.values.pitch != FilterSettings.attitude.values.pitch || prev_angles.values.roll != FilterSettings.attitude.values.roll ||
    //    prev_angles.values.yaw != FilterSettings.attitude.values.yaw) {
    //   SC_LOG_D("Angles", "R: %.3f°, P: %.3f°, Y: %.3f°", FilterSettings.attitude.values.roll / 1000.0f,
    //            FilterSettings.attitude.values.pitch / 1000.0f, FilterSettings.attitude.values.yaw / 1000.0f);
    // }

    // Получаем текущий угол yaw
    int32_t current_yaw = GetMahonyYawAngle();
    int32_t prev_yaw    = prev_angles.values.yaw;

    // Вычисляем разницу между углами
    int32_t yaw_diff    = current_yaw - prev_yaw;

    // Корректировка при переходе через 0/360 градусов
    // Если разница больше +180° (18000 в единицах *10), значит был переход от 0 к 360
    // Преобразуем: 359° → -1°
    if(yaw_diff > 180000) {
      yaw_diff -= 360000;  // 359 - 360 = -1
    }
    // Если разница меньше -180°, значит был переход от 360 к 0
    // Преобразуем: 0° → 360° (чтобы мотор пошёл в обратную сторону)
    else if(yaw_diff < -180000) {
      yaw_diff += 360000;  // 0 + 360 = 360
    }

    // Накопливаем непрерывный угол
    continuous_yaw += yaw_diff;

    // Сохраняем значения для следующей итерации
    prev_angles.values.yaw      = current_yaw;
    prev_angles.values.pitch    = GetMahonyPitchAngle();
    prev_angles.values.roll     = GetMahonyRollAngle();

    int32_t inverted_yaw        = continuous_yaw;
    int32_t inverted_roll       = GetMahonyRollAngle();
    int32_t inverted_pitch      = GetMahonyPitchAngle();

    ext_mod_cfg.motor_pitch.pos = (float) inverted_pitch / 1000.0f;
    ext_mod_cfg.motor_roll.pos  = (float) inverted_roll / 1000.0f;
    ext_mod_cfg.motor_yaw.pos   = (float) inverted_yaw / 1000.0f;

    ext_mod_cfg.motor_pitch.pos += mahony_config.extern_target[1];
    ext_mod_cfg.motor_roll.pos += mahony_config.extern_target[0];
    ext_mod_cfg.motor_yaw.pos += mahony_config.extern_target[2];

    /* Отправка команды на реальный модуль */
    protocol_command_t cmd[3];
    cmd[0].target_bus_id = pitch_bus_id;  // ID мотора на шине
    cmd[0].return_bus_id = mcfg.DevBusID;
    cmd[0].ha            = MAKE_HA(H_SET, A_MOTION_POSITION);
    cmd[1].target_bus_id = roll_bus_id;   // ID мотора на шине
    cmd[1].return_bus_id = mcfg.DevBusID;
    cmd[1].ha            = MAKE_HA(H_SET, A_MOTION_POSITION);
    cmd[2].target_bus_id = yaw_bus_id;    // ID мотора на шине
    cmd[2].return_bus_id = mcfg.DevBusID;
    cmd[2].ha            = MAKE_HA(H_SET, A_MOTION_POSITION);
    // SC_LOG_I("App Task", "Roll_id=%d, Pitch_id=%d, Yaw_id=%d", cmd[0].target_bus_id, cmd[1].target_bus_id, cmd[2].target_bus_id);

    uint8_t buffer[256];
    size_t  len          = Module_BuildPacket(cmd, 3, buffer, sizeof(buffer));
    // Print_HEX("Angles", buffer, len);
    int       random_num = generate_random_int(0, 1023);
    uint16_t  base_id    = random_num & 0b01111111111;
    esp_err_t err        = CANFD_Transmit(base_id, (uint8_t*) (buffer), len);
    if(err != ESP_OK) { SC_LOG_E("app_task", "Tx Error: %s", esp_err_to_name(err)); }

    // Module_ParsePacket(buffer, len, NULL, NULL);

    vTaskDelay(pdMS_TO_TICKS(1));
  }

  SC_LOG_E("App Task", "Task Stopped");
  vTaskDelete(NULL);
}


/* ********************************************************** */
/* Главные параметры продукта */
static const config_params_t cfg = {
    .cat_dev_id              = "10.00.000-00",
    .dev_fw                  = 1,
    .model_description       = "POE-Device for IoT",
    .server_domain           = "cloud.poe-gw.keenetic.pro",
    .manufacturer            = "DevCloud",
    .manufacturer_url        = "https://cloud.poe-gw.keenetic.pro/",
    .device_url              = "https://cloud.poe-gw.keenetic.pro/products/10.00.000-00",
    .system_user             = "system_root",
    .system_password         = "system_password",
    .server_certificate_path = "/storage/Certificate.pem",
    .backup_config_path      = "/storage/BackupConfig.json",
};

/* Инициализация устройства */
void app_main(void) {
  vTaskDelay(pdMS_TO_TICKS(2500));      /* Стартовая задержка перед запуском приложения */
  Init_DefaultEventLoop();              /* Создаём системный цикл событий */

  Init_SC_Tx(SC_IFACE_USB);             /* Инициализация системной консоли (передатчик) */
  Init_SC_Rx(SC_IFACE_USB, 8, 4096);    /* Инициализация системной консоли (приемник) */

  Init_Status_Led(GPIO_NUM_7, 1, true); /* Инициализация светодиода СТАТУС */

  /* Настройка всех Chip Select пинов (MCP2518FD, Flash, IMU) */
  const gpio_num_t cs_pins[] = {GPIO_NUM_9, GPIO_NUM_13, GPIO_NUM_21};
  for(int i = 0; i < sizeof(cs_pins) / sizeof(cs_pins[0]); i++) {
    gpio_config_t cs_config = {
        .intr_type    = GPIO_INTR_DISABLE,
        .mode         = GPIO_MODE_OUTPUT,
        .pin_bit_mask = (1ULL << cs_pins[i]),
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
    };
    if(gpio_config(&cs_config) != ESP_OK) Fatal_Error("Init GPIO", "Failed CS Config");
    gpio_set_level(cs_pins[i], 1);
  }

  Init_Config_Service(&cfg);                                                   /* Инициализация сервиса конфигураций и регистрация общих настроек */
  Init_CANFD_Config("MCP2518FD");                                              /* Регистрация конфигуоации MCP2518FD */
  Init_RM3100_Config("RM3100");                                                /* Регистрация конфигуоации RM3100 */
  Init_ICM42688_Config("ICM42688");                                            /* Регистрация конфигуоации ICM42688 */
  Init_Mahony_Config("MHN");                                                   /* Регистрация конфигуоации фильтра Махони */

  Init_API_EventGroup();                                                       /* Создание группы событий для API */
  Init_File_System();                                                          /* Инициализация файловой системы */
  Init_WiFi_Service(5, 5120);                                                  /* Инициализация WiFi */
  Init_UDP_Service(8, 4096);                                                   /* Инициализация сервиса UDP */
  Init_HTTP_Server(6, 2048);                                                   /* Инициализация HTTP сервера */
  Init_HTTP_Client();                                                          /* Инициализация HTTP клиента и Web Socket */
  Init_Update_Service();                                                       /* Инициализация OTA менеджера */

  Init_SPI_Service(SPI2_HOST, "SPI 2", GPIO_NUM_10, GPIO_NUM_11, GPIO_NUM_12); /* Инициализация шины SPI */
  Init_I2C_Service(I2C_NUM_0, "I2C 0", GPIO_NUM_2, GPIO_NUM_1, I2C_CLK_SRC_DEFAULT); /* Инициализация шины I2C */

  Register_CANFD_SPI(SPI2_HOST, GPIO_NUM_9);                                         /* Регистрация MCP2518FD */
  Init_CANFD(GPIO_NUM_8);                                                            /* Инициализация MCP2518FD */
  Register_RM3100_I2C(I2C_NUM_0);                                                    /* Регистрация RM3100 */
  Init_RM3100();                                                                     /* Инициализация RM3100 */
  Register_ICM42688_SPI(SPI2_HOST, GPIO_NUM_21);                                     /* Регистрация ICM42688 */
  Init_ICM42688(GPIO_NUM_14);                                                        /* Инициализация ICM42688 */

  Init_Orientation();                                                                /* Инициализация фильтра Махони */
  Init_Ext_Modules("ExtMods");                                                       /* Инициализация вируальных внешних модулей */
  Init_POE_CANFD();                                                                  /* Иництализация сервиса по работе с протокололом POE-CANFD */

                                                                                     /* ********************************************************** */
  /* Создаем задачу приложения */
  // if(xTaskCreate(app_task, "App Task", 4096, NULL, 5, NULL) != pdPASS) Fatal_Error("Init App Task", "Failed Creation Task");
  if(xTaskCreatePinnedToCore(app_task, "App Task", 4096, NULL, 5, NULL, 1) != pdPASS) Fatal_Error("Init App Task", "Failed Creation Task");
  SC_LOG_I("App Started", "");
}
