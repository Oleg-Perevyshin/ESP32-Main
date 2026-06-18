/* components/drivers/RM3100/RM3100.c */

#include "RM3100.h"

#include <esp_timer.h>
#include <string.h>

#include "common.h"
#include "config_service.h"
#include "system_console.h"

#define RM3100_ADDRESS                   0x20

/********************************************************************************************************************/
/* Адреса регистров */
#define ADDR_POLL                        0x00

// 5.1 Set the Cycle Count Registers (0x04 – 0x09)
#define X_AXIS_CCV_MSB_REG               0x04  // X Axis Cycle Count Value - MSB
#define X_AXIS_CCV_LSB_REG               0x05  // X Axis Cycle Count Value - LSB
#define Y_AXIS_CCV_MSB_REG               0x06  // X Axis Cycle Count Value - MSB
#define Y_AXIS_CCV_LSB_REG               0x07  // X Axis Cycle Count Value - LSB
#define Z_AXIS_CCV_MSB_REG               0x08  // X Axis Cycle Count Value - MSB
#define Z_AXIS_CCV_LSB_REG               0x09  // X Axis Cycle Count Value - LSB

// 5.2 Initiate Continuous Measurement Mode (0x01)
#define CMM_INIT_REG                     0x01

// 5.2.1 Setting the CMM Update Rate with TMRC (0x0B)
#define CMM_UPDATE_RATE_REG              0x0B  // Continuous Measurement Mode update rate

// 5.3 Initiate a Single Measurement (0x00)
#define SMM_INIT_REG                     0x00  // Initiate a Single(polling) Measurement (0x00)

// 5.6.1 Built-In Self Test Register (0x33)
#define BIST_REG                         0x33

// 5.4.1 Confirm New Data Ready
#define STATUS_REG                       0x34

// 5.5 Read the Measurement Results
#define X_AXIS_MEASUR_RES                0x24  // Measurement Results – X Axis
#define Y_AXIS_MEASUR_RES                0x27  // Measurement Results – X Axis
#define Z_AXIS_MEASUR_RES                0x2A  // Measurement Results – X Axis

// 5.6.2 HSHAKE Register (0x35)
#define HSHAKE_REG                       0x35  // Used to set conditions for clearing the DRDY pin

// 5.6.3 REVID Register (0x36)
#define REVID_REG                        0x36  // Provides revision identification of the MagI2C.

/********************************************************************************************************************/
/* Константы для записи в регистры */
#define RM_I2C_SlaveAddr                 0b01000000 /* 8 bit*/

// 5.1 Set the Cycle Count Registers
#define CCV_50                           0x32  // 50d
#define CCV_100                          0x64  // 100d
#define CCV_200                          0xC8  // 200d

// 5.2 Initiate Continuous Measurement Mode (0x01)
#define CMM_EN                           0b00000001  // 5.2 (enable Continuous Measurement Mode)
#define CMM_DIS                          0b00000000  // 5.2 (disable Continuous Measurement Mode)
#define DRDM_ALL_AXIS                    0b00000000  // 5.2 (set data ready bit to high after read data from all axis)
#define DRDM_ANY_AXIS                    0b00000001  // 5.2 (set data ready bit  to high after read data from one any axis)
#define AXIS_MEASUR_EN                   0b00000001  // 5.2 X axis measurement is enable + 5.3
#define AXIS_MEASUR_DIS                  0b00000000  // 5.2 X axis measurement is disable + 5.3


// 5.2.1 Setting the CMM Update Rate with TMRC (0x0b)
//! The larger the TMRC value, the longer the interval between measurements.
#define TMRC_1_7ms                       0x92  // Time Between Readings = 1.7ms, Update rate = 600HZ
#define TMRC_3ms                         0x93  // Time Between Readings = 3ms, Update rate = 300HZ
#define TMRC_7ms                         0x94  // Time Between Readings = 7ms, Update rate = 150HZ
#define TMRC_13ms                        0x95  // Time Between Readings = 13ms, Update rate = 75HZ
#define TMRC_27ms                        0x96  // Time Between Readings = 27ms, Update rate = 37HZ(default)
#define TMRC_55ms                        0x97  // Time Between Readings = 55ms, Update rate = 18HZ
#define TMRC_110ms                       0x98  // Time Between Readings = 110ms, Update rate = 9HZ
#define TMRC_220ms                       0x99  // Time Between Readings = 220ms, Update rate = 4.5HZ
#define TMRC_440ms                       0x9A  // Time Between Readings = 440ms, Update rate = 2.3HZ
#define TMRC_0_8s                        0x9B  // Time Between Readings = 0.8s, Update rate = 1.2HZ
#define TMRC_1_6s                        0x9C  // Time Between Readings = 1.6s, Update rate = 0.6HZ
#define TMRC_3_3s                        0x9D  // Time Between Readings = 3.3s, Update rate = 0.3HZ
#define TMRC_6_7s                        0x9E  // Time Between Readings = 6.7s, Update rate = 0.015HZ
#define TMRC_13s                         0x9F  // Time Between Readings = 13s, Update rate =  0.075HZ

