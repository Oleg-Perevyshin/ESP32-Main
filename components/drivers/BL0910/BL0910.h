/* components/drivers/BL0910/BL0910.h */
#pragma once

#include <driver/uart.h>
#include <stdbool.h>
#include <stdint.h>


/* Интерфейс взаимодействия BL0910 */
typedef enum {
  BL0910_IFACE_SPI  = 0,
  BL0910_IFACE_UART = 1,
} bl0910_iface_t;

/* Структура обработчика */
typedef struct {
  bl0910_iface_t iface;
  union {
    struct {
      int      spi_host;
      int      cs_pin;
      int      mosi_pin;
      int      miso_pin;
      int      sclk_pin;
      uint32_t clock_speed_hz;
    } spi;
    struct {
      uart_port_t uart_num;
      int         tx_pin;
      int         rx_pin;
      int         baud_rate;
    } uart;
  } config;
  float vref; /* Внутренний опорный уровень напряжения (1.097V) */
  float ki;   /* Коэффициент тока */
  float kv;   /* Коэффициент напряжения */
  float kp;   /* Коэффициент мощности */
  float ke;   /* Коэффициент энергии */
} bl0910_handle_t;


/* Адреса регистров */
#define BL0910_REG_WAVE_1             0x01
#define BL0910_REG_WAVE_2             0x02
#define BL0910_REG_WAVE_3             0x03
#define BL0910_REG_WAVE_4             0x04
#define BL0910_REG_WAVE_5             0x05
#define BL0910_REG_WAVE_6             0x06
#define BL0910_REG_WAVE_7             0x07
#define BL0910_REG_WAVE_8             0x08
#define BL0910_REG_WAVE_9             0x09
#define BL0910_REG_WAVE_10            0x0A
#define BL0910_REG_WAVE_11            0x0B

#define BL0910_REG_RMS_1              0x0C
#define BL0910_REG_RMS_2              0x0D
#define BL0910_REG_RMS_3              0x0E
#define BL0910_REG_RMS_4              0x0F
#define BL0910_REG_RMS_5              0x10
#define BL0910_REG_RMS_6              0x11
#define BL0910_REG_RMS_7              0x12
#define BL0910_REG_RMS_8              0x13
#define BL0910_REG_RMS_9              0x14
#define BL0910_REG_RMS_10             0x15
#define BL0910_REG_RMS_11             0x16

#define BL0910_REG_FAST_RMS_1         0x17
#define BL0910_REG_FAST_RMS_2         0x18
#define BL0910_REG_FAST_RMS_3         0x19
#define BL0910_REG_FAST_RMS_4         0x1A
#define BL0910_REG_FAST_RMS_5         0x1B
#define BL0910_REG_FAST_RMS_6         0x1C
#define BL0910_REG_FAST_RMS_7         0x1D
#define BL0910_REG_FAST_RMS_8         0x1E
#define BL0910_REG_FAST_RMS_9         0x1F
#define BL0910_REG_FAST_RMS_10        0x20
#define BL0910_REG_FAST_RMS_11        0x21

#define BL0910_REG_WATT_1             0x22
#define BL0910_REG_WATT_2             0x23
#define BL0910_REG_WATT_3             0x24
#define BL0910_REG_WATT_4             0x25
#define BL0910_REG_WATT_5             0x26
#define BL0910_REG_WATT_6             0x27
#define BL0910_REG_WATT_7             0x28
#define BL0910_REG_WATT_8             0x29
#define BL0910_REG_WATT_9             0x2A
#define BL0910_REG_WATT_10            0x2B
#define BL0910_REG_WATT_TOTAL         0x2C

#define BL0910_REG_FVAR               0x2D
#define BL0910_REG_VA                 0x2E

#define BL0910_REG_CF_CNT_1           0x2F
#define BL0910_REG_CF_CNT_2           0x30
#define BL0910_REG_CF_CNT_3           0x31
#define BL0910_REG_CF_CNT_4           0x32
#define BL0910_REG_CF_CNT_5           0x33
#define BL0910_REG_CF_CNT_6           0x34
#define BL0910_REG_CF_CNT_7           0x35
#define BL0910_REG_CF_CNT_8           0x36
#define BL0910_REG_CF_CNT_9           0x37
#define BL0910_REG_CF_CNT_10          0x38
#define BL0910_REG_CF_CNT_TOTAL       0x39
#define BL0910_REG_CFQ_CNT_TOTAL      0x3A
#define BL0910_REG_CFS_CNT_TOTAL      0x3B

