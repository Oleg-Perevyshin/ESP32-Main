#include <Wire.h>

#include "Arduino.h"

#define SCD41_CMD_START_PERIODIC   0x21B1
#define SCD41_CMD_READ_MEAS        0xEC05
#define SCD41_CMD_STOP_PERIODIC    0x3F86
#define SCD41_CMD_GET_READY        0xE4B8
#define SCD41_CMD_GET_SERIAL       0x3682
#define SCD41_MEASUREMENT_DELAY_MS 5000  // For high-power mode (5s interval)

// Коды ошибок
#define SCD41_OK                   0
#define SCD41_ERR_I2C              -1
#define SCD41_ERR_CRC              -2
#define SCD41_ERR_ID               -3
#define SCD41_ERR_NOT_READY        -4

/**
 * @brief Вычисление CRC-8 (как в даташите Sensirion)
 * @param data Указатель на 2 байта данных
 * @return CRC-8 значение
 */
static uint8_t scd41_crc8(const uint8_t* data) {
  uint8_t crc = 0xFF;
  for(uint8_t i = 0; i < 2; i++) {
    crc ^= data[i];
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
 * @brief Запись команды (без параметров для простоты)
 * @param wire    указатель на объект TwoWire
 * @param addr    адрес устройства I2C
 * @param command 16-битная команда
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
static int8_t scd41_write_cmd(TwoWire* wire, uint8_t addr, uint16_t command) {
  wire->beginTransmission(addr);
  wire->write(command >> 8);
  wire->write(command & 0xFF);

  uint8_t err = wire->endTransmission(true);
  if(err != 0) {
    Serial.print("I2C write error code: ");
    Serial.println(err);  // 2 = NACK on addr, 3 = NACK on data, 4 = other
    return SCD41_ERR_I2C;
  }
  return SCD41_OK;
}

/**
 * @brief Чтение слов данных с проверкой CRC
 * @param wire    указатель на объект TwoWire
 * @param addr    адрес устройства I2C
 * @param data    буфер для слов данных
 * @param num_words количество слов для чтения
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
static int8_t scd41_read_words(TwoWire* wire, uint8_t addr, uint16_t* data, uint8_t num_words) {
  uint8_t len = num_words * 3;  // Каждое слово: 2 байта + CRC
  if(wire->requestFrom(addr, len) != len) { return SCD41_ERR_I2C; }

  for(uint8_t i = 0; i < num_words; i++) {
    uint8_t bytes[2];
    bytes[0]    = wire->read();  // MSB
    bytes[1]    = wire->read();  // LSB
    uint8_t crc = wire->read();

    if(scd41_crc8(bytes) != crc) { return SCD41_ERR_CRC; }
    data[i] = (bytes[0] << 8) | bytes[1];
  }
  return SCD41_OK;
}

/**
 * @brief Инициализация датчика SCD41
 * @param wire    указатель на объект TwoWire (обычно &Wire)
 * @param addr    I2C-адрес датчика (обычно 0x62)
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
int8_t scd41_begin(TwoWire* wire, uint8_t addr) {
  delay(1000);  // Время после включения питания

  // // Проверка серийного номера
  // int8_t ret = scd41_write_cmd(wire, addr, SCD41_CMD_GET_SERIAL);
  // if (ret != 0)
  // {
  //     Serial.print("SCD41_CMD_GET_SERIAL err ");
  //     Serial.println(ret);
  //     return ret;
  // }
  // delay(1);

  // uint16_t serial[3];
  // ret = scd41_read_words(wire, addr, serial, 3);
  // if (ret != 0)
  // {
  //     Serial.print("read serial err ");
  //     Serial.println(ret);
  //     return ret;
  // }

  // // Простая проверка: серийный не весь 0 или FFFF
  // if ((serial[0] == 0x0000 && serial[1] == 0x0000 && serial[2] == 0x0000) ||
  //     (serial[0] == 0xFFFF && serial[1] == 0xFFFF && serial[2] == 0xFFFF)) {
  //     Serial.print("serial incorrect ");
  //     return SCD41_ERR_ID;
  // }

  // Запуск периодических измерений (высокоточный режим)
  int ret = scd41_write_cmd(wire, addr, SCD41_CMD_START_PERIODIC);
  if(ret != 0) {
    Serial.print("start periodic err ");
    Serial.println(ret);
    return ret;
  }
  delay(500);

  return SCD41_OK;
}

/**
 * @brief Чтение значений CO2, температуры и влажности
 * @param wire        указатель на объект TwoWire
 * @param addr        I2C-адрес датчика
 * @param co2         указатель на переменную для CO2 в ppm
 * @param temp        указатель на переменную для температуры в °C
 * @param rh          указатель на переменную для влажности в %
 * @return 0 при успехе, иначе отрицательный код ошибки
 */
int8_t scd41_read(TwoWire* wire, uint8_t addr, uint16_t* co2, float* temp, float* rh) {
  // Проверка готовности данных
  int8_t ret = scd41_write_cmd(wire, addr, SCD41_CMD_GET_READY);
  if(ret != 0) return ret;
  delay(1);

  uint16_t ready[1];
  ret = scd41_read_words(wire, addr, ready, 1);
  if(ret != 0) return ret;
  if((ready[0] & 0x07FF) == 0) {  // Последние 11 бит = 0 → не готово
    return SCD41_ERR_NOT_READY;
  }

  // Чтение измерений
  ret = scd41_write_cmd(wire, addr, SCD41_CMD_READ_MEAS);
  if(ret != 0) return ret;
  delay(1);

  uint16_t results[3];
  ret = scd41_read_words(wire, addr, results, 3);
  if(ret != 0) return ret;

  *co2  = results[0];
  *temp = -45.0f + 175.0f * (float) results[1] / 65536.0f;
  *rh   = 100.0f * (float) results[2] / 65536.0f;

  return SCD41_OK;
}