// 5.6.2 HSHAKE Register (0x35)
#define HSHAKE_NO_DRDY_CLEAR             0b00001000  // DRC1 and DRC0 is cleared
#define REG_WRITE_DRDY_CLEAR             0b00001001  // DRC0  - DRDY is cleared by any device register write
#define READ_MEASUR_DRDY_CLEAR           0b00001010  // DRC1  - DRDY is cleared by reading the Measurement Results registers
#define READ_MEASUR_AND_WRITE_DRDY_CLEAR 0b00001011  // DRC1 and DRC0 is set
#define ERR_UNKNOWN_REG_WRITE            0b00010000  // NACK0 – This read-only bit is set to „1‟ when writing to an undefined register.
#define ERR_WORK_MODE                    0b00100000  // NACK1 – This read-only bit is set to „1‟ when writing into POLL when CMM in progress and on the contrary
#define ERR_DATA_NOT_READY               0b01000000  // NACK2 – Read-only: 1, если запрошено чтение, но данные ещё не готовы (DRDY = 0).

#define BIST_SELFTEST                    0b10001111  // Данные для записи в BIST reg для запуска самотестирования
#define POLL_XYZ                         0b01110000  // Данные для записи в POLL reg для запуска самотестирования
#define BIST_STOP_SELFTEST               0b00000000  // Данные для записи в BIST и POLL reg для остановки самотестирования

/* --- BIST Timeout Period (Table 5-6) --- */
/* BW1:bit3, BW0:bit2 */
#define BIST_TIMEOUT_UNUSED              (0b00) /* BW1=0, BW0=0 */
#define BIST_TIMEOUT_1CYCLE              (0b01) /* BW1=0, BW0=1 → 30 µs */
#define BIST_TIMEOUT_2CYCLES             (0b10) /* BW1=1, BW0=0 → 60 µs */
#define BIST_TIMEOUT_4CYCLES             (0b11) /* BW1=1, BW0=1 → 120 µs */

/* --- BIST LR Periods (Table 5-7, исправлено: BP1/BP0) --- */
/* BP1:bit1, BP0:bit0 */
#define BIST_LR_UNUSED                   (0b00) /* BP1=0, BP0=0 */
#define BIST_LR_1PERIOD                  (0b01) /* BP1=0, BP0=1 */
#define BIST_LR_2PERIODS                 (0b10) /* BP1=1, BP0=0 */
#define BIST_LR_4PERIODS                 (0b11) /* BP1=1, BP0=1 */

#define BIST_DUR_USEC                    100
#define STATUS_DRDY                      (1 << 7)
#define BIST_STE                         (1 << 7)
#define BIST_XYZ_OK                      ((1 << 4) | (1 << 5) | (1 << 6))

/* Маски ошибок из регистра HSHAKE (0x35) */
#define RM3100_NACK0_MASK                (1 << 4)  // Ошибка: запись в неопределённый регистр
#define RM3100_NACK1_MASK                (1 << 5)  // Ошибка: конфликт POLL и CMM
#define RM3100_NACK2_MASK                (1 << 6)  // Ошибка: данные не готовы (DRDY = 0)

/********************************************************************************************************************/
/* Структуры регистров */
#pragma pack(push, 1)

/* --- CMM (0x01) --- */
typedef union {
  struct {
    uint8_t START          : 1;  // [0] start/stop CMM
    uint8_t Reserved0_1bit : 1;  // [1] reserved
    uint8_t DRDM           : 1;  // [2] DRDY mode
    uint8_t Reserved0_3bit : 1;  // [3] reserved
    uint8_t CMX            : 1;  // [4]
    uint8_t CMY            : 1;  // [5]
    uint8_t CMZ            : 1;  // [6]
    uint8_t Reserved0_7bit : 1;  // [7] reserved
  } bit;
  uint8_t byte;
} RM3100_CMM_t;

/* TMRC (0x0B): [7:4] must be 0b1001, [3:0] selects update rate */
typedef union {
  struct {
    uint8_t TMRC : 8;
  } bit;
  uint8_t byte;
} RM3100_TMRC_t;

