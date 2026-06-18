# ESP32-Main

## Общее описание

**ESP32-Main** — это модульный монорепозиторий для создания прошивок на базе микроконтроллеров Espressif Systems. Проект реализует концепцию платформы, позволяющей создавать огромное количество различных устройств из единой кодовой базы.

Ключевая особенность проекта — **конфигурационная сборка**. В зависимости от значения переменной `DEVICE_CODE` система собирает прошивку для конкретного устройства, включая только необходимые компоненты. Конфигурация каждого устройства описывается в файле [`config.yaml`](main/00.00.000-00/config.yaml), где определяются:

- внешние зависимости из ESP Component Registry
- системные модули ядра (`core`)
- драйверы периферийных устройств (`drivers`)
- утилитарные модули (`utilities`)

---

## Архитектура системы

### Высокоуровневая схема

```mermaid
graph TB
    subgraph build["Система сборки CMake"]
        direction TB
        cmake[CMakeLists.txt]
        parse[Парсинг config.yaml]
        select[Выбор компонентов]
    end
    
    subgraph config["Конфигурация устройства"]
        device[main/DEVICE_CODE/]
        cfg[config.yaml]
        kconfig[Kconfig]
        sdk[sdkconfig.defaults]
    end
    
    subgraph components["Компоненты"]
        direction LR
        core[core/]
        drivers[drivers/]
        utilities[utilities/]
    end
    
    subgraph output["Готовая прошивка"]
        fw[ESP32 Firmware]
    end
    
    cmake --> parse
    parse --> select
    select --> cfg
    device --> fw
    components --> fw
```

### Структура проекта

```
ESP32-Main/
├── CMakeLists.txt              # Главный файл сборки (предсборщик)
├── components/                 # Переиспользуемые компоненты
│   ├── core/                   # Ядро системы (сетевые сервисы, хранилище, API)
│   │   ├── api_service/        # Единый API маршрутизатор команд
│   │   ├── common/             # Общие утилиты и макросы
│   │   ├── config_service/     # Хранилище конфигураций (NVS)
│   │   ├── file_system/        # Файловая система (LittleFS)
│   │   ├── http_client/        # HTTP клиент + WebSocket
│   │   ├── http_server/        # HTTP сервер + WebSocket
│   │   ├── i2c_service/        # Асинхронный I2C менеджер
│   │   ├── spi_service/        # Асинхронный SPI менеджер
│   │   ├── system_console/     # UART API для внешнего MCU
│   │   ├── udp_service/        # SSDP обнаружение устройств
│   │   ├── update_service/     # OTA обновления прошивки
│   │   ├── wifi_service/       # WiFi менеджер (STA/AP)
│   │   └── ...                 # Другие модули ядра, добаляем по надобности
│   │
│   ├── drivers/                # Драйверы периферийных устройств
│   │   ├── BMP580/             # Датчик атмосферного давления
│   │   ├── MCP2518FD/          # CAN FD контроллер
│   │   ├── SCD41/              # Датчик CO2
│   │   ├── SGP41/              # Датчик качества воздуха (VOC + NOx)
│   │   └── ...                 # Другие драйверы, добаляем по надобности
│   │
│   └── utilities/              # Утилиты и протоколы
│       ├── poe_can/            # Протокол POE CAN
│       ├── poe_canfd/          # Протокол POE CAN FD
│       └── ...                 # Другие утилитарные модули, добаляем по надобности
│
├── main/                       # Точка входа и устройства
│   ├── CMakeLists.txt          # Сборка компонента main
│   ├── certificate.pem         # SSL сертификат
│   ├── partitions/             # Таблицы разделов
│   └── {DEVICE_CODE}/          # Папка конкретного устройства
│       ├── config.yaml         # Конфигурация компонентов
│       ├── main.c              # Точка входа приложения
│       ├── main.h              # Заголовочный файл
│       ├── Kconfig             # Kconfig настройки
│       ├── sdkconfig.defaults  # Настройки SDK
│       └── web_ui.yaml.gz      # Архив веб-интерфейса
│
└── WebApp/                     # Веб-приложение (Svelte + TypeScript)
```

---

## Механизм сборки

### Выбор устройства

Сборка конкретного устройства определяется переменной `DEVICE_CODE`. Существует три способа её задать:

```bash
# Способ 1: через переменную окружения
export DEVICE_CODE="01.00.000-00"
idf.py build

# Способ 2: через аргумент CMake
cmake -DDEVICE_CODE=01.00.000-00 ..
idf.py build

# Способ 3: по умолчанию (01.00.000-00)
idf.py build
```

