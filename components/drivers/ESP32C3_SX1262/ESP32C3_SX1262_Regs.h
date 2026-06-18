/* components/drivers/ESP32C3_SX1262/ESP32C3_SX1262_Regs.h */
#pragma once
/* Маски режимов из статуса */
#define SX126X_STATUS_MODE_MASK                 0x70
#define SX126X_STATUS_MODE_TX                   0x60
#define SX126X_STATUS_MODE_RX                   0x50
#define SX126X_STATUS_MODE_FS                   0x40
#define SX126X_STATUS_MODE_STDBY_XOSC           0x30
#define SX126X_STATUS_MODE_STDBY_RC             0x20

/* Таймауты */
#define SX126X_WAIT_IDLE_TIMEOUT_MS             5000
#define SX126X_MODE_WAIT_RETRIES                10
#define SX126X_MODE_WAIT_DELAY_MS               10

/* Возвращаемые значения */
#define ERR_NONE                                0
#define ERR_PACKET_TOO_LONG                     1
#define ERR_UNKNOWN                             2
#define ERR_TX_TIMEOUT                          3
#define ERR_RX_TIMEOUT                          4
#define ERR_CRC_MISMATCH                        5
#define ERR_WRONG_MODEM                         6
#define ERR_INVALID_BANDWIDTH                   7
#define ERR_INVALID_SPREADING_FACTOR            8
#define ERR_INVALID_CODING_RATE                 9
#define ERR_INVALID_FREQUENCY_DEVIATION         10
#define ERR_INVALID_BIT_RATE                    11
#define ERR_INVALID_RX_BANDWIDTH                12
#define ERR_INVALID_DATA_SHAPING                13
#define ERR_INVALID_SYNC_WORD                   14
#define ERR_INVALID_OUTPUT_POWER                15
#define ERR_INVALID_MODE                        16
#define ERR_INVALID_TRANCEIVER                  17
#define ERR_INVALID_SETRX_STATE                 18
#define ERR_INVALID_SETTX_STATE                 19
#define ERR_IDLE_TIMEOUT                        20
#define ERR_SPI_TRANSACTION                     21

/* SX126X свойства физического слоя */
#define XTAL_FREQ                               (double) 32000000
#define FREQ_DIV                                (double) pow(2.0, 25.0)
#define FREQ_STEP                               (double) (XTAL_FREQ / FREQ_DIV)

/* SX126X Модель */
#define SX1261_TRANCEIVER                       0x01
#define SX1262_TRANCEIVER                       0x02
#define SX1268_TRANCEIVER                       0x08

/* Команды режимов работы */
#define SX126X_CMD_NOP                          0x00
#define SX126X_CMD_SET_SLEEP                    0x84
#define SX126X_CMD_SET_STANDBY                  0x80
#define SX126X_CMD_SET_FS                       0xC1
#define SX126X_CMD_SET_TX                       0x83
#define SX126X_CMD_SET_RX                       0x82
#define SX126X_CMD_STOP_TIMER_ON_PREAMBLE       0x9F
#define SX126X_CMD_SET_RX_DUTY_CYCLE            0x94
#define SX126X_CMD_SET_CAD                      0xC5
#define SX126X_CMD_SET_TX_CONTINUOUS_WAVE       0xD1
#define SX126X_CMD_SET_TX_INFINITE_PREAMBLE     0xD2
#define SX126X_CMD_SET_REGULATOR_MODE           0x96
#define SX126X_CMD_CALIBRATE                    0x89
#define SX126X_CMD_CALIBRATE_IMAGE              0x98
#define SX126X_CMD_SET_PA_CONFIG                0x95
#define SX126X_CMD_SET_RX_TX_FALLBACK_MODE      0x93

/* Команды доступа к регистрам и буферам */
#define SX126X_CMD_WRITE_REGISTER               0x0D
#define SX126X_CMD_READ_REGISTER                0x1D
#define SX126X_CMD_WRITE_BUFFER                 0x0E
#define SX126X_CMD_READ_BUFFER                  0x1E

/* Управление DIO и IRQ */
#define SX126X_CMD_SET_DIO_IRQ_PARAMS           0x08
#define SX126X_CMD_GET_IRQ_STATUS               0x12
#define SX126X_CMD_CLEAR_IRQ_STATUS             0x02
#define SX126X_CMD_SET_DIO2_AS_RF_SWITCH_CTRL   0x9D
#define SX126X_CMD_SET_DIO3_AS_TCXO_CTRL        0x97