/* --- POLL (0x00) --- */
typedef union {
  struct {
    uint8_t Reserved0_0bit : 4;  // [3:0] reserved = 0
    uint8_t PMX            : 1;  // [4] Poll X
    uint8_t PMY            : 1;  // [5] Poll Y
    uint8_t PMZ            : 1;  // [6] Poll Z
    uint8_t Reserved0_7bit : 1;  // [7] reserved = 0
  } bit;
  uint8_t byte;
} RM3100_POLL_t;

/* --- Cycle Count (0x04–0x09) --- */
typedef union {
  struct {
    uint16_t CC;  // 16‑битное значение cycle count
  } bit;
  uint16_t word;
} RM3100_CC_t;

/* --- BIST (0x33) --- */
typedef union {
  struct {
    uint8_t BP  : 2;  // [0] BP1 BP2
    uint8_t BW  : 2;  // [2] BW1 BW2
    uint8_t XOK : 1;  // [4] RO
    uint8_t YOK : 1;  // [5] RO
    uint8_t ZOK : 1;  // [6] RO
    uint8_t STE : 1;  // [7] Start self‑test
  } bit;
  uint8_t byte;
} RM3100_BIST_t;

/* --- HSHAKE (0x35) --- */
typedef union {
  struct {
    uint8_t DRC            : 4;  // [0] 1, 0, DRC1, DRC0
    uint8_t NACK0          : 1;  // [4] RO
    uint8_t NACK1          : 1;  // [5] RO
    uint8_t NACK2          : 1;  // [6] RO
    uint8_t Reserved0_7bit : 1;  // [7] reserved
  } bit;
  uint8_t byte;
} RM3100_HSHAKE_t;
#pragma pack(pop)

/* Перечисление осей */
typedef enum { AXIS_X = 1, AXIS_Y, AXIS_Z } axis_t;

/* Выбор режима для настройки */
typedef enum { CMM_MODE = 1, POLL_MODE } measurement_mode_t;

/********************************************************************************************************************/
/* Основные функции инициализации и управления RM3100 */
void    RM3100SetCycleCount();                              // 5.1 Настройка CYCLE COUNT
void    RM3100SetMeasurementMode(measurement_mode_t mode);  // 5.2–5.3 Установка режима измерения
void    RM3100DRDYPinConfig();                              // 5.6.2 Настройка DRDY (HSHAKE)
uint8_t RM3100CheckErrors();                                // 5.6.2 Проверка ошибок (HSHAKE)
uint8_t MagnetometerGetStatus();                            // 5.4.1 Чтение STATUS-регистра
int8_t  RM3100SetSelfTestBits();                            // 5.6.1 Установка битов самотеста

/********************************************************************************************************************/
/* Вспомогательные функции получения параметров */
uint16_t RM3100_GetGain(uint8_t axis);  // Получение коэффициента усиления
void     RM3100BuiltInSelfTest();       // 5.6.1 Выполнение самотеста
void     RM3100UpdateCMMRate();         // 5.2.1 Обновление частоты TMRC

/********************************************************************************************************************/
/* Хэндлер семафора для RM3100 модуля.
 * Используется для синхронизации доступа к I2C-шине при работе с магнитометром.
 * Обязателен при многозадачности, чтобы избежать конфликтов при передаче данных.
 */
SemaphoreHandle_t Magnetometer_I2C_SemaphoreHandler;

/******************************************************/
/* I2C дескриптор */
i2c_master_dev_handle_t RM3100_I2C_Handle = NULL;

/* ********************************************************** */
/* Настройки компонента */
mag_config_t mag_config                   = {0};