#define BL0910_REG_ANGLE_1            0x3C
#define BL0910_REG_ANGLE_2            0x3D
#define BL0910_REG_ANGLE_3            0x3E
#define BL0910_REG_ANGLE_4            0x3F
#define BL0910_REG_ANGLE_5            0x40
#define BL0910_REG_ANGLE_6            0x41
#define BL0910_REG_ANGLE_7            0x42
#define BL0910_REG_ANGLE_8            0x43
#define BL0910_REG_ANGLE_9            0x44
#define BL0910_REG_ANGLE_10           0x45

#define BL0910_REG_FAST_RMS_H_1       0x46
#define BL0910_REG_FAST_RMS_H_2       0x47
#define BL0910_REG_FAST_RMS_H_3       0x48
#define BL0910_REG_FAST_RMS_H_4       0x49
#define BL0910_REG_FAST_RMS_H_5       0x57
#define BL0910_REG_FAST_RMS_H_6       0x58
#define BL0910_REG_FAST_RMS_H_7       0x59
#define BL0910_REG_FAST_RMS_H_8       0x5A
#define BL0910_REG_FAST_RMS_H_9       0x5B
#define BL0910_REG_FAST_RMS_H_10      0x5C

#define BL0910_REG_PF                 0x4A
#define BL0910_REG_LINE_WATTHR        0x4B
#define BL0910_REG_LINE_VARH          0x4C
#define BL0910_REG_SIGN               0x4D
#define BL0910_REG_PERIOD             0x4E
#define BL0910_REG_STATUS1            0x54
#define BL0910_REG_STATUS3            0x56
#define BL0910_REG_TPS1               0x5E
#define BL0910_REG_TPS2               0x5F
#define BL0910_REG_GAIN1              0x60
#define BL0910_REG_GAIN2              0x61
#define BL0910_REG_PHASE_1_2          0x64
#define BL0910_REG_PHASE_3_4          0x65
#define BL0910_REG_PHASE_5_6          0x66
#define BL0910_REG_PHASE_7_8          0x67
#define BL0910_REG_PHASE_9_10         0x68
#define BL0910_REG_PHASE_11           0x69
#define BL0910_REG_VAR_PHCAL_I        0x6A
#define BL0910_REG_VAR_PHCAL_V        0x6B
#define BL0910_REG_RMS_GAIN_1         0x6C
#define BL0910_REG_RMS_GAIN_2         0x6D
#define BL0910_REG_RMS_GAIN_3         0x6E
#define BL0910_REG_RMS_GAIN_4         0x6F
#define BL0910_REG_RMS_GAIN_5         0x70
#define BL0910_REG_RMS_GAIN_6         0x71
#define BL0910_REG_RMS_GAIN_7         0x72
#define BL0910_REG_RMS_GAIN_8         0x73
#define BL0910_REG_RMS_GAIN_9         0x74
#define BL0910_REG_RMS_GAIN_10        0x75
#define BL0910_REG_RMS_GAIN_11        0x76
#define BL0910_REG_RMS_OFFSET_1       0x77
#define BL0910_REG_RMS_OFFSET_2       0x78
#define BL0910_REG_RMS_OFFSET_3       0x79
#define BL0910_REG_RMS_OFFSET_4       0x7A
#define BL0910_REG_RMS_OFFSET_5       0x7B
#define BL0910_REG_RMS_OFFSET_6       0x7C
#define BL0910_REG_RMS_OFFSET_7       0x7D
#define BL0910_REG_RMS_OFFSET_8       0x7E
#define BL0910_REG_RMS_OFFSET_9       0x7F
#define BL0910_REG_RMS_OFFSET_10      0x80
#define BL0910_REG_RMS_OFFSET_11      0x81
#define BL0910_REG_WA_LOW_OFFSET_1_2  0x82
#define BL0910_REG_WA_LOW_OFFSET_3_4  0x83
#define BL0910_REG_WA_LOW_OFFSET_5_6  0x84
#define BL0910_REG_WA_LOW_OFFSET_7_8  0x85
#define BL0910_REG_WA_LOW_OFFSET_9_10 0x86
#define BL0910_REG_FVAR_LOW_OFFSET    0x87
#define BL0910_REG_VAR_CREEP_WA_CREEP 0x88
#define BL0910_REG_WA_CREEP2          0x89
#define BL0910_REG_RMS_CREEP          0x8A
#define BL0910_REG_FAST_RMS_CTRL      0x8B
#define BL0910_REG_I_PKLVL_V_PKLVL    0x8C
#define BL0910_REG_SAGCYC_ZXTOUT      0x8E
#define BL0910_REG_SAGLVL_LINECYC     0x8F
#define BL0910_REG_FLAG_CTRL          0x90
#define BL0910_REG_FLAG_CTRL1         0x91
#define BL0910_REG_FLAG_CTRL2         0x92
#define BL0910_REG_ADC_PD             0x93
#define BL0910_REG_TPS_CTRL           0x94
#define BL0910_REG_TPS2_A_B           0x95
#define BL0910_REG_MODE1              0x96
#define BL0910_REG_MODE2              0x97
#define BL0910_REG_MODE               0x98
#define BL0910_REG_MASK1              0x9A
#define BL0910_REG_RST_ENG            0x9D
#define BL0910_REG_USR_WRPROT         0x9E
#define BL0910_REG_SOFT_RESET         0x9F
#define BL0910_REG_CHANNEL_GAIN_1     0xA0
#define BL0910_REG_CHANNEL_GAIN_2     0xA1
#define BL0910_REG_CHANNEL_GAIN_3     0xA2
#define BL0910_REG_CHANNEL_GAIN_4     0xA3
#define BL0910_REG_CHANNEL_GAIN_5     0xA4
#define BL0910_REG_CHANNEL_GAIN_6     0xA5
#define BL0910_REG_CHANNEL_GAIN_7     0xA6
#define BL0910_REG_CHANNEL_GAIN_8     0xA7
#define BL0910_REG_CHANNEL_GAIN_9     0xA8
#define BL0910_REG_CHANNEL_GAIN_10    0xA9
#define BL0910_REG_CHANNEL_GAIN_11    0xAA
#define BL0910_REG_CHANNEL_OFFSET_1   0xAB
#define BL0910_REG_CHANNEL_OFFSET_2   0xAC
#define BL0910_REG_CHANNEL_OFFSET_3   0xAD
#define BL0910_REG_CHANNEL_OFFSET_4   0xAE
#define BL0910_REG_CHANNEL_OFFSET_5   0xAF
#define BL0910_REG_CHANNEL_OFFSET_6   0xB0
#define BL0910_REG_CHANNEL_OFFSET_7   0xB1
#define BL0910_REG_CHANNEL_OFFSET_8   0xB2
#define BL0910_REG_CHANNEL_OFFSET_9   0xB3
#define BL0910_REG_CHANNEL_OFFSET_10  0xB4
#define BL0910_REG_CHANNEL_OFFSET_11  0xB5
#define BL0910_REG_WATT_GAIN_1        0xB6
#define BL0910_REG_WATT_GAIN_2        0xB7
#define BL0910_REG_WATT_GAIN_3        0xB8
#define BL0910_REG_WATT_GAIN_4        0xB9
#define BL0910_REG_WATT_GAIN_5        0xBA
#define BL0910_REG_WATT_GAIN_6        0xBB
#define BL0910_REG_WATT_GAIN_7        0xBC
#define BL0910_REG_WATT_GAIN_8        0xBD
#define BL0910_REG_WATT_GAIN_9        0xBE
#define BL0910_REG_WATT_GAIN_10       0xBF
#define BL0910_REG_WATT_OFFSET_1      0xC0
#define BL0910_REG_WATT_OFFSET_2      0xC1
#define BL0910_REG_WATT_OFFSET_3      0xC2
#define BL0910_REG_WATT_OFFSET_4      0xC3
#define BL0910_REG_WATT_OFFSET_5      0xC4
#define BL0910_REG_WATT_OFFSET_6      0xC5
#define BL0910_REG_WATT_OFFSET_7      0xC6
#define BL0910_REG_WATT_OFFSET_8      0xC7
#define BL0910_REG_WATT_OFFSET_9      0xC8
#define BL0910_REG_WATT_OFFSET_10     0xC9
#define BL0910_REG_VAR_GAIN           0xCA
#define BL0910_REG_VAR_OFFSET         0xCB
#define BL0910_REG_VA_GAIN            0xCC
#define BL0910_REG_VA_OFFSET          0xCD
#define BL0910_REG_CFDIV              0xCE
#define BL0910_REG_OTP_CHECKSUM1      0xD0