/* Радиочастотные, модуляционные и пакетные команды */
#define SX126X_CMD_SET_RF_FREQUENCY             0x86
#define SX126X_CMD_SET_PACKET_TYPE              0x8A
#define SX126X_CMD_GET_PACKET_TYPE              0x11
#define SX126X_CMD_SET_TX_PARAMS                0x8E
#define SX126X_CMD_SET_MODULATION_PARAMS        0x8B
#define SX126X_CMD_SET_PACKET_PARAMS            0x8C
#define SX126X_CMD_SET_CAD_PARAMS               0x88
#define SX126X_CMD_SET_BUFFER_BASE_ADDRESS      0x8F
#define SX126X_CMD_SET_LORA_SYMB_NUM_TIMEOUT    0xA0

#define SX126X_PA_CONFIG_SX1261                 0x01
#define SX126X_PA_CONFIG_SX1262                 0x00

/* Команды состояния */
#define SX126X_CMD_GET_STATUS                   0xC0
#define SX126X_CMD_GET_RSSI_INST                0x15
#define SX126X_CMD_GET_RX_BUFFER_STATUS         0x13
#define SX126X_CMD_GET_PACKET_STATUS            0x14
#define SX126X_CMD_GET_DEVICE_ERRORS            0x17
#define SX126X_CMD_CLEAR_DEVICE_ERRORS          0x07
#define SX126X_CMD_GET_STATS                    0x10
#define SX126X_CMD_RESET_STATS                  0x00


/* SX126X карта регистрации */
#define SX126X_REG_HOPPING_ENABLE               0x0385
#define SX126X_REG_PACKECT_LENGTH               0x0386
#define SX126X_REG_NB_HOPPING_BLOCKS            0x0387
#define SX126X_REG_NB_SYMBOLS0                  0x0388
#define SX126X_REG_FREQ0                        0x038A
#define SX126X_REG_NB_SYMBOLS15                 0x03E2
#define SX126X_REG_FREQ15                       0x03E4
#define SX126X_REG_DIOX_OUTPUT_ENABLE           0x0580
#define SX126X_REG_DIOX_INPUT_ENABLE            0x0583
#define SX126X_REG_DIOX_PILL_UP_CONTROL         0x0584
#define SX126X_REG_DIOX_PULL_DOWN_CONTROL       0x0585
#define SX126X_REG_WHITENING_INITIAL_MSB        0x06B8
#define SX126X_REG_WHITENING_INITIAL_LSB        0x06B9
#define SX126X_REG_CRC_INITIAL_MSB              0x06BC
#define SX126X_REG_CRC_INITIAL_LSB              0x06BD
#define SX126X_REG_CRC_POLYNOMIAL_MSB           0x06BE
#define SX126X_REG_CRC_POLYNOMIAL_LSB           0x06BF
#define SX126X_REG_SYNC_WORD_0                  0x06C0
#define SX126X_REG_SYNC_WORD_1                  0x06C1
#define SX126X_REG_SYNC_WORD_2                  0x06C2
#define SX126X_REG_SYNC_WORD_3                  0x06C3
#define SX126X_REG_SYNC_WORD_4                  0x06C4
#define SX126X_REG_SYNC_WORD_5                  0x06C5
#define SX126X_REG_SYNC_WORD_6                  0x06C6
#define SX126X_REG_SYNC_WORD_7                  0x06C7
#define SX126X_REG_NODE_ADDRESS                 0x06CD
#define SX126X_REG_BROADCAST_ADDRESS            0x06CE
#define SX126X_REG_IQ_POLARITY_SETUP            0x0736
#define SX126X_REG_LORA_SYNC_WORD_MSB           0x0740
#define SX126X_REG_LORA_SYNC_WORD_LSB           0x0741
#define SX126X_REG_RANDOM_NUMBER_0              0x0819
#define SX126X_REG_RANDOM_NUMBER_1              0x081A
#define SX126X_REG_RANDOM_NUMBER_2              0x081B
#define SX126X_REG_RANDOM_NUMBER_3              0x081C
#define SX126X_REG_TX_MODULETION                0x0889
#define SX126X_REG_RX_GAIN                      0x08AC
#define SX126X_REG_TX_CLAMP_CONFIG              0x08D8
#define SX126X_REG_OCP_CONFIGURATION            0x08E7
#define SX126X_REG_RTC_CONTROL                  0x0902
#define SX126X_REG_XTA_TRIM                     0x0911
#define SX126X_REG_XTB_TRIM                     0x0912
#define SX126X_REG_DIO3_OUTPUT_VOLTAGE_CONTROL  0x0920
#define SX126X_REG_EVENT_MASK                   0x0944


