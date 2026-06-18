/* src/lib/client/Client_WS_Manager.ts */
import type { IReqDeviceData, IWSPacket } from '../../stores/Interfaces'

/* ************************************************************************* */
/* Обработка пакетов с заголовком GET */
export const handlerClientGET = (packet: IWSPacket) => {
  console.log('INFO', 'WS Client', 'Обработка пакета с заголовком GET')

  switch (packet.ARGUMENT) {
    default:
      break
  }
}

/* ************************************************************************* */
/* Обработка пакетов с заголовком SET */
export const handlerClientSET = (packet: IWSPacket) => {
  console.log('INFO', 'WS Client', 'Обработка пакета с заголовком SET')

  switch (packet.ARGUMENT) {
    default:
      break
  }
}

/* ************************************************************************* */
/* Обработка пакетов с заголовком OK! */
export const handlerClientOK = (packet: IWSPacket) => {
  console.log('INFO', 'WS Client', 'Обработка пакета с заголовком OK')

  switch (packet.ARGUMENT) {
    /* Пользователь покинул группу */
    case 'LeaveGroup': {
      const { ClientID, DevSN } = packet.VALUE as IReqDeviceData
      if (!ClientID || !DevSN) {
        console.log('WARN', 'WS Client', `handlerServerOK LeaveGroup, Отсутствует ClientID: ${ClientID} или DevSN: ${DevSN}`)
        break
      }
      break
    }

    case 'UploadComplete': {
      if ('DevSN' in packet.VALUE) console.log('Загрузка файла прошла успешно')
      else console.log('WARN', 'WS Client', `Обработчик OK! UploadComplete: Отсутствует DevSN`)

      break
    }

    default:
      break
  }
}

/* ************************************************************************* */
/* Обработка пакетов с заголовком ER! */
export const handlerClientER = (packet: IWSPacket) => {
  console.log('INFO', 'WS Client', 'Обработка пакета с заголовком ER!')
  switch (packet.ARGUMENT) {
    case 'WebSocket': {
      if (packet.VALUE && 'Message' in packet.VALUE) {
        const message = packet.VALUE.Message
        if (typeof message === 'string' && message.trim() !== '') console.log('WARN', 'WS Client', 'handlerServerER, Ошибка WebSocket', packet.VALUE)
      }
      break
    }

    case 'UploadStart':
    case 'UploadProcess':
    case 'UploadComplete': {
      if ('DevSN' in packet.VALUE) console.log('Ошибка загрузки файла:', packet.ARGUMENT)
      else console.log('WARN', 'WS Client', `Обработчик ER! ${packet.ARGUMENT}: Отсутствует DevSN`)
      break
    }

    default:
      break
  }
}