static inline uint16_t RM3100_TmrcToPeriodMs(uint8_t tmrc_reg) {
  switch(tmrc_reg) {
    case TMRC_1_7ms: return 2;    // Time Between Readings = 1.7 ms, Update rate = 600 Hz
    case TMRC_3ms: return 3;      // Time Between Readings = 3 ms,   Update rate = 300 Hz
    case TMRC_7ms: return 7;      // Time Between Readings = 7 ms,   Update rate = 150 Hz
    case TMRC_13ms: return 13;    // Time Between Readings = 13 ms,  Update rate = 75 Hz
    case TMRC_27ms: return 27;    // Time Between Readings = 27 ms,  Update rate = 37 Hz (default)
    case TMRC_55ms: return 55;    // Time Between Readings = 55 ms,  Update rate = 18 Hz
    case TMRC_110ms: return 110;  // Time Between Readings = 110 ms, Update rate = 9 Hz
    case TMRC_220ms: return 220;  // Time Between Readings = 220 ms, Update rate = 4.5 Hz
    case TMRC_440ms: return 440;  // Time Between Readings = 440 ms, Update rate = 2.3 Hz
    case TMRC_0_8s: return 800;   // Time Between Readings = 0.8 s,  Update rate = 1.2 Hz
    case TMRC_1_6s: return 1600;  // Time Between Readings = 1.6 s,  Update rate = 0.6 Hz
    case TMRC_3_3s: return 3300;  // Time Between Readings = 3.3 s,  Update rate = 0.3 Hz
    case TMRC_6_7s: return 6700;  // Time Between Readings = 6.7 s,  Update rate = 0.15 Hz
    case TMRC_13s: return 13000;  // Time Between Readings = 13 s,   Update rate = 0.075 Hz
    default: return 1000;         // fallback: 1 секунда
  }
}

uint16_t GetMagnetometerMs(void) { return RM3100_TmrcToPeriodMs(mag_config.settings.bitfield.cmm_data_rate); };

/* ********************************************************** */
/* Регистрация устройства на шине I2C */
void Register_RM3100_I2C(i2c_port_t port) {
  /* Регистрируем через сервис */
  RM3100_I2C_Handle = I2C_Register_Device(port, "RM3100", RM3100_ADDRESS, 400000);
  if(!RM3100_I2C_Handle) Fatal_Error("RM3100", "Failed I2C Registration");
}

void Init_RM3100() {
  /* Creating a semaphore. */
  Magnetometer_I2C_SemaphoreHandler = xSemaphoreCreateBinary();

  uint8_t RM3100_ID                 = RM3100ReadID();
  SC_LOG_D("Init Magn", "ID: 0x%02X", RM3100_ID);

  /* Инициализация RM3100 */
  RM3100Configuration();

  /* Создание задачи Magn */
  // if(xTaskCreate(Task_RM3100, "RM3100 Task", 4096, NULL, 5, NULL) != pdPASS) { Fatal_Error("Register_RM3100_I2C", "Task RM3100 Not Created"); }

  SC_LOG_I("Init Magn", "");
}

/* ********************************************************** */
/* ********************************************************** */
/* Callback после чтения из NVS */
static void on_load(void) { SC_LOG_D("rm3100", "Callback on_load"); }

/* Callback после сохрания в NVS */
static void on_save(void) { SC_LOG_D("rm3100", "Callback on_save"); }

/* Callback сброса настроек по умолчанию */
static void Reset_Config(void) {
  SC_LOG_D("Reset Config", "Group rm3100");
  mag_config.settings.bitfield.mode                          = CMM_EN;
  mag_config.settings.bitfield.drdy_trigger_condition        = DRDM_ALL_AXIS;
  mag_config.settings.bitfield.cmm_data_rate                 = TMRC_7ms;
  mag_config.settings.bitfield.drdy_clear_condition          = READ_MEASUR_DRDY_CLEAR;  // режим сброса DRDY — по чтению
  mag_config.settings.bitfield.lr_periods_bist               = BIST_LR_4PERIODS;
  mag_config.settings.bitfield.timeout_period_for_lr_periods = BIST_TIMEOUT_4CYCLES;
  mag_config.settings.bitfield.ste                           = 0;
  mag_config.settings.bitfield.status                        = 0;
  mag_config.axisxsettings.bitfield.cycle_count              = CCV_200;
  mag_config.axisxsettings.bitfield.enable_cmm               = AXIS_MEASUR_EN;
  mag_config.axisxsettings.bitfield.enable_poll              = AXIS_MEASUR_DIS;
  mag_config.axisxsettings.bitfield.offset                   = 0;
  mag_config.axisysettings.bitfield.cycle_count              = CCV_200;
  mag_config.axisysettings.bitfield.enable_cmm               = AXIS_MEASUR_EN;
  mag_config.axisysettings.bitfield.enable_poll              = AXIS_MEASUR_DIS;
  mag_config.axisysettings.bitfield.offset                   = 0;
  mag_config.axiszsettings.bitfield.cycle_count              = CCV_200;
  mag_config.axiszsettings.bitfield.enable_cmm               = AXIS_MEASUR_EN;
  mag_config.axiszsettings.bitfield.enable_poll              = AXIS_MEASUR_DIS;
  mag_config.axiszsettings.bitfield.offset                   = 0;
}

