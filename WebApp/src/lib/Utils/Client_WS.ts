/* src/lib/client/Client_WS.ts */
import type { IWSPacket } from '../../stores/Interfaces'
import { appWSURL } from './Common'
import { DeviceStore } from '../../stores/DeviceStore'
import { cborToJson, jsonToCbor } from '../cbor/json'

/* Типы для callback-функций */
type OnOpenCallback = () => void
type OnMessageCallback = (packet: IWSPacket) => void
type OnCloseCallback = (code: number, reason: string, wasClean: boolean) => void
type OnErrorCallback = (error: Event) => void

/* Интерфейс подписчиков */
interface IWebSocketCallbacks {
  onOpen: OnOpenCallback | null
  onMessage: OnMessageCallback | null
  onClose: OnCloseCallback | null
  onError: OnErrorCallback | null
}

/* Конфигурация */
interface IWebSocketConfig {
  maxRetries?: number
  baseReconnectDelay?: number
  maxReconnectDelay?: number
  reconnectBackoffMultiplier?: number
}

let socket: WebSocket | null = null
let reconnectTimer: ReturnType<typeof setTimeout> | null = null
let retryCount = 0
let isManualDisconnect = false

/* Callbacks для уведомлений подписчиков */
let callbacks: IWebSocketCallbacks = {
  onOpen: null,
  onMessage: null,
  onClose: null,
  onError: null,
}

/* Конфигурация по умолчанию */
const config: Required<IWebSocketConfig> = {
  maxRetries: 10,
  baseReconnectDelay: 1000,
  maxReconnectDelay: 30000,
  reconnectBackoffMultiplier: 1.5,
}

/* Регистрация callback-функций */
export function setWebSocketCallbacks(newCallbacks: Partial<IWebSocketCallbacks>): void {
  callbacks = { ...callbacks, ...newCallbacks }
}

/* Подключение к WebSocket серверу */
export function connectWebSocket(): void {
  isManualDisconnect = false
  createConnection()
}

/* Отключение от WebSocket сервера */
export function disconnectWebSocket(): void {
  isManualDisconnect = true
  clearReconnectTimer()
  if (socket && (socket.readyState === WebSocket.OPEN || socket.readyState === WebSocket.CONNECTING)) {
    console.log('INFO', 'WS Client', 'Отключение WebSocket вручную')
    socket.close(1000, 'Client disconnect')
  } else console.log('INFO', 'WS Client', 'Сокет уже закрыт или не был открыт')
  retryCount = 0
  socket = null
}

/* Отправка пакета на сервер */
export async function sendPacket(header: string, argument: string, value: object): Promise<boolean> {
  const maxRetries = 3
  const retryDelay = 1000
  const backoffFactor = 2
  const timeout = 30000
  const startTime = Date.now()
  let attempt = 0

  const sleep = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms))

  while (attempt <= maxRetries) {
    if (Date.now() - startTime > timeout) {
      console.log('ERR', 'WS Client', 'Превышен таймаут отправки пакета', { header, attempt, maxRetries })
      return false
    }

    if (!socket || socket.readyState !== WebSocket.OPEN) {
      attempt++
      if (attempt > maxRetries) {
        console.log('ERR', 'WS Client', 'Не удалось отправить пакет: превышено количество попыток', { header, attempts: attempt, maxRetries })
        return false
      }

      const delay = retryDelay * Math.pow(backoffFactor, attempt - 1)
      console.log('WARN', 'WS Client', `Сокет недоступен, попытка ${attempt}/${maxRetries}, ожидание ${delay}мс`, {
        header,
        readyState: socket?.readyState,
        delay,
      })
      await sleep(delay)
      continue
    }

    try {
      const wsPackage = jsonToCbor({ HEADER: header, ARGUMENT: argument, VALUE: value }) as Uint8Array<ArrayBuffer>
      if (!wsPackage) {
        console.log('ERR', 'WS Client', 'Не удалось зашифровать пакет', { header, argument })
        return false
      }

      socket.send(wsPackage)
      console.log('INFO', 'WS Client Sent', { HEADER: header, ARGUMENT: argument, VALUE: value })
      return true
    } catch (error) {
      attempt++

      if (attempt > maxRetries) {
        console.log('ERR', 'WS Client', 'Ошибка при отправке пакета', {
          error: error instanceof Error ? error.message : String(error),
          attempts: attempt,
        })
        return false
      }

      const delay = retryDelay * Math.pow(backoffFactor, attempt - 1)
      console.log('WARN', 'WS Client', `Ошибка отправки, попытка ${attempt}/${maxRetries}, ожидание ${delay}мс`, {
        error: error instanceof Error ? error.message : String(error),
        delay,
      })
      await sleep(delay)
    }
  }

  return false
}