### Парсинг конфигурации

CMake-процесс выполняет следующие шаги:
```mermaid
flowchart LR
    A[CMakeLists.txt] --> B[Чтение DEVICE_CODE]
    B --> C{config.yaml существует?}
    C -->|Да| D[Парсинг YAML]
    C -->|Нет| E[Ошибка: файл не найден]
    D --> F[Извлечение: dependencies, core, drivers, utilities]
    F --> G[Генерация idf_component.yml]
    G --> H[Добавление компонентов в сборку]
    H --> I[Определение IDF_TARGET]
    I --> J[Настройка sdkconfig.defaults]
```

### Пример конфигурации устройства

Файл [`config.yaml`](main/01.00.000-00/config.yaml) устройства `01.00.000-00`:

```yaml
name: "Basic Module"
description: "Simple Module from ESP32"

# Внешние зависимости из ESP Component Registry
dependencies:
  - espressif/esp_websocket_client: ^1.6.1
  - espressif/mdns: ^1.9.1
  - joltwallet/littlefs: ^1.20.3

# Системные модули ядра
core:
  - api_service      # Сервис маршрутизация команд
  - common           # Общие утилиты проекта
  - config_service   # Сервис работы с конфигами модулей и хранилищем NVS
  - http_client      # Клиент для взаимодействия с облаком
  - http_server      # Локальный веб-сервер
  - i2c_service      # Сервис для взаимодействия с периферийными устройствами по шине I2C
  - file_system      # Системный компонент для работы с файловой системой LittleFS
  - system_console   # Системная консоль для логирования и взаимодействия с устройством
  - udp_service      # Сервис обнаружение устройств в локальной сети по UDP протоколу
  - update_service   # Сервис обновления прошивки bin файлом из файловой системы
  - wifi_service     # Сервис управления режимами WiFi модуля

# Драйверы периферии
drivers:
  - BMP580           # Датчик давления
  # - SGP41          # Раскомментировать для включения
  # - SCD41          # Раскомментировать для включения

# Утилиты и протоколы
utilities:
  # - poe_can        # Раскомментировать для включения
  # - poe_canfd      # Раскомментировать для включения
```

---

## Добавление нового устройства

### Шаг 1: Создание папки устройства

Создайте папку в `main/` с уникальным кодом:

```bash
mkdir main/01.00.000-00
```

### Шаг 2: Создание конфигурации

Создайте [`config.yaml`](main/01.00.000-00/config.yaml) с необходимыми компонентами:

```yaml
name: "My Custom Device"
description: "Custom device description"

dependencies:
  - espressif/esp_websocket_client: ^1.6.1
  - espressif/mdns: ^1.9.1
  - joltwallet/littlefs: ^1.20.3

core:
  - api_service
  - common
  - config_service
  - http_service
  - file_system
  - system_console
  - wifi_service

drivers:
  - BMP580
  - SGP41

utilities:
```

### Шаг 3: Создание точки входа

Создайте [`main.c`](main/01.00.000-00/main.c):

