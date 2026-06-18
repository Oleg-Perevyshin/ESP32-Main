/* locales/translations.ts */

interface Translations {
  [key: string]: {
    [key: string]: string
  }
}

const translations: Translations = {
  ru: {
    // Общие ключи
    'common.expand': 'Развернуть',
    'common.collapse': 'Свернуть',
    'common.select_tag': 'Сделайте выбор',

    /* WebSocket */
    'ws.open': 'WebSocket: Соединение установлено',
    'ws.reconnect': 'WebSocket: Переподключение...',
    'ws.error_reboot': 'WebSocket: Ошибка соединения, перезагрузка страницы...',
    'ws.retry': 'WebSocket: Повторный запрос...',
    'ws.no_response': 'WebSocket: Нет ответа',
    'ws.closed': 'WebSocket: Нет соединения',
    'ws.error_pack': 'WebSocket: Ошибка при обработке пакета',

    //modalWindow
    'modal.no': 'Отмена',
    'modal.ok': 'Ок',

    //login
    'login.entry': 'Вход в устройство',
    'login.login': 'Логин',
    'login.password': 'Пароль',
    'login.signIn': 'Войти',
    'login.error': 'Ошибка входа. Пожалуйста, попробуйте еще раз.',

    'dashboard.devfw': 'Версия',
    'dashboard.notmodules': 'Модули не найдены',
  },
  en: {},
  zh: {},
}
export default translations