/* Записи NVS */
// static nvs_entry_t rm3100_entries[] = {
//     {"RM3100.Setting", &mag_config.settings, NVS_TYPE_U32, sizeof(mag_config.settings),true, RM3100Configuration},
//     {"RM3100.AxisX", &mag_config.axisxsettings, NVS_TYPE_U32, sizeof(mag_config.axisxsettings),true, RM3100Configuration},
//     {"RM3100.AxisY", &mag_config.axisysettings, NVS_TYPE_U32, sizeof(mag_config.axisysettings),true, RM3100Configuration},
//     {"RM3100.AxisZ", &mag_config.axiszsettings, NVS_TYPE_U32, sizeof(mag_config.axiszsettings),true, RM3100Configuration},
//     {NULL, NULL, 0, 0, NULL},
// };
static nvs_entry_t rm3100_entries[] = {
    {"RM3100.Setting", &mag_config.settings, NVS_TYPE_U32, sizeof(mag_config.settings), true, RM3100Configuration},
    {"RM3100.CMM_X", &mag_config.axisxsettings, NVS_TYPE_U32, sizeof(mag_config.axisxsettings), true, RM3100Configuration},
    {"RM3100.CC_X", &mag_config.axisxsettings, NVS_TYPE_U32, sizeof(mag_config.axisxsettings), true, RM3100Configuration},
    {"RM3100.OS_X", &mag_config.axisxsettings, NVS_TYPE_U32, sizeof(mag_config.axisxsettings), true, RM3100Configuration},
    {"RM3100.AxisY", &mag_config.axisysettings, NVS_TYPE_U32, sizeof(mag_config.axisysettings), true, RM3100Configuration},
    {"RM3100.AxisZ", &mag_config.axiszsettings, NVS_TYPE_U32, sizeof(mag_config.axiszsettings), true, RM3100Configuration},
    {NULL, NULL, 0, 0, false, NULL},
};

/* ********************************************************** */
/* Возвращаем объект с настройками модуля */
static JSON* Get_Config(void) {
  /* Создаем объект для настроек */
  JSON* root = JSON_CreateObject();
  if(!root) return NULL;

  /* Добавляем данные из структуры в объект для настроек */
  JSON_AddNumberToObject(root, "RM3100.Setting", mag_config.settings.word);
  JSON_AddNumberToObject(root, "RM3100.AxisX", mag_config.axisxsettings.word);
  JSON_AddNumberToObject(root, "RM3100.AxisY", mag_config.axisysettings.word);
  JSON_AddNumberToObject(root, "RM3100.AxisZ", mag_config.axiszsettings.word);
  return root;
}

/* Функция регистрации конфигурации */
void Init_RM3100_Config(const char* group_name) {
  const nvs_group_t group = {
      .name           = group_name,
      .section_config = rm3100_entries,
      .on_load        = on_load,
      .on_save        = on_save,
      .on_missing     = Reset_Config,
      .config_getter  = Get_Config,
  };
  esp_err_t err = Config_Group_Registrar(&group);
  if(err == ESP_OK) {
    err = Config_Load_NVS(group_name); /* Загружаем конфигурации RM3100 из NVS */
    if(err != ESP_OK) SC_LOG_E("%s Config", "Load Failed, Code: %s", group_name, esp_err_to_name(err));
  }
}

/************************************************************************************/
/* Основная функция инициализации магнитометра RM3100.
 * Последовательно выполняет все необходимые шаги для запуска устройства в режиме CMM */
void RM3100Configuration() {
  /* 5.7 Built-In Self Test — проверка работоспособности устройства.
   * Если тест не пройден, вызывается фатальная ошибка и дальнейшая работа невозможна.
   */
  RM3100BuiltInSelfTest();

  /* 5.1 Настройка регистров Cycle Count (0x04 – 0x09).
   * Определяет длительность измерения и максимальную частоту выборки.
   */
  RM3100SetCycleCount();

  /* 5.2 Инициализация режима непрерывного измерения (CMM).
   * Устанавливаются активные оси, режим DRDM и бит запуска.
   */
  RM3100SetMeasurementMode(CMM_MODE);

  /* 5.2.1 Установка частоты обновления через TMRC (регистр 0x0B).
   * Значение TMRC определяет интервал между измерениями, но может быть ограничено RM3100CycleCount.
   */
  RM3100UpdateCMMRate();

  /* 5.6.2 Настройка поведения пина DRDY через регистр HSHAKE (0x35).
   * Устанавливается режим сброса DRDY: например, сброс при чтении данных (DRC1 = 1).
   * Это позволяет точно контролировать момент готовности новых данных.
   */
  RM3100DRDYPinConfig();
}