```c
/* main/01.00.000-00/main.c */
#include "main.h"

#include <esp_event.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include "BMP580.h"
#include "SCD41.h"
#include "SGP41.h"
#include "config_service.h"
#include "file_system.h"

#include "http_service.h"
#include "i2c_service.h"

#include "system_console.h"
#include "update_service.h"
#include "wifi_service.h"

/* ********************************************************** */
/* Инициализация устройства */
void app_main(void) {
  /* Стартовая задержка перед запуском приложения */
  vTaskDelay(pdMS_TO_TICKS(2500));

  /* Создаём системный цикл событий */
  esp_err_t err = esp_event_loop_create_default();
  if(err != ESP_OK) {
    while(1) {
      vTaskDelay(pdMS_TO_TICKS(10000));
      ESP_LOGE("app_main", "System Event Loop Error: %s", esp_err_to_name(err));
    }
  }
  ESP_LOGI("APP Init", "System Event Loop");

  /* Создание группы событий для API */
  Init_API_EventGroup();

  /* Инициализация системной консоли */
  Init_SC_Tx(SC_IFACE_UART);
  Init_SC_Rx(SC_IFACE_UART, 11, 4096);

  /* Инициализация и регистрация сервиса конфигураций */
  Init_Config_Service();
  Init_SGP41_Config("SGP41");
  Init_SCD41_Config("SCD41");
  Init_BMP580_Config("BMP580");

  /* Инициализация файловой системы */
  Init_File_System();

  /* Инициализация WiFi */
  Init_WiFi_Service(5, 5120);

  /* Инициализация сервиса UDP */
  Init_UDP_Service(8, 4096);

  /* Инициализация HTTP сервера */
  Init_HTTP_Server(6, 2048);

  /* Инициализация OTA менеджера */
  Init_Update_Service();

  /* Инициализация HTTP клиента и Web Socket */
  Init_HTTP_Client();
  Init_WS_Client(true);

  /* Инициализация шины I2C с частотой по умолчанию */
  Init_I2C_Service(I2C_NUM_0, "I2C0", GPIO_NUM_21, GPIO_NUM_22, 100000);

  /* Регистрация устройств */
  Register_SGP41(I2C_NUM_0, "SGP41", 0x59, 400000);
  Register_SCD41(I2C_NUM_0, "SCD41", 0x62, 400000);
  Register_BMP580(I2C_NUM_0, "BMP580", 0x47, 400000);

  /* Инициализация периферии */
  Init_SGP41();
  Init_SCD41();
  Init_BMP580();

  /* ********************************************************** */

  /* Создаем задачу приложения */
  // if(xTaskCreate(app_task, "App Task", 2048, NULL, 10, NULL) != pdPASS)
  //   Fatal_Error("Init App Task", "Failed Creation Task");

  SC_LOG_I("App Started", "");
}
```

### Шаг 4: Создание заголовочного файла

Создайте [`main.h`](main/01.00.000-00/main.h):

```c
/* main/01.00.000-00/main.h */
#pragma once

/* Определение DEVICE_CODE доступно как макрос */
#define DEVICE_CODE_STRING DEVICE_CODE

/* Точка входа бизнес-логики конкретного устройства */
void app_main(void);

```

### Шаг 5: Настройки SDK

Создайте [`sdkconfig.defaults`](main/01.00.000-00/sdkconfig.defaults):

```makefile
# main/01.00.000-00/sdkconfig.defaults
#
CONFIG_BOOTLOADER_COMPILER_OPTIMIZATION_SIZE=y
CONFIG_BOOTLOADER_LOG_LEVEL_NONE=y
CONFIG_BOOTLOADER_LOG_LEVEL=0
CONFIG_LOG_DEFAULT_LEVEL_WARN=y
CONFIG_LOG_DEFAULT_LEVEL=2
#
# FreeRTOS
CONFIG_FREERTOS_HZ=1000
CONFIG_FREERTOS_MAX_TASK_NAME_LEN=32
#
# Таблица разделов флеш памяти
CONFIG_ESPTOOLPY_HEADER_FLASHSIZE_UPDATE=y
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_PARTITION_TABLE_CUSTOM=y
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="main/partitions/F4R0.csv"
CONFIG_PARTITION_TABLE_FILENAME="main/partitions/F4R0.csv"
#
CONFIG_HTTPD_WS_SUPPORT=y
CONFIG_WS_TRANSPORT=y
CONFIG_WS_BUFFER_SIZE=2048
CONFIG_WS_DYNAMIC_BUFFER=y
CONFIG_ESP_WS_CLIENT_ENABLE_DYNAMIC_BUFFER=y
#
Captive Portal
CONFIG_LWIP_MAX_SOCKETS=16
```

### Шаг 6: Сборка

```bash
export DEVICE_CODE="01.00.000-00"
idf.py build
```

---

## Добавление нового компонента

### Структура компонента

Каждый компонент должен иметь следующую структуру:

```
components/{category}/{ComponentName}/
├── CMakeLists.txt      # Сборка компонента
├── {component_name}.h  # Заголовочный файл
├── {component_name}.c  # Реализация
└── README.md           # Документация
```

### Пример CMakeLists.txt компонента

```cmake
idf_component_register(
    SRCS
        "${component_name}.c"

    INCLUDE_DIRS
        "."

    REQUIRES
        esp_event
        esp_system
        freertos
)
```

### Регистрация в config.yaml

После создания компонента добавьте его в соответствующую секцию `config.yaml`:

```yaml
core:
  - api_service
  - new_core_component    # Добавление нового компонента ядра

drivers:
  - BMP580
  - NewDriver             # Добавление нового драйвера

utilities:
  - poe_can
  - NewUtility            # Добавление новой утилиты
```

---

## Компоненты ядра

### Сетевые сервисы