/* SX126X_CMD_SET_SLEEP */
#define SX126X_SLEEP_START_COLD                 0b00000000
#define SX126X_SLEEP_START_WARM                 0b00000100
#define SX126X_SLEEP_RTC_OFF                    0b00000000
#define SX126X_SLEEP_RTC_ON                     0b00000001

/* SX126X_CMD_SET_STANDBY */
#define SX126X_STANDBY_RC                       0x00
#define SX126X_STANDBY_XOSC                     0x01

/* SX126X_CMD_SET_RX */
#define SX126X_RX_TIMEOUT_NONE                  0x000000
#define SX126X_RX_TIMEOUT_INF                   0xFFFFFF

/* SX126X_CMD_STOP_TIMER_ON_PREAMBLE */
#define SX126X_STOP_ON_PREAMBLE_OFF             0x00
#define SX126X_STOP_ON_PREAMBLE_ON              0x01

/* SX126X_CMD_SET_REGULATOR_MODE */
#define SX126X_REGULATOR_LDO                    0x00
#define SX126X_REGULATOR_DC_DC                  0x01

/* SX126X_CMD_CALIBRATE */
#define SX126X_CALIBRATE_IMAGE_OFF              0b00000000
#define SX126X_CALIBRATE_IMAGE_ON               0b01000000
#define SX126X_CALIBRATE_ADC_BULK_P_OFF         0b00000000
#define SX126X_CALIBRATE_ADC_BULK_P_ON          0b00100000
#define SX126X_CALIBRATE_ADC_BULK_N_OFF         0b00000000
#define SX126X_CALIBRATE_ADC_BULK_N_ON          0b00010000
#define SX126X_CALIBRATE_ADC_PULSE_OFF          0b00000000
#define SX126X_CALIBRATE_ADC_PULSE_ON           0b00001000
#define SX126X_CALIBRATE_PLL_OFF                0b00000000
#define SX126X_CALIBRATE_PLL_ON                 0b00000100
#define SX126X_CALIBRATE_RC13M_OFF              0b00000000
#define SX126X_CALIBRATE_RC13M_ON               0b00000010
#define SX126X_CALIBRATE_RC64K_OFF              0b00000000
#define SX126X_CALIBRATE_RC64K_ON               0b00000001

/* SX126X_CMD_CALIBRATE_IMAGE */
#define SX126X_CAL_IMG_430_MHZ_1                0x6B
#define SX126X_CAL_IMG_430_MHZ_2                0x6F
#define SX126X_CAL_IMG_470_MHZ_1                0x75
#define SX126X_CAL_IMG_470_MHZ_2                0x81
#define SX126X_CAL_IMG_779_MHZ_1                0xC1
#define SX126X_CAL_IMG_779_MHZ_2                0xC5
#define SX126X_CAL_IMG_863_MHZ_1                0xD7
#define SX126X_CAL_IMG_863_MHZ_2                0xDB
#define SX126X_CAL_IMG_902_MHZ_1                0xE1
#define SX126X_CAL_IMG_902_MHZ_2                0xE9

/* SX126X_CMD_SET_PA_CONFIG */
#define SX126X_PA_CONFIG_HP_MAX                 0x07
#define SX126X_PA_CONFIG_SX1268                 0x01
#define SX126X_PA_CONFIG_PA_LUT                 0x01

/* SX126X_CMD_SET_RX_TX_FALLBACK_MODE */
#define SX126X_RX_TX_FALLBACK_MODE_FS           0x40
#define SX126X_RX_TX_FALLBACK_MODE_STDBY_XOSC   0x30
#define SX126X_RX_TX_FALLBACK_MODE_STDBY_RC     0x20

/* SX126X_CMD_SET_DIO_IRQ_PARAMS */
#define SX126X_IRQ_NONE                         0b0000000000
#define SX126X_IRQ_TX_DONE                      0b0000000001
#define SX126X_IRQ_RX_DONE                      0b0000000010
#define SX126X_IRQ_PREAMBLE_DETECTED            0b0000000100
#define SX126X_IRQ_SYNC_WORD_VALID              0b0000001000
#define SX126X_IRQ_HEADER_VALID                 0b0000010000
#define SX126X_IRQ_HEADER_ERR                   0b0000100000
#define SX126X_IRQ_CRC_ERR                      0b0001000000
#define SX126X_IRQ_CAD_DONE                     0b0010000000
#define SX126X_IRQ_CAD_DETECTED                 0b0100000000
#define SX126X_IRQ_TIMEOUT                      0b1000000000
#define SX126X_IRQ_ALL                          0b1111111111

