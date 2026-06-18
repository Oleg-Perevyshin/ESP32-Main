/* src/stores/Interfaces.ts */
import type { UIComponent } from 'poe-svelte-ui-lib'

/* ИЗДЕЛИЕ целиком со всеми необходимыми полями для управления и контроля */
export interface IDevice {
  DevSN: string /* Серийный номер ИЗДЕЛИЯ */
  DevName: string /* Серийный номер ИЗДЕЛИЯ */
  IsOnline: boolean /* Признак сетевой активности */
  Modules: IModule[] /* Массив модулей в составе ИЗДЕЛИЯ (самый первый всегда шлюз) */
}

export interface IModule {
  DevID?: string /* Уникальный идентификатор МОДУЛЯ по каталогу */
  Icon?: string /* Иконка МОДУЛЯ из каталога по DevID */
  ModBusID: number /* Идентификатор модуля на шине или в радиоканале */
  ModIface: number /* Код интерфейса модуля */
  ModSN: string /* Серийный номер МОДУЛЯ */
  ModName: string /* Имя МОДУЛЯ (пользовательское имя) */
  ModFW: number /* Текущая версия прошивки МОДУЛЯ */
  ModBindKey: string /* Ключ привязки модуля к экземпляру виртуального модуля */
  VerFW?: number /* Самая последняя версия прошивки на сервере */
  Versions?: number[]
  UIBlocks?: UIComponent[] /* Массив логических блоки для построения Web интерфейса управления */
}

/* WEBSOCKET: Интерфейс для данных, приходящих от изделия */
export interface IReqDeviceData {
  ClientID: string
  ModSN: string
  DevSN: string
  Title: string
  Message: string
  Payload: { [key: string]: string | number | object[] | number[] | null } | object[]
}

/* Интерфейс расшифрованного и разобранного пакета */
export interface IWSPacket {
  HEADER: string
  ARGUMENT: string
  VALUE: object
}

export interface IPopUpMessage {
  id: number
  title?: string
  text: string
  createdAt: number
  timeoutId?: ReturnType<typeof setTimeout>
}
