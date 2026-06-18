/* src/stores/WebSocketStore.ts */
import { writable } from 'svelte/store'
import type { IWSPacket } from './Interfaces'
import { connectWebSocket, disconnectWebSocket, sendPacket, setWebSocketCallbacks } from '../lib/Utils/Client_WS'
import { handlerClientGET, handlerClientSET, handlerClientOK, handlerClientER } from '../lib/Utils/Client_WS_Manager'
import { DeviceStore } from './DeviceStore'
/**
 * Реактивное Svelte-хранилище для управления состоянием WebSocket-соединения и связанных данных.
 *
 * Инкапсулирует логику подключения/отключения, обработки входящих пакетов,
 * управления списками чатов/устройств и кэширования сообщений.
 */

/**
 * Состояние WebSocket-хранилища.
 */
interface IWebSocketState {
  /** Флаг активного соединения */
  connected: boolean
  /** Последний полученный пакет с временной меткой */
  lastResponse: IWSPacket | null
}

const initialState: IWebSocketState = {
  connected: false,
  lastResponse: null,
}

const createWebSocketStore = () => {
  const { update, subscribe, set } = writable<IWebSocketState>(initialState)

  /* Настройка callbacks при инициализации store */
  setWebSocketCallbacks({
    onOpen: () => {
      console.log('INFO', 'WS Client Store', 'Соединение установлено')
      update((state) => ({ ...state, connected: true }))
      sendPacket('GET', 'ModCfg', { DevSN: DeviceStore.getApiData()?.DevSN })
    },

    onMessage: (packet) => {
      update((state) => ({ ...state, lastResponse: { ...packet, timestamp: Date.now() } }))
      console.log(packet)

      switch (packet.HEADER) {
        case 'GET':
          handlerClientGET(packet)
          break
        case 'SET':
          handlerClientSET(packet)
          break
        case 'OK!':
          handlerClientOK(packet)
          break
        case 'ER!':
          handlerClientER(packet)
          break
        default:
          console.log('WARN', 'WS Client Store', 'Неизвестный HEADER', { header: packet.HEADER })
      }
    },

    onClose: (code, reason, wasClean) => {
      console.log('INFO', 'WS Client Store', 'Соединение закрыто', { code, reason, wasClean })
      resetState()
    },

    onError: (error) => {
      console.log('ERR', 'WS Client Store', 'Ошибка WebSocket', { error })
    },
  })

  const resetState = () => {
    set(initialState)
  }

  return {
    subscribe,
    update,
    connect: (): void => {
      console.log('INFO', 'WS Client Store', 'Инициализация подключения')
      connectWebSocket()
    },

    disconnect: (): void => {
      disconnectWebSocket()
      resetState()
    },

    sendPacket: (header: string, argument: string, value: object): void => {
      const success = sendPacket(header, argument, value)
      if (!success) console.log('WARN', 'WS Client Store', 'Отправка невозможна, WebSocket не инициализирован')
    },
  }
}

export const WebSocketStore = createWebSocketStore()
