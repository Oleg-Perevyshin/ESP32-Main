// src/ws.ts
import { t } from './lib/locales/i18n'
import { LoaderStore, WebSocketStore, updateMessage } from './stores'
import type { IWSInputPackDecode } from './stores/Interfaces'

const protocol = window.location.protocol === 'https:' ? 'wss://' : 'ws://'
const wsUrl = `${protocol}${location.hostname}/ws`
// const wsUrl = `${protocol}192.168.83.50/ws`
// const wsUrl = `${protocol}192.168.83.51/ws`

let currentLanguage: string = 'ru'
let ws: WebSocket
let reconnectCount = 0

/* Получение языка интерфейса */
if (typeof window !== 'undefined' && localStorage.getItem('AppLanguage')) {
  currentLanguage = localStorage.getItem('AppLanguage') ?? 'ru'
}

/* Запуск WebSocket */
export const WebSocketConnect = (): Promise<void> => {
  return new Promise((resolve, reject) => {
    try {
      LoaderStore.set(true)
      ws = new WebSocket(wsUrl)

      ws.onopen = () => {
        LoaderStore.set(false)
        updateMessage(t('ws.open', currentLanguage))
        sendWSPacket('GET', 'ModuleConfig', {})
        sendWSPacket('GET', 'ConnectionInfo', {})
        reconnectCount = 0
        resolve()
      }

      ws.onmessage = async (event: MessageEvent): Promise<void> => {
        const receivedData = event.data
        if (!(receivedData instanceof Blob)) {
          system_console.error('Ошибка WebSocket Message: Неверный формат данных')
          return
        }

        const reader = new FileReader()
        reader.onload = (loadEvent) => {
          const target = loadEvent.target
          if (!target || !target.result) {
            return system_console.error('Ошибка WebSocket Message: target или result - null')
          }

          const uint8Array = new Uint8Array(target.result as ArrayBuffer)
          const decryptedPacket = DecryptWebSocketPacket(uint8Array) as IWSInputPackDecode
          if (!decryptedPacket) {
            return system_console.log('Ошибка WebSocket Message: Расшифровка пакета не удалась')
          }

          WebSocketStore.set(decryptedPacket)
          system_console.log('↓', decryptedPacket)
        }
        reader.readAsArrayBuffer(receivedData)
      }

      ws.onclose = () => {
        /* Реализация переподключений */
        system_console.log('WebSocket Closed')
        reconnectCount++
        updateMessage(t('ws.reconnect', currentLanguage))

        /* Первые 10 раз через 5 секунд, потом через каждую минуту */
        const reconnectDelay = reconnectCount < 10 ? 5000 : 60000
        setTimeout(WebSocketConnect, reconnectDelay)
      }
    } catch (error) {
      system_console.error('WebSocket Connection Error:', error)
      LoaderStore.set(false)
      reject(error)
    }
  })
}

/* Отправка зашифрованного пакета */
export const sendWSPacket = async (header: string, argument: string, value: object) => {
  try {
    const wsPackage = EncryptWebSocketPacket(header, argument, value)
    if (!wsPackage) {
      throw new Error('sendWSPacket: Не удалось зашифровать пакет')
    }
    if (ws.readyState === WebSocket.OPEN) {
      ws.send(wsPackage)
      system_console.log('↑', DecryptWebSocketPacket(wsPackage))
    } else {
      throw new Error('sendWSPacket: WebSocket закрыт')
    }
  } catch (error) {
    system_console.error('sendWSPacket: Ошибка при отправке пакета:', error)
  }
}

/* Функция шифрования пакета */
export const EncryptWebSocketPacket = (header: string, argument: string, value: object): Uint8Array | null => {
  if (!header || !argument || typeof value !== 'object' || value === null) {
    system_console.log(`EncryptWebSocketPacket: Неверные входные данные для формирования шифрованного пакета`)
    return null
  }

  /* Сформируем валидный JSON */
  const packetObject = {
    HEADER: header,
    ARGUMENT: argument,
    VALUE: value,
  }
  const JsonPacketAsString = JSON.stringify(packetObject)

  /* Преобразуем JSON в байты */
  const encoder = new TextEncoder()
  const dataBytes = encoder.encode(JsonPacketAsString)

  /* Вычисляем CRC16 байтового представления JSON пакета */
  const crcValue = crc16ModBus(dataBytes)

  /* Шифруем данные используюя CRC16 как ключ */
  const encryptedData = cryptData(dataBytes, crcValue)

  /* Формируем итоговый пакет с CRC */
  const finalPacket = new Uint8Array(1 + encryptedData.length + 1)
  finalPacket[0] = (crcValue >> 8) & 0xff
  finalPacket.set(encryptedData, 1)
  finalPacket[encryptedData.length + 1] = crcValue & 0xff
  return finalPacket
}

/* Функция расшифровки пакета */
export const DecryptWebSocketPacket = (encryptedPacket: Uint8Array): object | null => {
  /* Проверяем, что пакет имеет достаточную длину */
  if (encryptedPacket.length < 3) {
    return system_console.error('DecryptWebSocketPacket: Пакет слишком короткий'), null
  }

  /* Извлекаем контрольную сумму и полезные данные из пакета */
  const receivedCrc = (encryptedPacket[0] << 8) | encryptedPacket[encryptedPacket.length - 1]
  const receivedEncryptedData = encryptedPacket.slice(1, encryptedPacket.length - 1)

  /* Расшифровка данных */
  const decryptedData = cryptData(receivedEncryptedData, receivedCrc)
  const calcCrcValue = crc16ModBus(decryptedData)

  if (calcCrcValue !== receivedCrc) {
    return (
      system_console.error(
        `DecryptWebSocketPacket: Неверная контрольная сумма ${receivedCrc.toString(16).toUpperCase().padStart(4, '0')} / ${calcCrcValue.toString(16).toUpperCase().padStart(4, '0')}`,
      ),
      null
    )
  }

  /* Получение исходного JSON пакета */
  const decoder = new TextDecoder()
  const jsonString = decoder.decode(decryptedData)

  try {
    return JSON.parse(jsonString)
  } catch (error) {
    return system_console.error(`DecryptWebSocketPacket: Ошибки расшифровки пакета ${error}`), null
  }
}

/* ********************************************************************************************* */
/* Локальная функция расчета контрольной суммы CRC-16/Modbus */
const crc16ModBus = (data: Uint8Array): number => {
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

/* Локальная функция шифрования данных */
const cryptData = (inputData: Uint8Array, key: number): Uint8Array => {
  const keyBytes = new Uint8Array([key & 0xff, (key >> 8) & 0xff])
  const outputData = new Uint8Array(inputData.length)
  for (let i = 0; i < inputData.length; i++) {
    outputData[i] = inputData[i] ^ keyBytes[i % keyBytes.length]
  }
  return outputData
}