/* Команды */
#define BL0910_READ_COMMAND           0x82
#define BL0910_WRITE_COMMAND          0x81

/**
 * Инициализация драйвера
 *
 * @param handle Указатель для структуру
 * @param iface Тип интерфейса взаимодействия
 */
esp_err_t Init_BL0910(bl0910_handle_t* handle, bl0910_iface_t iface);

/**
 * @brief Деинициализация драйвера
 *
 * @param handle Указатель для структуру
 */
esp_err_t DeInit_BL0910(bl0910_handle_t* handle);

/**
 * @brief Мягкий сброс
 *
 * @param handle Указатель для структуру
 */
esp_err_t bl0910_soft_reset(bl0910_handle_t* handle);

/**
 * @brief Запись данных 24-бита в указанный регистр
 *
 * @param handle Указатель для структуру
 * @param reg Адрес регистра
 * @param data Данные 24-бита
 */
esp_err_t bl0910_write_reg(bl0910_handle_t* handle, uint8_t reg, uint32_t data);

/**
 * @brief Чтение данных 24-бита из указанного регистра
 *
 * @param handle Указатель для структуру
 * @param reg Адрес регистра
 * @param data Указатель для хранения считанных данных (24-битный знаковый)
 */
esp_err_t bl0910_read_reg(bl0910_handle_t* handle, uint8_t reg, int32_t* data);