/********************************************************************************************************************/
/* Функция передачи данных к магнитометру RM3100 через I2C. */
int8_t RM3100_Transfer(const uint8_t* write_buffer, size_t write_size, uint8_t* read_buffer, size_t read_size) {
  if(!RM3100_I2C_Handle) return ESP_FAIL;
  i2c_packet_t i2c_packet;
  i2c_packet.dev_handle    = RM3100_I2C_Handle;
  i2c_packet.write_buffer  = (uint8_t*) write_buffer;
  i2c_packet.write_size    = write_size;
  i2c_packet.read_buffer   = read_buffer;
  i2c_packet.read_size     = read_size;
  i2c_packet.timeout_ticks = pdMS_TO_TICKS(1000);
  i2c_packet.semaphore     = Magnetometer_I2C_SemaphoreHandler;
  if(I2C_Device_Send(RM3100_I2C_Handle, &i2c_packet) != ESP_OK) return ESP_FAIL;

  return ESP_OK;
}

/********************************************************************************************************************/
/* Функция настройки регистров Cycle Count для осей X, Y, Z. */
void RM3100SetCycleCount() {
  uint8_t i2cTxBuf[7] = {0};
  uint8_t i2cRxBuf[6] = {0};
  uint8_t status      = ESP_FAIL;

  i2cTxBuf[0]         = X_AXIS_CCV_MSB_REG;
  i2cTxBuf[1]         = (uint8_t) (mag_config.axisxsettings.bitfield.cycle_count >> 8);
  i2cTxBuf[2]         = (uint8_t) (mag_config.axisxsettings.bitfield.cycle_count);
  i2cTxBuf[3]         = (uint8_t) (mag_config.axisysettings.bitfield.cycle_count >> 8);
  i2cTxBuf[4]         = (uint8_t) (mag_config.axisysettings.bitfield.cycle_count);
  i2cTxBuf[5]         = (uint8_t) (mag_config.axiszsettings.bitfield.cycle_count >> 8);
  i2cTxBuf[6]         = (uint8_t) (mag_config.axiszsettings.bitfield.cycle_count);
  if(RM3100_Transfer(i2cTxBuf, sizeof(i2cTxBuf), NULL, 0) != ESP_OK) SC_LOG_W("RM3100SetCycleCount", "First Transfer");

  uint8_t regAddress = X_AXIS_CCV_MSB_REG;
  if(RM3100_Transfer(&regAddress, sizeof(regAddress), i2cRxBuf, sizeof(i2cRxBuf)) != ESP_OK) SC_LOG_W("RM3100SetCycleCount", "Second Transfer");
  for(uint8_t i = 0; i < sizeof(i2cRxBuf); i++) {
    if(i2cTxBuf[i + 1] != i2cRxBuf[i]) {
      SC_LOG_E("RM3100SetCycleCount", "");
      return;
    }
  }
}

/********************************************************************************************************************/
/* Функция установки режима измерения: CMM или SMM. */
void RM3100SetMeasurementMode(measurement_mode_t mode) {
  uint8_t i2cTxBuf[2] = {0, 0};
  if(mode == CMM_MODE) {
    RM3100_CMM_t cmm = {0};
    cmm.bit.START    = mag_config.settings.bitfield.mode;  // включаем CMM
    cmm.bit.DRDM     = mag_config.settings.bitfield.drdy_trigger_condition;
    cmm.bit.CMX      = mag_config.axisxsettings.bitfield.enable_cmm;
    cmm.bit.CMY      = mag_config.axisysettings.bitfield.enable_cmm;
    cmm.bit.CMZ      = mag_config.axiszsettings.bitfield.enable_cmm;
    i2cTxBuf[0]      = CMM_INIT_REG;
    i2cTxBuf[1]      = cmm.byte;
  } else if(mode == POLL_MODE) {
    RM3100_POLL_t poll = {0};
    poll.bit.PMX       = mag_config.axisxsettings.bitfield.enable_poll;
    poll.bit.PMY       = mag_config.axisysettings.bitfield.enable_poll;
    poll.bit.PMZ       = mag_config.axiszsettings.bitfield.enable_poll;
    i2cTxBuf[0]        = SMM_INIT_REG;
    i2cTxBuf[1]        = poll.byte;
  } else {
    SC_LOG_W("RM3100SetMeasurementMode", "Unknown mode");
    return;
  }
  if(RM3100_Transfer(i2cTxBuf, sizeof(i2cTxBuf), NULL, 0) != ESP_OK) SC_LOG_W("RM3100SetMeasurementMode", "");
  return;
}

