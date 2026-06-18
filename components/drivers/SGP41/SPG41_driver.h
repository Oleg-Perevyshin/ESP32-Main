#include <Wire.h>

#define SGP41_DEFAULT_ADDR         0x59
#define SGP41_CMD_MEASURE_RAW      0x2619
#define SGP41_CMD_GET_SERIAL       0x3682
#define SGP41_CMD_SOFT_RESET       0x0006
#define SGP41_GENERAL_CALL_ADDR    0x00
#define SGP41_MEASUREMENT_DELAY_MS 50

// Коды ошибок
#define SGP41_OK                   0
#define SGP41_ERR_I2C              -1
#define SGP41_ERR_CRC              -2
#define SGP41_ERR_ID               -3

/**
 * @brief Вычисление CRC-8 для 16-битного слова (как в библиотеке Sensirion)
 * @param word 16-битное слово для проверки
 * @return CRC-8 значение
 */
static uint8_t sgp41_crc8(uint16_t word) {
  uint8_t crc      = 0xFF;
  uint8_t bytes[2] = {(uint8_t) (word >> 8), (uint8_t) (word & 0xFF)};

  for(uint8_t i = 0; i < 2; i++) {
    crc ^= bytes[i];
    for(uint8_t j = 0; j < 8; j++) {
      if(crc & 0x80) {
        crc = (crc << 1) ^ 0x31;
      } else {
        crc <<= 1;
      }
    }
  }
  return crc;
}

/**
 * @brief Запись команды с опциональными данными (с CRC)
 * @param wire    указатель на объект TwoWire
 * @param addr    адрес устройства I2C
 * @param command 16-битная команда
 * @param data_words массив 16-битных слов данных (может быть NULL)
 * @param num_words количество слов данных
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
static int8_t sgp41_write_cmd(TwoWire* wire, uint8_t addr, uint16_t command, const uint16_t* data_words, uint8_t num_words) {
  wire->beginTransmission(addr);
  wire->write(command >> 8);
  wire->write(command & 0xFF);

  for(uint8_t i = 0; i < num_words; i++) {
    uint16_t word = data_words[i];
    wire->write(word >> 8);
    wire->write(word & 0xFF);
    wire->write(sgp41_crc8(word));
  }

  if(wire->endTransmission() != 0) { return SGP41_ERR_I2C; }
  return SGP41_OK;
}

/**
 * @brief Чтение слов данных с проверкой CRC
 * @param wire    указатель на объект TwoWire
 * @param addr    адрес устройства I2C
 * @param data    буфер для слов данных
 * @param num_words количество слов для чтения
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
static int8_t sgp41_read_words(TwoWire* wire, uint8_t addr, uint16_t* data, uint8_t num_words) {
  uint8_t len = num_words * 3;  // Каждое слово: 2 байта + CRC
  if(wire->requestFrom(addr, len) != len) { return SGP41_ERR_I2C; }

  for(uint8_t i = 0; i < num_words; i++) {
    uint8_t msb   = wire->read();
    uint8_t lsb   = wire->read();
    uint8_t crc   = wire->read();

    uint16_t word = (msb << 8) | lsb;
    if(sgp41_crc8(word) != crc) { return SGP41_ERR_CRC; }
    data[i] = word;
  }
  return SGP41_OK;
}

/**
 * @brief Инициализация датчика SGP41
 * @param wire    указатель на объект TwoWire (обычно &Wire)
 * @param addr    I2C-адрес датчика (обычно 0x59)
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
int8_t sgp41_begin(TwoWire* wire, uint8_t addr) {
  // Soft reset через general call
  // wire->beginTransmission(SGP41_GENERAL_CALL_ADDR);
  // wire->write(SGP41_CMD_SOFT_RESET >> 8);
  // wire->write(SGP41_CMD_SOFT_RESET & 0xFF);
  // wire->endTransmission();
  // delay(20);

  // Проверка серийного номера для верификации устройства
  int8_t ret = sgp41_write_cmd(wire, addr, SGP41_CMD_GET_SERIAL, NULL, 0);
  if(ret != 0) {
    Serial.println("Serial read err");
    return ret;
  }
  delay(1);

  uint16_t serial[3];
  ret = sgp41_read_words(wire, addr, serial, 3);
  if(ret != 0) return ret;

  // Простая проверка: серийный не все 0 или FFFF
  if((serial[0] == 0x0000 && serial[1] == 0x0000 && serial[2] == 0x0000) || (serial[0] == 0xFFFF && serial[1] == 0xFFFF && serial[2] == 0xFFFF)) {
    Serial.println("Serial check err");
    return SGP41_ERR_ID;
  }

  return SGP41_OK;
}

/**
 * @brief Чтение сырых значений VOC и NOx (используйте внешний алгоритм для индексов)
 * @param wire    указатель на объект TwoWire
 * @param addr    I2C-адрес датчика
 * @param voc     указатель на переменную для сырых VOC тиков
 * @param nox     указатель на переменную для сырых NOx тиков
 * @return 0 при успехе, иначе отрицательный код ошибки
 * @note Использует default RH=50% и T=25°C. Для точности передавайте внешние значения RH/T.
 */
int8_t sgp41_read(TwoWire* wire, uint8_t addr, uint16_t* voc, uint16_t* nox) {
  // Default RH=50% -> ticks = 50 * 65535 / 100 = 32768 (0x8000)
  // Default T=25°C -> ticks = (25 + 45) * 65535 / 175 ≈ 26214 (0x6666)
  uint16_t payload[2] = {0x8000, 0x6666};

  int8_t ret          = sgp41_write_cmd(wire, addr, SGP41_CMD_MEASURE_RAW, payload, 2);
  if(ret != 0) return ret;

  delay(SGP41_MEASUREMENT_DELAY_MS);

  uint16_t results[2];
  ret = sgp41_read_words(wire, addr, results, 2);
  if(ret != 0) return ret;

  *voc = results[0];
  *nox = results[1];

  return SGP41_OK;
}