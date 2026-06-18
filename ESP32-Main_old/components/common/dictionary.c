/* components/common/dictionary.c */
#include "dictionary.h"

#include <stddef.h>
#include <stdint.h>

/* Словарь Заголовков для модулей */
dictionary_mapping_t header_map[] = {
    {"GET", 0} /* Заголовок на получение данных (запрос настроек и т.п.) */,
    {"SET", 1} /* Заголовок на установку чего либо (установка параметров, выполнение действий) */,
    {"OK!", 2} /* Заголовок ответа в случае успехной обработки */,
    {"ER!", 3} /* Заголовок ответа в случае ошибки при обработке */,
};

/* Словарь Аргументов для модулей */
dictionary_mapping_t argument_map[] = {
    /* Служебные команды */
    {"Restart", 0} /* Перезагрузка модуля */,
    {"DefaultConfig", 1} /* Настройки по умолчанию */,
    {"CreateBackup", 2} /* Резервная копия чего либо (например настройки) */,
    {"UpgradeDevice", 3} /* Запускаем обновление прошивки */,
    {"UpgradeByBinFile", 4} /* Обновление прошивки файлом Firmware.bin из файловой системы */,
    {"DeleteFile", 5} /* Удалить файл из файловой системы по пути из value */,
    {"CheckApp", 6} /* Проверка контрольной суммы приложения перед запуском */,
    {"Bootloader", 7} /* Состояние бутлодера */,

    /* Локальная сеть */
    {"CheckWebSocket", 10} /* Проверка доступности сервера через WebSocket */,
    {"APList", 11} /* Список найденных точек доступа */,
    {"DeviceList", 12} /* Список устройств в локальной сети */,
    {"FSInfo", 13} /* Данные о файловом хранилище */,

    /* Модули в рамках изделия */
    {"ModuleList", 20} /* Список модулей, массив ModuleID, ModuleSN, ModuleName, ModuleFW */,
    {"ModuleCapture", 21} /* Переход в режим обслуживания */,
    {"ModuleInfo", 22} /* Информация о модуле, ModuleID, ModuleSN, ModuleName, ModuleFW */,
    {"ModuleMode", 23} /* Режим работы модуля */,
    {"ModuleConfig", 24} /* Все настройки/параметры  модуля */,
    {"ModuleTelemetry", 25} /* Данные телеметрии */,
    {"ModuleSrteam-1", 26} /* Потоковые данные */,
    {"ModuleSrteam-2", 27} /* Потоковые данные */,
    {"ModuleSrteam-3", 28} /* Потоковые данные */,

    /* Обновление прошивки */
    {"UpgradeStart", 50} /* Подготовительные работы с модулем перед прошивкой */,
    {"UpgradeProcess", 51} /* Процесс обновления прошивки */,
    {"UpgradeCompleted", 52} /* Обновление прошивки завершено */,
    {"UpgradeError", 53} /* Фатальная ошибка при обновлении прошивки */,
};

/* Размер словарей */
const size_t HEADER_MAP_SIZE   = sizeof(header_map) / sizeof(dictionary_mapping_t);
const size_t ARGUMENT_MAP_SIZE = sizeof(argument_map) / sizeof(dictionary_mapping_t);