/********************************************************************************************************************/
/* Обновление частоты измерений в режиме CMM (регистр TMRC). */
void RM3100UpdateCMMRate() {
  uint8_t i2cTxBuf[2] = {CMM_UPDATE_RATE_REG, (uint8_t) mag_config.settings.bitfield.cmm_data_rate};
  if(RM3100_Transfer(i2cTxBuf, sizeof(i2cTxBuf), NULL, 0) != ESP_OK) SC_LOG_W("RM3100UpdateCMMRate", "");
  return;
}

/********************************************************************************************************************/
/* Функция установки битов самотеста (Built-In Self Test). */
int8_t RM3100SetSelfTestBits() {
  RM3100_BIST_t bist  = {0};
  bist.bit.BP         = mag_config.settings.bitfield.lr_periods_bist;
  bist.bit.BW         = mag_config.settings.bitfield.timeout_period_for_lr_periods;
  bist.bit.STE        = mag_config.settings.bitfield.ste;

  uint8_t i2cTxBuf[2] = {BIST_REG, bist.byte};
  return RM3100_Transfer(i2cTxBuf, sizeof(i2cTxBuf), NULL, 0);
}

/********************************************************************************************************************/
/* Функция чтения битов самотеста из регистра BIST (0x33). */
uint8_t RM3100ReadSelfTestBits() {
  uint8_t regAddress = BIST_REG;
  uint8_t i2cDataRx  = 0;
  RM3100_Transfer(&regAddress, sizeof(regAddress), &i2cDataRx, sizeof(i2cDataRx));
  return i2cDataRx;
}

/********************************************************************************************************************/
/* Запись битов POLL для запуска самотеста (0x70 → регистр 0x00). */
int8_t RM3100SetPollBitsForBIST() {
  RM3100_POLL_t poll = {0};
  poll.bit.PMX       = 1;
  poll.bit.PMY       = 1;
  poll.bit.PMZ       = 1;

  uint8_t tx[2]      = {ADDR_POLL, poll.byte};
  return RM3100_Transfer(tx, sizeof(tx), NULL, 0);
}

/********************************************************************************************************************/
/* Функция конфигурации поведения пина DRDY через регистр HSHAKE (0x35). */
void RM3100DRDYPinConfig() {
  RM3100_HSHAKE_t hshake = {0};
  hshake.bit.DRC         = (uint8_t) mag_config.settings.bitfield.drdy_clear_condition;
  uint8_t i2cTxBuf[2]    = {HSHAKE_REG, hshake.byte};
  if(RM3100_Transfer(i2cTxBuf, sizeof(i2cTxBuf), NULL, 0) != ESP_OK) SC_LOG_W("RM3100DRDYPinConfig", "");
  return;
}

/********************************************************************************************************************/
/* Функция проверки ошибок через регистр HSHAKE (0x35). */
uint8_t RM3100CheckErrors() {
  uint8_t reg = HSHAKE_REG;
  uint8_t rx  = 0;
  RM3100_Transfer(&reg, sizeof(reg), &rx, sizeof(rx));
  return ((rx >> 4) & 0b00000111);
}

/********************************************************************************************************************/
/* Функция чтения результатов измерения по осям X, Y, Z. */
int8_t RM3100ReadMeasurementResult() {
  uint8_t regAddress = X_AXIS_MEASUR_RES;
  uint8_t i2cDataRxBuf[9];

  // Если режим выключен — сначала включаем измерение
  if(mag_config.settings.bitfield.mode == CMM_DIS) { RM3100SetMeasurementMode(CMM_MODE); }

  // Читаем результаты измерений
  if(RM3100_Transfer(&regAddress, sizeof(regAddress), i2cDataRxBuf, sizeof(i2cDataRxBuf)) != 0) { return -1; };

  /* Rearrange mag data */
  int32_t xraw                 = ((i2cDataRxBuf[0] << 24) | (i2cDataRxBuf[1] << 16) | (i2cDataRxBuf[2]) << 8);
  int32_t yraw                 = ((i2cDataRxBuf[3] << 24) | (i2cDataRxBuf[4] << 16) | (i2cDataRxBuf[5]) << 8);
  int32_t zraw                 = ((i2cDataRxBuf[6] << 24) | (i2cDataRxBuf[7] << 16) | (i2cDataRxBuf[8]) << 8);

  /* Truncate to 16-bit integers and pass along */
  mag_config.magData.raw[0]    = (int16_t) (xraw >> 16);
  mag_config.magData.raw[1]    = (int16_t) (yraw >> 16);
  mag_config.magData.raw[2]    = (int16_t) (zraw >> 16);

  // mag_config.magData.uT[0]     = (float) mag_config.magData.raw[0] / RM3100_GetGain(AXIS_X);
  // mag_config.magData.uT[1]     = (float) mag_config.magData.raw[1] / RM3100_GetGain(AXIS_Y);
  // mag_config.magData.uT[2]     = (float) mag_config.magData.raw[2] / RM3100_GetGain(AXIS_Z);

  mag_config.magData.timestamp = (uint64_t) esp_timer_get_time();

  return 0;
}