/* Проверка состояния соединения */
export function isConnected(): boolean {
  return socket?.readyState === WebSocket.OPEN
}

/* Создание нового соединения */
function createConnection(): void {
  console.log('INFO', 'WS Client', 'Инициализация подключения', { url: appWSURL })
  try {
    socket = new WebSocket(appWSURL)
    if (!socket) return
    socket.binaryType = 'arraybuffer'
    socket.onopen = handleOpen
    socket.onmessage = handleMessage
    socket.onclose = handleClose
    socket.onerror = handleError
  } catch (error) {
    console.log('ERR', 'WS Client', 'Ошибка создания WS Client', error)
    scheduleReconnect()
  }
}

/* Обработчик открытия соединения */
function handleOpen(): void {
  console.log('INFO', 'WS Client', 'Соединение установлено')
  retryCount = 0
  clearReconnectTimer()
  if (callbacks.onOpen) callbacks.onOpen()
}

/* Обработчик входящего сообщения */
function handleMessage(event: MessageEvent): void {
  const packet = cborToJson(event.data) as IWSPacket
  if (!packet) return console.log('ERR', 'WS Client', 'Не удалось расшифровать пакет')

  console.log('INFO', 'WS Client Received', packet)

  if ('DevSN' in packet.VALUE && packet.VALUE.DevSN !== DeviceStore.getApiData()?.DevSN)
    return console.log('ERR', 'WS Client', 'Пакет предназначен для другого устройства')

  if (callbacks.onMessage) callbacks.onMessage(packet)
}

/* Обработчик закрытия соединения */
function handleClose(event: CloseEvent): void {
  console.log('INFO', 'WS Client', 'Соединение закрыто', {
    code: event.code,
    reason: event.reason,
    wasClean: event.wasClean,
  })
  socket = null
  if (callbacks.onClose) callbacks.onClose(event.code, event.reason, event.wasClean)
  if (!isManualDisconnect) scheduleReconnect()
}

/* Обработчик ошибки */
function handleError(error: Event): void {
  console.log('ERR', 'WS Client', 'Ошибка WebSocket', { error })
  if (callbacks.onError) callbacks.onError(error)
  if (socket?.readyState !== WebSocket.OPEN) socket?.close()
}

/* Планирование переподключения */
function scheduleReconnect(): void {
  if (isManualDisconnect || retryCount >= config.maxRetries) {
    console.log('WARN', 'WS Client', 'Автопереподключение отключено', {
      manualDisconnect: isManualDisconnect,
      retryCount,
      maxRetries: config.maxRetries,
    })
    isManualDisconnect = false
    return
  }
  if (reconnectTimer) return
  retryCount++
  const delay = calculateReconnectDelay()
  console.log('INFO', 'WS Client', `Попытка переподключения ${retryCount}`, {
    url: appWSURL,
    delayMs: delay,
    maxRetries: config.maxRetries,
  })
  reconnectTimer = setTimeout(() => {
    reconnectTimer = null
    createConnection()
  }, delay)
}

/* Расчёт задержки переподключения */
function calculateReconnectDelay(): number {
  const exponentialDelay = config.baseReconnectDelay * Math.pow(config.reconnectBackoffMultiplier, retryCount - 1)
  const delayWithJitter = exponentialDelay * (0.5 + Math.random() * 0.5)
  return Math.min(delayWithJitter, config.maxReconnectDelay)
}

/* Очистка таймера переподключения */
function clearReconnectTimer(): void {
  if (reconnectTimer) {
    clearTimeout(reconnectTimer)
    reconnectTimer = null
  }
}