/**
 * @brief Чтение напряжения RMS (канал 11)
 *
 * @param handle Указатель для структуру
 * @param voltage Указатель для хранения напряжения в вольтах
 */
esp_err_t bl0910_get_voltage(bl0910_handle_t* handle, float* voltage);

/**
 * @brief Чтение тока RMS для указанного канала
 *
 * @param handle Указатель для структуру
 * @param channel Номер канала (1-10)
 * @param current Указатель для хранения текущего значения в амперах
 */
esp_err_t bl0910_get_current(bl0910_handle_t* handle, uint8_t channel, float* current);

/**
 * @brief Прочитать активную мощность для конкретного канала
 *
 * @param handle Указатель для структуру
 * @param channel Номер канала (1-10)
 * @param power Указатель для хранения энергии в ваттах
 */
esp_err_t bl0910_get_power(bl0910_handle_t* handle, uint8_t channel, float* power);

/**
 * @brief Прочитайте количество импульсов энергии для конкретного канала
 *
 * @param handle Указатель для структуру
 * @param channel Номер канала (1-10)
 * @param energy Указатель для хранения энергии в кВт·ч
 */
esp_err_t bl0910_get_energy(bl0910_handle_t* handle, uint8_t channel, float* energy);

/**
 * @brief Считывание частоты из регистра PERIOD
 *
 * @param handle Указатель для структуру
 * @param frequency Указатель для хранения частоты в Гц
 */
esp_err_t bl0910_get_frequency(bl0910_handle_t* handle, float* frequency);

/**
 * @brief Измерьте внутреннюю температуру
 *
 * @param handle Указатель для структуру
 * @param temperature Указатель для хранения температуры в градусах Цельсия
 */
esp_err_t bl0910_get_temperature(bl0910_handle_t* handle, float* temperature);

/**
 * @brief Включить защиту от записи для пользователя (необходимо перед записью в некоторые регистры)
 *
 * @param handle Указатель для структуру
 * @param enable true для включения, false для отключения
 */
esp_err_t bl0910_set_write_protect(bl0910_handle_t* handle, bool enable);

/**
 * @brief Установите коэффициент усиления PGA для каналов
 *
 * @param handle Указатель для структуру
 * @param gain1 Значение регистра GAIN1 (24 бита)
 * @param gain2 Значение регистра GAIN2 (20 бита)
 */
esp_err_t bl0910_set_gain(bl0910_handle_t* handle, uint32_t gain1, uint32_t gain2);

/**
 * @brief Установить режим измерения постоянного тока
 *
 * @param handle Указатель для структуру
 */
esp_err_t bl0910_set_dc_mode(bl0910_handle_t* handle);

/**
 * @brief Установить режим измерения переменного тока (default)
 *
 * @param handle Указатель для структуру
 */
esp_err_t bl0910_set_ac_mode(bl0910_handle_t* handle);

/**
 * @brief Установить калибровочные коэффициенты
 *
 * @param handle Указатель для структуру
 * @param ki Коэффициент тока
 * @param kv Коэффициент напряжения
 * @param kp Коэффициент мощности
 * @param ke Коэффициент энергии
 */
void bl0910_set_coefficients(bl0910_handle_t* handle, float ki, float kv, float kp, float ke);

/**
 * @brief Получить калибровочные коэффициенты
 *
 * @param handle Указатель для структуру
 * @param ki Указатель для хранения текущего коэффициента
 * @param kv Указатель для хранения коэффициента напряжения
 * @param kp Указатель для хранения коэффициента мощности
 * @param ke Указатель для хранения коэффициента энергии
 */
void bl0910_get_coefficients(bl0910_handle_t* handle, float* ki, float* kv, float* kp, float* ke);
