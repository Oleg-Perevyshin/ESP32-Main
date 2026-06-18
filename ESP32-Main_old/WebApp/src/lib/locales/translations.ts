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

    //header
    'menu.network': 'СЕТЬ',
    'menu.dashboard': 'УПРАВЛЕНИЕ',
    'menu.settings': 'НАСТРОЙКИ',

    // NETWORKS
    'network.title': 'Устройства в сети',
    'network.update': 'Обновить список устройств',
    'network.filterById': 'Фильтр по ID',
    'network.filterByTag': 'Фильтр по тегу',
    'network.reset': 'Сброс фильтра',
    'network.connect': 'Подключение',

    // DASHBOARD
    'dashboard.title': 'Панель упрaвления',

    // SETTINGS
    'settings.title': 'Базовые настройки',
    'settings.reboot': 'Перезагрузить',

    // SETTINGS -> Web
    'settings.web.title': 'Web интерфейс',
    'settings.web.language': 'Язык интерфейса',
    'settings.web.theme': 'Тема оформления',
    'settings.web.light': 'Светлая',
    'settings.web.dark': 'Темная',
    'settings.web.user': 'Имя пользователя',
    'settings.web.password': 'Пароль',
    'settings.web.mode': 'Протокол',
    'settings.web.apply': 'Применить',
    'settings.web.devName': 'Имя устройства',
    'settings.web.devTag': 'Тег устройства',

    // SETTINGS -> WiFi
    'settings.wifi.title': 'Настройки WiFi',
    'settings.wifi.host': 'Имя хоста',
    'settings.wifi.mode': 'Режим Wifi',
    'settings.wifi.sta': 'Настройки STA',
    'settings.wifi.search': 'Обновить список точек доступа',
    'settings.wifi.nets': 'Доступные сети',
    'settings.wifi.password': 'Пароль',
    'settings.wifi.ipmode': 'Тип IP адреса',
    'settings.wifi.static': 'Статический',
    'settings.wifi.dynamic': 'Динамический',
    'settings.wifi.staip': 'IP адрес устройства',
    'settings.wifi.stams': 'Маска подсети',
    'settings.wifi.stagw': 'IP адрес шлюза',
    'settings.wifi.ipv6': 'IPv6 адрес устройства',
    'settings.wifi.ap': 'Настройки AP',
    'settings.wifi.ap_ssid': 'Имя AP',
    'settings.wifi.ap_password': 'Пароль',
    'settings.wifi.apip': 'IP адрес устройства',
    'settings.wifi.apms': 'Маска подсети',
    'settings.wifi.apgw': 'IP адрес шлюза',
    'settings.wifi.save': 'Сохранить',
    'settings.wifi.customssid': 'Введите имя точки доступа',

    // SETTINGS -> Service
    'settings.service.title': 'Сервисное обслуживание',
    'settings.service.updateByFile': 'Обновление файлом BIN',
    'settings.service.update': 'Обновить',
    'settings.service.update_by_id': 'Обновление по ID',
    'settings.service.ID': 'ID устройства',
    'settings.service.server': 'Адрес сервера',
    'settings.service.execute': 'Выполнить',
    'settings.service.certificate': 'Обновить сертификат сервера',
    'settings.service.reallyDefault': 'Вы действительно хотите вернуть заводские настройки устройства?',
    'settings.service.filesystem': 'Файловая система',
    'settings.service.getfsinfo': 'Получить данные',
    'settings.service.fstotal': 'Всего, байт: ',
    'settings.service.fsused': 'Занято, байт: ',
    'settings.service.fsfree': 'Доступно, байт: ',
    'settings.service.fscontent': 'Содержимое файловой системы',
    'settings.service.fspath': 'Путь',
    'settings.service.fssize': 'Размер (байт)',
    'settings.service.fsaction': 'Действие',
    'settings.service.fsdelete': 'Удалить',
    'settings.service.sendfile': 'Отправить .txt файл',
    'settings.service.default': 'Сбросить настройки',
    'settings.service.checkUpdate': 'Проверить наличие обновлений',
    'settings.service.deviceIs': 'Устройство',
    'settings.service.currentFW': 'Текущая версия прошивки',
    'settings.service.versions': 'Доступные версии',

    // SETTINGS -> Info
    'settings.info.title': 'Конфигурация устройства',

    // SETTINGS -> Info
    'settings.debug.received': 'Полученные сообщения',
    'settings.debug.header': 'Заголовок',
    'settings.debug.argument': 'Аргумент',
    'settings.debug.value': 'Значение',
    'settings.debug.custom_ws_request': 'Запрос к модулю',
    'settings.debug.ledTime': 'Время включения светодиода с периодом 1 с',
    'settings.debug.logLevel': 'Уровень логирования',

    //modalWindow
    'modal.no': 'Отмена',
    'modal.ok': 'Ок',

    //login
    'login.entry': 'Вход в устройство',
    'login.login': 'Логин',
    'login.password': 'Пароль',
    'login.signIn': 'Войти',
    'login.error': 'Ошибка входа. Пожалуйста, попробуйте еще раз.',
  },
  en: {},
  zh: {},
}
export default translations
