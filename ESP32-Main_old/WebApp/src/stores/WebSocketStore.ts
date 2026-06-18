/* src/stores/WebSocketStore.ts */
import { writable } from 'svelte/store'
import type { IWSPacket, IDevice, IDevMessage, IWebSocketStatus } from './Interfaces'
import { connectWebSocket, disconnectWebSocket, sendPacket, setWebSocketCallbacks } from '../lib/Utils/Client_WS'
import { handlerClientGET, handlerClientSET, handlerClientOK, handlerClientER } from '../lib/Utils/Client_WS_Manager'
/**
 * Реактивное Svelte-хранилище для управления состоянием WebSocket-соединения и связанных данных.
 *
 * Инкапсулирует логику подключения/отключения, обработки входящих пакетов,
 * управления списками чатов/устройств и кэширования сообщений.
 */

interface IWSPacketWithTimestamp extends IWSPacket {
  timestamp: number
}

/**
 * Состояние WebSocket-хранилища.
 */
interface IWebSocketState {
  /** Флаг активного соединения */
  connected: boolean
  /** Кэш сообщений по идентификатору чата или устройства */
  valueContent: Map<string, IDevMessage[]>
  /** Последний полученный пакет с временной меткой */
  lastResponse: IWSPacketWithTimestamp | null
  /** Текущий статус устройства */
  status: IWebSocketStatus | null
}

const initialState: IWebSocketState = {
  connected: false,
  valueContent: new Map(),
  lastResponse: null,
  status: null,
}

const createWebSocketStore = () => {
  const { update, subscribe, set } = writable<IWebSocketState>(initialState)

  /* Настройка callbacks при инициализации store */
  setWebSocketCallbacks({
    onOpen: () => {
      console.log('INFO', 'WS Client Store', 'Соединение установлено')
      update((state) => ({ ...state, connected: true }))
    },

    onMessage: (packet) => {
      update((state) => ({ ...state, lastResponse: { ...packet, timestamp: Date.now() } }))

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

    manageMessagesInGroup: (
      chatID: string,
      message: IDevMessage | null,
      action: 'add' | 'update' | 'delete',
      messageIdToDelete?: string,
      isNewMessage: boolean = false,
    ): void => {
      update((state) => {
        const currentMessages = state.valueContent.get(chatID) || []
        let updatedMessages = [...currentMessages]
        let exists
        switch (action) {
          case 'add':
            if (!message) return state
            console.log('INFO', 'WS Client Store', 'manageMessagesInGroup: Добавление нового сообщения')
            exists = currentMessages.some((msg) => msg.MessageID === message.MessageID)
            if (!exists) {
              updatedMessages = isNewMessage ? [message, ...currentMessages] : [...currentMessages, message]
            }
            break
          case 'update':
            if (!message) return state
            console.log('INFO', 'WS Client Store', 'manageMessagesInGroup: Обновление существующего сообщения')
            updatedMessages = currentMessages.map((msg) => (msg.MessageID === message.MessageID ? message : msg))
            break
          case 'delete':
            if (!messageIdToDelete) return state
            console.log('INFO', 'WS Client Store', 'manageMessagesInGroup: Удаление сообщения')
            updatedMessages = currentMessages.filter((msg) => msg.MessageID !== messageIdToDelete)
            break
          default:
            console.log('WARN', 'WS Client Store', `Неизвестное действие: ${action}`)
            return state
        }
        const newValueContent = new Map(state.valueContent)
        newValueContent.set(chatID, updatedMessages)
        return { ...state, valueContent: newValueContent }
      })
    },

    clearSystemMessages: (): void => update((state) => ({ ...state, systemMessages: null })),
    setDeviceList: (deviceList: IDevice[]): void => update((state) => ({ ...state, deviceList })),
    setStatus: (status: IWebSocketStatus | null): void => update((state) => ({ ...state, status })),
  }
}

/**
 * Кастомное Svelte-хранилище `WebSocketStore`.
 *
 * Основные возможности:
 * - Управление WebSocket-соединением (`connect`, `disconnect`).
 * - Обработка входящих пакетов через обработчики (`handlerClient*`).
 * - Кэширование сообщений чатов и устройств.
 * - Автоматическое обновление счётчика непрочитанных сообщений (`NewCount`)
 *   и отправка события `UpdateLastRead` при переключении чатов.
 *
 * Методы:
 * - `connect(userId)` — инициирует WebSocket-соединение.
 * - `disconnect()` — закрывает соединение и сбрасывает состояние.
 * - `sendPacket(header, argument, value)` — отправляет пакет на сервер.
 * - `manageMessagesInGroup(...)` — управляет сообщениями в чате/устройстве (добавление, обновление, удаление).
 * - `setCurrentChat(chatID)` — переключает активный чат с сайд-эффектами.
 * - Утилиты (`setChatList`, `setDeviceList`, `setStatus` и др.) для обновления частей состояния.
 */
export const WebSocketStore = createWebSocketStore()
