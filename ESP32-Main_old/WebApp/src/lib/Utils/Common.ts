/**
 * Функция формирования зашифрованного WebSocket-пакета
 * @param header - заголовок пакета
 * @param argument - аргумент
 * @param value - данные
 * @returns Uint8Array | null
 */
export const EncryptWebSocketPacket = (header: string, argument: string, value: object): Uint8Array | null => {
  if (!header || !argument || typeof value !== 'object') {
    console.log('WARN', 'CommonUtils', 'EncryptWebSocketPacket: недопустимые входные данные', { header, argument, value })
    return null
  }

  try {
    const JsonPacketAsString = JSON.stringify({ HEADER: header, ARGUMENT: argument, VALUE: value })
    const encoder = new TextEncoder()
    const dataBytes = encoder.encode(JsonPacketAsString)

    /* Вычисляем CRC16 байтового представления JSON пакета */
    const crcValue = crc16ModBus(dataBytes)
    /* Шифруем данные (ключ - CRC16 исходного массива Байт) */
    const encryptedData = cryptData(dataBytes, crcValue)

    /* Формируем итоговый пакет с CRC */
    const finalPacket = new Uint8Array(1 + encryptedData.length + 1)
    finalPacket[0] = (crcValue >> 8) & 0xff
    finalPacket.set(encryptedData, 1)
    finalPacket[encryptedData.length + 1] = crcValue & 0xff

    console.log('INFO', 'CommonUtils', 'EncryptWebSocketPacket: пакет успешно сформирован', {
      header,
      argument,
      dataLength: dataBytes.length,
      crc: crcValue,
    })
    return finalPacket
  } catch (error) {
    console.log('ERR', 'CommonUtils', 'EncryptWebSocketPacket: ошибка шифрования', { header, argument, error })
    return null
  }
}

/**
 * Функция расшифровки полученного массива байт (зашифрованного)
 * Получаем зашифрованный массив байт
 * Извлекаем из него ключ шифрования и полезные данные
 * Прогоняем данные через дешифратор с использованием ключа шифрования
 * Вычисляем контрольную сумму расшифрованного массива байт и сравниваем с ключпм шифрования
 * Если все хорошо, преобразуем массив байт в строку
 * Затем в объект JSON с проверкой
 *
 * @param encryptedPacket - входящий пакет
 * @returns - object | null
 */
export const DecryptWebSocketPacket = (encryptedPacket: Uint8Array): object | null => {
  if (encryptedPacket.length < 2) {
    console.log('WARN', 'CommonUtils', 'DecryptWebSocketPacket: пакет слишком короткий', { length: encryptedPacket.length })
    return null
  }

  try {
    /* Извлекаем контрольную сумму и полезные данные из пакета */
    const receivedCrc = (encryptedPacket[0] << 8) | encryptedPacket[encryptedPacket.length - 1]
    const receivedEncryptedData = encryptedPacket.slice(1, -1)
    /* Расшифровка данных */
    const decryptedData = cryptData(receivedEncryptedData, receivedCrc)
    const calcCrcValue = crc16ModBus(decryptedData)

    if (calcCrcValue !== receivedCrc) {
      console.log('WARN', 'CommonUtils', 'DecryptWebSocketPacket: несоответствие CRC16', { received: receivedCrc, calculated: calcCrcValue })
      return null
    }

    /* Получение исходного JSON пакета */
    const decoder = new TextDecoder()
    const jsonString = decoder.decode(decryptedData)

    const parsed = JSON.parse(jsonString)
    console.log('INFO', 'CommonUtils', 'DecryptWebSocketPacket: пакет успешно расшифрован', {
      HEADER: parsed?.HEADER,
      ARGUMENT: parsed?.ARGUMENT,
      dataLength: decryptedData.length,
    })
    return parsed
  } catch (error) {
    console.log('ERR', 'CommonUtils', 'DecryptWebSocketPacket: ошибка расшифровки', { error, packetLength: encryptedPacket.length })
    return null
  }
}

/* ********************************************************************************************* */
/* Рассчитываем контрольную сумму CRC-16/Modbus */
export const crc16ModBus = (data: Uint8Array): number => {
  let crc = 0xffff
  for (let i = 0; i < data.length; i++) {
    crc ^= data[i]
    for (let j = 0; j < 8; j++) {
      const lsb = crc & 0x0001
      crc >>= 1
      if (lsb) {
        crc ^= 0xa001
      }
    }
  }
  return crc
}

/* Функция шифрования данных */
export const cryptData = (inputData: Uint8Array, key: number): Uint8Array => {
  const keyBytes = new Uint8Array([key & 0xff, (key >> 8) & 0xff])
  const outputData = new Uint8Array(inputData.length)
  for (let i = 0; i < inputData.length; i++) {
    outputData[i] = inputData[i] ^ keyBytes[i % keyBytes.length]
  }
  return outputData
}

/* Рассчитываем контрольную сумму CRC-32 */
export function crc32(data: Uint8Array | Buffer): number {
  const crc32Table = new Uint32Array(256)
  for (let i = 0; i < 256; i++) {
    let crc = i
    for (let j = 0; j < 8; j++) {
      if (crc & 1) crc = (crc >>> 1) ^ 0xedb88320
      else crc >>>= 1
    }
    crc32Table[i] = crc
  }
  let crc = 0xffffffff
  for (let i = 0; i < data.length; i++) {
    crc = (crc >>> 8) ^ crc32Table[(crc ^ data[i]) & 0xff]
  }
  return (crc ^ 0xffffffff) >>> 0
}

/* Преобразование массива байт в строку base64 */
export function uint8ArrayToBase64(data: Uint8Array): string {
  let binary = ''
  const len = data.length
  for (let i = 0; i < len; i++) {
    binary += String.fromCharCode(data[i])
  }
  return btoa(binary)
}
