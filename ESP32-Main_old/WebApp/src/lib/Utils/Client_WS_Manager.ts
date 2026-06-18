/* src/lib/client/Client_WS_Manager.ts */
import { WebSocketStore } from '../../stores/WebSocketStore'
import type { IDevMessage, IDevMessageList, IReqDeviceData, IWSPacket } from '../../stores/Interfaces'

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

    /* Получен массив сообщений из группы */
    case 'DeviceMessages': {
      const { DevSN, DeviceMessages } = packet.VALUE as IDevMessageList
      if (!DevSN || !DeviceMessages || !Array.isArray(DeviceMessages)) {
        console.log('WARN', 'WS Client', `handlerServerOK DeviceMessages, Отсутствует ChatID: ${DevSN} или DeviceMessages: ${DeviceMessages}`)
        break
      }
      DeviceMessages.forEach((message: IDevMessage) => WebSocketStore.manageMessagesInGroup(DevSN, message, 'add', '', false))
      break
    }

    /* Получен список модулей от изделия */
    case 'ModuleList': {
      const { Payload } = packet.VALUE as IReqDeviceData
      if (!Payload) {
        console.log('WARN', 'WS Client', `handlerServerOK ModuleList, Отсутствует Payload: ${Payload}`)
        break
      }
      /* Обновляем состояние с модулями */
      WebSocketStore.update((state) => ({ ...state, moduleList: Payload as object[] }))
      break
    }

    /* Получены настройки модуля */
    case 'JoinDevice':
    case 'Data': {
      const { DevSN, Title, Message } = packet.VALUE as IReqDeviceData
      if (!DevSN) {
        console.log('WARN', 'WS Client', `Обработчик OK! Data: Неверный набор данных DevSN: ${DevSN}`)
        break
      }
      /* Обновляем состояние с модулями */
      WebSocketStore.update((state) => ({ ...state, status: Message || Title ? { DevSN, Title, Message } : state.status }))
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

    case 'Data': {
      const { DevSN, Title, Message } = packet.VALUE as IReqDeviceData
      if (!DevSN) {
        console.log('WARN', 'WS Client', `Обработчик ER! Data: Неверный набор данных DevSN: ${DevSN}`)
        break
      }
      WebSocketStore.update((state) => ({ ...state, status: Message || Title ? { DevSN, Title, Message } : state.status }))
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