/********************************************************************************************************************/
/* Функция чтения регистра STATUS (0x34). */
uint8_t MagnetometerGetStatus() {
  uint8_t regAddress = STATUS_REG;
  uint8_t i2cDataRx  = 0;
  RM3100_Transfer(&regAddress, sizeof(regAddress), &i2cDataRx, sizeof(i2cDataRx));
  return i2cDataRx;
}

/********************************************************************************************************************/
/* Функция чтения идентификатора устройства из регистра REVID (0x36). */
uint16_t RM3100ReadID() {
  uint8_t regAddress = REVID_REG;
  uint8_t i2cDataRx  = 0;
  RM3100_Transfer(&regAddress, sizeof(regAddress), &i2cDataRx, sizeof(i2cDataRx));
  return i2cDataRx;
}

/********************************************************************************************************************/
/* Функция выполнения встроенного самотеста (Built-In Self Test) — регистр BIST (0x33). */
void RM3100BuiltInSelfTest() {
  // Запускаем самотест: записываем 0x8F в регистр BIST
  mag_config.settings.bitfield.ste = 1;
  RM3100SetSelfTestBits();

  // Выключить CMM режим
  mag_config.settings.bitfield.mode = CMM_DIS;
  RM3100SetMeasurementMode(CMM_MODE);

  // Переключаемся в режим одиночного измерения (SMM) и включаем все оси
  mag_config.axisxsettings.bitfield.enable_poll = AXIS_MEASUR_EN;
  mag_config.axisysettings.bitfield.enable_poll = AXIS_MEASUR_EN;
  mag_config.axiszsettings.bitfield.enable_poll = AXIS_MEASUR_EN;
  RM3100SetMeasurementMode(POLL_MODE);

  vTaskDelay(pdMS_TO_TICKS(10));

  // Читаем регистр BIST для оценки результата
  uint8_t cmd = RM3100ReadSelfTestBits();

  if(!(cmd & BIST_STE)) { SC_LOG_E("BIST", "STE is 0"); }
  if(!(cmd & (1 << 4))) { SC_LOG_E("BIST", "XOK is 0"); }
  if(!(cmd & (1 << 5))) { SC_LOG_E("BIST", "YOK is 0"); }
  if(!(cmd & (1 << 6))) { SC_LOG_E("BIST", "ZOK is 0"); }

  // Проверка BW (бит3:бит2)
  uint8_t bw = (cmd >> 2) & 0x03;  // BW1:BW0
  if(bw == 0) { SC_LOG_E("BIST", "BW invalid (00)"); }

  // Проверка BP (бит1:бит0)
  uint8_t bp = cmd & 0x03;  // BP1:BP0
  if(bp == 0) { SC_LOG_E("BIST", "BP invalid (00)"); }

  // Если бит STE не установлен — результат недействителен, повторяем попытку
  if(!(cmd & BIST_STE) || !(cmd & BIST_XYZ_OK)) Fatal_Error("RM3100BuiltInSelfTest", "");

  // Самотест завершён — отключаем режим самотеста
  mag_config.settings.bitfield.ste = 0;
  RM3100SetSelfTestBits();

  // Возвращаем параметры конфигурации к значениям по умолчанию
  mag_config.settings.bitfield.mode = CMM_EN;
  RM3100SetMeasurementMode(CMM_MODE);
}

/********************************************************************************************************************/
/* Функция вычисления коэффициента усиления по оси. */
uint16_t RM3100_GetGain(uint8_t axis) {
  uint16_t ccv = (axis == AXIS_X)   ? mag_config.axisxsettings.bitfield.cycle_count
                 : (axis == AXIS_Y) ? mag_config.axisysettings.bitfield.cycle_count
                                    : mag_config.axiszsettings.bitfield.cycle_count;
  return ccv == CCV_50 ? 20 : ccv == CCV_100 ? 38 : 75;
}
