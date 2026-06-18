#include <Wire.h>

#define BMP580_DEFAULT_I2C_ADDR 0x47
#define BMP580_CHIP_ID          0x50

#define BMP5_REG_CMD            0x7E
#define BMP5_REG_ID             0x01
#define BMP5XX_REG_TEMP_DATA    0x1D  // xlsb
#define BMP5XX_REG_PRESS_DATA   0x20  // xlsb
#define BMP5XX_REG_OSR_CONFIG   0x36
#define BMP5XX_REG_ODR_CONFIG   0x37
#define BMP5XX_REG_DSP_IIR      0x31
#define BMP5XX_REG_DSP_CONFIG   0x30

#define BMP5_SOFT_RESET_CMD     0xB6

// Коды ошибок
#define BMP580_OK               0
#define BMP580_ERR_I2C          -1
#define BMP580_ERR_ID           -2
#define BMP580_ERR_CONFIG       -3


/**
 * @brief Запись одного байта в регистр
 * @param wire    указатель на объект TwoWire
 * @param addr    адрес устройства I2C
 * @param reg     номер регистра
 * @param value   записываемое значение
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
static int8_t bmp580_write_reg(TwoWire* wire, uint8_t addr, uint8_t reg, uint8_t value) {
  wire->beginTransmission(addr);
  wire->write(reg);
  wire->write(value);

  if(wire->endTransmission() != 0) { return BMP580_ERR_I2C; }
  return BMP580_OK;
}


/**
 * @brief Чтение нескольких байт начиная с указанного регистра
 * @param wire    указатель на объект TwoWire
 * @param addr    адрес устройства I2C
 * @param reg     начальный регистр
 * @param buffer  куда сохранять прочитанные данные
 * @param len     сколько байт читать
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
static int8_t bmp580_read_regs(TwoWire* wire, uint8_t addr, uint8_t reg, uint8_t* buffer, uint8_t len) {
  wire->beginTransmission(addr);
  wire->write(reg);
  if(wire->endTransmission(false) != 0) { return BMP580_ERR_I2C; }

  if(wire->requestFrom(addr, len) != len) { return BMP580_ERR_I2C; }

  for(uint8_t i = 0; i < len; i++) { buffer[i] = wire->read(); }
  return BMP580_OK;
}


/**
 * @brief Инициализация датчика BMP580/BMP581
 * @param wire    указатель на объект TwoWire (обычно &Wire)
 * @param addr    I2C-адрес датчика (обычно 0x47)
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
int8_t bmp580_begin(TwoWire* wire, uint8_t addr) {
  uint8_t chip_id;
  int8_t  ret;

  // Сброс
  ret = bmp580_write_reg(wire, addr, BMP5_REG_CMD, BMP5_SOFT_RESET_CMD);
  if(ret != 0) return ret;
  delay(5);

  // Проверка ID чипа
  ret = bmp580_read_regs(wire, addr, BMP5_REG_ID, &chip_id, 1);
  if(ret != 0) return ret;
  if(chip_id != BMP580_CHIP_ID) { return BMP580_ERR_ID; }

  // OSR: давление 16×, температура 2×, press_en = 1
  uint8_t osr = (1 << 6) | (4 << 3) | 1;  // 4 = 16x oversampling, 1 = 2x
  ret         = bmp580_write_reg(wire, addr, BMP5XX_REG_OSR_CONFIG, osr);
  if(ret != 0) return ret;

  // ODR 50 Гц + нормальный режим + deep standby disable
  uint8_t odr = (1 << 7) | (0x0F << 2) | 0x01;  // 0x0F = 50Hz
  ret         = bmp580_write_reg(wire, addr, BMP5XX_REG_ODR_CONFIG, odr);
  if(ret != 0) return ret;

  // IIR фильтр = 1 для обоих каналов
  uint8_t iir = (1 << 3) | 1;
  ret         = bmp580_write_reg(wire, addr, BMP5XX_REG_DSP_IIR, iir);
  if(ret != 0) return ret;

  // После IIR-фильтра + принудительный сброс IIR при форсированном режиме
  uint8_t dsp = (1 << 6) | (1 << 4) | (1 << 5) | (1 << 3) | (1 << 2);
  ret         = bmp580_write_reg(wire, addr, BMP5XX_REG_DSP_CONFIG, dsp);
  if(ret != 0) return ret;

  delay(50);  // время на стабилизацию

  return BMP580_OK;
}


/**
 * @brief Чтение температуры и давления
 * @param wire        указатель на объект TwoWire
 * @param addr        I2C-адрес датчика
 * @param temperature указатель на переменную для температуры (°C)
 * @param pressure    указатель на переменную для давления (hPa)
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
int8_t bmp580_read(TwoWire* wire, uint8_t addr, float* temperature, float* pressure) {
  uint8_t buffer[6];
  int8_t  ret;

  ret = bmp580_read_regs(wire, addr, BMP5XX_REG_TEMP_DATA, buffer, 6);
  if(ret != 0) return ret;

  // Температура: 24 бита, знаковое, LSB = 1/65536 °C
  int32_t raw_temp   = ((int32_t) buffer[2] << 16) | ((int32_t) buffer[1] << 8) | buffer[0];
  *temperature       = (float) raw_temp / 65536.0f;

  // Давление: 24 бита беззнаковое, LSB ≈ 1/6400 Па → /100 для hPa
  uint32_t raw_press = ((uint32_t) buffer[5] << 16) | ((uint32_t) buffer[4] << 8) | buffer[3];
  *pressure          = (float) raw_press / 6400.0f;

  return BMP580_OK;
}