/* SX126X_CMD_SET_DIO2_AS_RF_SWITCH_CTRL */
#define SX126X_DIO2_AS_IRQ                      0x00
#define SX126X_DIO2_AS_RF_SWITCH                0x01

/* SX126X_CMD_SET_DIO3_AS_TCXO_CTRL (выходное напряжение для TCXO) */
#define SX126X_DIO3_OUTPUT_1_6                  0x00
#define SX126X_DIO3_OUTPUT_1_7                  0x01
#define SX126X_DIO3_OUTPUT_1_8                  0x02
#define SX126X_DIO3_OUTPUT_2_2                  0x03
#define SX126X_DIO3_OUTPUT_2_4                  0x04
#define SX126X_DIO3_OUTPUT_2_7                  0x05
#define SX126X_DIO3_OUTPUT_3_0                  0x06
#define SX126X_DIO3_OUTPUT_3_3                  0x07

/* Полное время пробуждения радиосистемы с учетом времени стабилизации TCXO (мкс) */
#define RADIO_TCXO_SETUP_TIME                   5000

/* Тип пакета */
#define SX126X_PACKET_TYPE_GFSK                 0x00
#define SX126X_PACKET_TYPE_LORA                 0x01

/* SX126X_CMD_SET_TX_PARAMS (время нарастания) */
#define SX126X_PA_RAMP_10U                      0x00
#define SX126X_PA_RAMP_20U                      0x01
#define SX126X_PA_RAMP_40U                      0x02
#define SX126X_PA_RAMP_80U                      0x03
#define SX126X_PA_RAMP_200U                     0x04
#define SX126X_PA_RAMP_800U                     0x05
#define SX126X_PA_RAMP_1700U                    0x06
#define SX126X_PA_RAMP_3400U                    0x07

/* SX126X_CMD_SET_MODULATION_PARAMS */
#define SX126X_GFSK_FILTER_NONE                 0x00
#define SX126X_GFSK_FILTER_GAUSS_0_3            0x08
#define SX126X_GFSK_FILTER_GAUSS_0_5            0x09
#define SX126X_GFSK_FILTER_GAUSS_0_7            0x0A
#define SX126X_GFSK_FILTER_GAUSS_1              0x0B
#define SX126X_GFSK_RX_BW_4_8                   0x1F
#define SX126X_GFSK_RX_BW_5_8                   0x17
#define SX126X_GFSK_RX_BW_7_3                   0x0F
#define SX126X_GFSK_RX_BW_9_7                   0x1E
#define SX126X_GFSK_RX_BW_11_7                  0x16
#define SX126X_GFSK_RX_BW_14_6                  0x0E
#define SX126X_GFSK_RX_BW_19_5                  0x1D
#define SX126X_GFSK_RX_BW_23_4                  0x15
#define SX126X_GFSK_RX_BW_29_3                  0x0D
#define SX126X_GFSK_RX_BW_39_0                  0x1C
#define SX126X_GFSK_RX_BW_46_9                  0x14
#define SX126X_GFSK_RX_BW_58_6                  0x0C
#define SX126X_GFSK_RX_BW_78_2                  0x1B
#define SX126X_GFSK_RX_BW_93_8                  0x13
#define SX126X_GFSK_RX_BW_117_3                 0x0B
#define SX126X_GFSK_RX_BW_156_2                 0x1A
#define SX126X_GFSK_RX_BW_187_2                 0x12
#define SX126X_GFSK_RX_BW_234_3                 0x0A
#define SX126X_GFSK_RX_BW_312_0                 0x19
#define SX126X_GFSK_RX_BW_373_6                 0x11
#define SX126X_GFSK_RX_BW_467_0                 0x09
#define SX126X_LORA_BW_7_8                      0x00
#define SX126X_LORA_BW_10_4                     0x08
#define SX126X_LORA_BW_15_6                     0x01
#define SX126X_LORA_BW_20_8                     0x09
#define SX126X_LORA_BW_31_25                    0x02
#define SX126X_LORA_BW_41_7                     0x0A
#define SX126X_LORA_BW_62_5                     0x03
#define SX126X_LORA_BW_125_0                    0x04
#define SX126X_LORA_BW_250_0                    0x05
#define SX126X_LORA_BW_500_0                    0x06
#define SX126X_LORA_CR_4_5                      0x01
#define SX126X_LORA_CR_4_6                      0x02
#define SX126X_LORA_CR_4_7                      0x03
#define SX126X_LORA_CR_4_8                      0x04
#define SX126X_LORA_LOW_DATA_RATE_OPTIMIZE_OFF  0x00
#define SX126X_LORA_LOW_DATA_RATE_OPTIMIZE_ON   0x01