| Компонент | Описание | Файлы |
|-----------|----------|-------|
| **wifi_service** | Управление WiFi (STA/AP режимы), переподключение, синхронизация времени через NTP | [`wifi_service.h`](components/core/wifi_service/wifi_service.h) |
| **http_client** | HTTP/HTTPS клиент с поддержкой WebSocket для облачных подключений | [`http_client.h`](components/core/http_client/http_client.h) |
| **http_server** | Встроенный HTTP сервер с WebSocket для локального управления | [`http_service.h`](components/core/http_server/http_service.h) |
| **udp_service** | SSDP-подобный протокол для обнаружения устройств в локальной сети | [`udp_service.h`](components/core/udp_service/udp_service.h) |

### Хранилище и данные

| Компонент | Описание | Файлы |
|-----------|----------|-------|
| **config_service** | NVS хранилище с поддержкой групп конфигураций, JSON API, колбэков | [`config_service.h`](components/core/config_service/config_service.h) |
| **file_system** | Файловая система LittleFS для хранения данных и прошивок | [`file_system.h`](components/core/file_system/file_system.h) |

### Периферия

| Компонент | Описание | Файлы |
|-----------|----------|-------|
| **i2c_service** | Асинхронный менеджер I2C шины с очередью команд | [`i2c_service.h`](components/core/i2c_service/i2c_service.h) |
| **spi_service** | Асинхронный менеджер SPI шины с очередью команд | [`spi_service.h`](components/core/spi_service/spi_service.h) |
| **system_console** | UART API для взаимодействия с внешним MCU | [`system_console.h`](components/core/system_console/system_console.h) |

### Обновления и API

| Компонент | Описание | Файлы |
|-----------|----------|-------|
| **api_service** | Единый маршрутизатор команд GET/SET через UART, WebSocket, HTTP | [`api_service.h`](components/core/api_service/api_service.h) |
| **update_service** | OTA обновления прошивки с валидацией и откатом | [`update_service.h`](components/core/update_service/update_service.h) |
| **common** | Общие утилиты, макросы, функции | [`common.h`](components/core/common/common.h) |

---

## Драйверы периферии

| Драйвер | Описание | Интерфейс |
|---------|----------|-----------|
| **BMP580** | Высокоточный датчик атмосферного давления | I2C |
| **SCD41** | Датчик CO2 с компенсацией температуры и влажности | I2C |
| **SGP41** | Датчик качества воздуха (VOC + NOx) | I2C |
| **MCP2518FD** | CAN FD контроллер с высокой скоростью передачи | SPI |

---

## Протокол UART API

Для взаимодействия с внешним терминалом отладки используется UART с протоколом:

### Структура пакета

```
[SOH] HEADER [US] ARGUMENT [STX] VALUE [ETX] CRC8 [EOT]
```

### Управляющие символы

| Символ | Код | Описание |
|--------|-----|----------|
| SOH | 0x01 | Начало заголовка |
| US | 0x1F | Разделитель заголовка и аргумента |
| STX | 0x02 | Начало данных |
| ETX | 0x03 | Конец данных |
| EOT | 0x04 | Конец передачи |

### Типы команд

- **GET** — запрос данных
- **SET** — установка значения
- **OK!** — успешный ответ
- **ER!** — ошибка выполнения

### Настройки UART

```
115200 / 8 / None / 1
```

---

## Веб-приложение

Веб-интерфейс реализован на **Svelte 5** с использованием:

- TypeScript
- TailwindCSS
- WebSocket соединение с устройством

Исходный код: [`WebApp/`](WebApp/)

Скомпилированный интерфейс запаковывается в `web_ui.yaml.gz` и включается в прошивку.

---

## Требования

- **ESP-IDF** версии 6 или выше
- **CMake** версии 3.22 или выше
- **Python** 3.14 или выше
- **ESP32** модуль (рекомендуется ESP32-S3 с 8+MB Flash и 2+MB PSRAM)

---

## Сборка проекта

```bash
# Установка переменной DEVICE_CODE
export DEVICE_CODE="01.00.000-00"

# Настройка проекта
idf.py set-target esp32s3

# Сборка
idf.py build

# Прошивка
idf.py -p /dev/ttyUSB0 flash

# Монитор
idf.py -p /dev/ttyUSB0 monitor
```

---

## Развитие проекта

Проект находится на начальной стадии. Планируется:

- Расширение списка драйверов периферии
- Добавление новых сетевых протоколов
- Улучшение системы конфигурации
- Расширение веб-интерфейса
