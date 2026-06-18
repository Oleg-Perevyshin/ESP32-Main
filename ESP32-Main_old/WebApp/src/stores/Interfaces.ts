// src/stores/Interfaces.ts
import * as UI from 'poe-svelte-ui-lib'

export interface ICatalogDeviceAPI {
  CatalogID: string // Уникальный идентификатор изделия / модуля
  Language?: string // Код языка ('ru', 'en' и т.д.)
  VerFW?: string // Выбранная версия
  API?: string
}

/* ИЗДЕЛИЕ целиком со всеми необходимыми полями для управления и контроля */
export interface IDevice {
  DevID: string // Уникальный идентификатор ИЗДЕЛИЯ по каталогу
  Icon: string // Иконка ИЗДЕЛИЯ из каталога по DevID
  DevSN: string // Серийный номер ИЗДЕЛИЯ
  DevName: string // Имя ИЗДЕЛИЯ (пользовательское имя)
  DevFW: string // Текущая версия прошивки (как правило шлюза)
  VerFW: string // Самая последняя версия прошивки на сервере
  Brief: string // Краткое описание из каталога
  IsOnline: boolean // Признак сетевой активности
  Modules: IModule[] // Массив модулей в составе ИЗДЕЛИЯ (самый первый всегда шлюз)
  Users?: IAccessUser[] // Пользователи, которые имеют доступ к устройству
}

export interface IAccessUser {
  UserID: string
  IsAdmin?: boolean
  NickName?: string
  FirstName?: string
  LastName?: string
}

export interface IModule {
  DevID: string // Уникальный идентификатор МОДУЛЯ по каталогу
  Icon: string // Иконка МОДУЛЯ из каталога по DevID
  ModuleID: number // Идентификатор модуля на шине или в радиоканале
  ModuleSN: string // Серийный номер МОДУЛЯ
  ModuleName: string // Имя МОДУЛЯ (пользовательское имя)
  ModuleFW: string // Текущая версия прошивки МОДУЛЯ
  VerFW: string // Самая последняя версия прошивки на сервере
  Brief: string // Краткое описание (из каталога)
  Versions: {
    // Версии прошивок на сервере
    VerFW: string
    Description: string
    Created: string
    Updated: string
  }[]
  Status: IWebSocketStatus | null // Сообщения со статусом модуля
  UIBlocks: UI.UIComponent[] // Массив логических блоки для построения Web интерфейса управления
}

/* WEBSOCKET: Интерфейс для данных, приходящих от изделия */
export interface IReqDeviceData {
  ClientID: string
  ModuleSN: string
  DevSN: string
  Title: string
  Message: string
  Payload: { [key: string]: string | number | number[] | null } | object[]
}

/* Интерфейс расшифрованного и разобранного пакета */
export interface IWSPacket {
  HEADER: string
  ARGUMENT: string
  VALUE: object
}

/* WEBSOCKET: Интерфейс сообщения в группе */
export interface IDevMessage {
  UserID: string
  DevSN: string
  MessageID: string
  Message: string | object
  Created: string
  Author?: {
    UserID?: string
    NickName?: string
    FirstName?: string
    LastName?: string
  }
}

export interface IDevMessageList {
  DevSN: string
  DeviceMessages: IDevMessage[]
  HasMore?: boolean
}

/* WEBSOCKET: Интерфейс сообщений статуса */
export interface IWebSocketStatus {
  DevSN: string
  Title?: string
  Message?: string
}

/* Перечень компонентов для API */
export const UIAreaCols = 12
export const componentMap = {
  Button: { component: UI.Button, defaults: { width: 1, height: 1 } },
  ColorPicker: { component: UI.ColorPicker, defaults: { width: 3, height: 2 } },
  Accordion: { component: null, defaults: { width: UIAreaCols, height: 1 } },
  Input: { component: UI.Input, defaults: { width: 3, height: 1 } },
  ProgressBar: { component: UI.ProgressBar, defaults: { width: 3, height: 1 } },
  Select: { component: UI.Select, defaults: { width: 3, height: 1 } },
  Slider: { component: UI.Slider, defaults: { width: 3, height: 1 } },
  Switch: { component: UI.Switch, defaults: { width: 2, height: 1 } },
  TextField: { component: UI.TextField, defaults: { width: 2, height: 1 } },
  Graph: { component: UI.Graph, defaults: { width: 6, height: 3 } },
  Table: { component: UI.Table, defaults: { width: 8, height: 2 } },
  Tabs: { component: UI.Tabs, defaults: { width: UIAreaCols, height: 4 } },
}