/* SX126X_CMD_SET_PACKET_PARAMS */
#define SX126X_GFSK_PREAMBLE_DETECT_OFF         0x00
#define SX126X_GFSK_PREAMBLE_DETECT_8           0x04
#define SX126X_GFSK_PREAMBLE_DETECT_16          0x05
#define SX126X_GFSK_PREAMBLE_DETECT_24          0x06
#define SX126X_GFSK_PREAMBLE_DETECT_32          0x07
#define SX126X_GFSK_ADDRESS_FILT_OFF            0x00
#define SX126X_GFSK_ADDRESS_FILT_NODE           0x01
#define SX126X_GFSK_ADDRESS_FILT_NODE_BROADCAST 0x02
#define SX126X_GFSK_PACKET_FIXED                0x00
#define SX126X_GFSK_PACKET_VARIABLE             0x01
#define SX126X_GFSK_CRC_OFF                     0x01
#define SX126X_GFSK_CRC_1_BYTE                  0x00
#define SX126X_GFSK_CRC_2_BYTE                  0x02
#define SX126X_GFSK_CRC_1_BYTE_INV              0x04
#define SX126X_GFSK_CRC_2_BYTE_INV              0x06
#define SX126X_GFSK_WHITENING_OFF               0x00
#define SX126X_GFSK_WHITENING_ON                0x01
#define SX126X_LORA_HEADER_EXPLICIT             0x00
#define SX126X_LORA_HEADER_IMPLICIT             0x01
#define SX126X_LORA_CRC_OFF                     0x00
#define SX126X_LORA_CRC_ON                      0x01
#define SX126X_LORA_IQ_STANDARD                 0x00
#define SX126X_LORA_IQ_INVERTED                 0x01

/* SX126X_CMD_SET_CAD_PARAMS */
#define SX126X_CAD_ON_1_SYMB                    0x00
#define SX126X_CAD_ON_2_SYMB                    0x01
#define SX126X_CAD_ON_4_SYMB                    0x02
#define SX126X_CAD_ON_8_SYMB                    0x03
#define SX126X_CAD_ON_16_SYMB                   0x04
#define SX126X_CAD_GOTO_STDBY                   0x00
#define SX126X_CAD_GOTO_RX                      0x01

/* SX126X_CMD_GET_STATUS */
#define SX126X_STATUS_DATA_AVAILABLE            0b00000100
#define SX126X_STATUS_CMD_TIMEOUT               0b00000110
#define SX126X_STATUS_CMD_INVALID               0b00001000
#define SX126X_STATUS_CMD_FAILED                0b00001010
#define SX126X_STATUS_TX_DONE                   0b00001100
#define SX126X_STATUS_SPI_FAILED                0b11111111

/* SX126X_CMD_GET_PACKET_STATUS */
#define SX126X_GFSK_RX_STATUS_PREAMBLE_ERR      0b10000000
#define SX126X_GFSK_RX_STATUS_SYNC_ERR          0b01000000
#define SX126X_GFSK_RX_STATUS_ADRS_ERR          0b00100000
#define SX126X_GFSK_RX_STATUS_CRC_ERR           0b00010000
#define SX126X_GFSK_RX_STATUS_LENGTH_ERR        0b00001000
#define SX126X_GFSK_RX_STATUS_ABORT_ERR         0b00000100
#define SX126X_GFSK_RX_STATUS_PACKET_RECEIVED   0b00000010
#define SX126X_GFSK_RX_STATUS_PACKET_SENT       0b00000001

/* SX126X_CMD_GET_DEVICE_ERRORS */
#define SX126X_PA_RAMP_ERR                      0b100000000
#define SX126X_PLL_LOCK_ERR                     0b001000000
#define SX126X_XOSC_START_ERR                   0b000100000
#define SX126X_IMG_CALIB_ERR                    0b000010000
#define SX126X_ADC_CALIB_ERR                    0b000001000
#define SX126X_PLL_CALIB_ERR                    0b000000100
#define SX126X_RC13M_CALIB_ERR                  0b000000010
#define SX126X_RC64K_CALIB_ERR                  0b000000001


/* SX126X переменные регистра SPI */
#define SX126X_SYNC_WORD_PUBLIC                 0x3444
#define SX126X_SYNC_WORD_PRIVATE                0x1424

#define SX126x_TXMODE_ASYNC                     0x01
#define SX126x_TXMODE_SYNC                      0x02
#define SX126x_TXMODE_BACK2RX                   0x04
