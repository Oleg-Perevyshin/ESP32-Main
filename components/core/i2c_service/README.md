## **Назначение**
Асинхронный I2C сервис для ESP-IDF, предоставляющий очередь команд I2C для работы с несколькими устройствами на одной шине без блокировок.

## **Архитектура**
```
[Драйвер устройства] → [Очередь I2C] → [Задача I2C] → [Физическая шина I2C]
         ↑                    ↑              ↑
    I2C_Device_Send()     xQueueSend()   i2c_transmit_task()
```

## **API**

### **Инициализация I2C хоста**
```c
void Init_I2C_Service(i2c_port_t port, const char* name, int sda_pin, int scl_pin, uint32_t clock_hz);
```
**Параметры:**
- `port`: I2C порт (I2C_NUM_0, I2C_NUM_1, I2C_NUM_2)
- `name`: Имя для логирования (макс. 3 хоста)
- `sda_pin`: GPIO для SDA
- `scl_pin`: GPIO для SCL
- `clock_hz`: Скорость шины (100000, 400000 и т.д.)

**Особенности:**
- Автоматически включает внутренние pull-up резисторы
- Игнорирует короткие помехи (glitch_ignore_cnt = 7)
- Не позволяет повторно инициализировать тот же порт

### **Регистрация I2C устройства**
```c
i2c_master_dev_handle_t I2C_Register_Device(i2c_port_t port, const char* device_name, 
                                            uint8_t device_address, uint32_t device_speed_hz);
```
**Параметры:**
- `port`: Порт I2C хоста
- `device_name`: Имя устройства для логирования (макс. 10 устройств)
- `device_address`: 7-битный адрес I2C устройства
- `device_speed_hz`: Индивидуальная скорость устройства (может отличаться от скорости шины)

**Возвращает:**
- Дескриптор устройства для использования в `I2C_Device_Send()`
- `NULL` при ошибке

### **Отправка I2C пакета**
```c
esp_err_t I2C_Device_Send(i2c_master_dev_handle_t dev_handle, i2c_packet_t* packet);
```

**Структура пакета:**
```c
typedef struct {
    i2c_master_dev_handle_t dev_handle;    /* Заполняется сервисом */
    uint8_t*                write_buffer;  /* NULL если только чтение */
    size_t                  write_size;    /* Размер буфера записи */
    uint8_t*                read_buffer;   /* NULL если только запись */
    size_t                  read_size;     /* Размер буфера чтения */
    TickType_t              timeout_ticks; /* 0 = DEFAULT_I2C_TIMEOUT (1000 мс) */
    SemaphoreHandle_t       semaphore;     /* Binary semaphore для синхронизации */
} i2c_packet_t;
```

## **Использование**

### **Пример: Инициализация и отправка команды**
```c
#include "i2c_service.h"

void init_i2c(void) {
    /* 1. Инициализация I2C хоста */
    Init_I2C_Service(I2C_NUM_0, "Main_I2C", 21, 22, 100000);
    
    /* 2. Регистрация устройства */
    i2c_master_dev_handle_t dev = I2C_Register_Device(
        I2C_NUM_0, "SGP41", 0x59, 100000);
    
    /* 3. Отправка команды с ожиданием */
    uint8_t cmd[] = {0x26, 0x12};
    SemaphoreHandle_t sem = xSemaphoreCreateBinary();
    
    i2c_packet_t packet = {
        .write_buffer = cmd,
        .write_size = sizeof(cmd),
        .read_buffer = NULL,
        .read_size = 0,
        .timeout_ticks = pdMS_TO_TICKS(500),
        .semaphore = sem
    };
    
    esp_err_t ret = I2C_Device_Send(dev, &packet);
    if(ret == ESP_OK) {
        xSemaphoreTake(sem, portMAX_DELAY);
    }
    
    vSemaphoreDelete(sem);
}
```

### **Пример: Чтение данных**
```c
/* Чтение 6 байт с устройства */
uint8_t rx_buffer[6];
SemaphoreHandle_t sem = xSemaphoreCreateBinary();

i2c_packet_t packet = {
    .write_buffer = NULL,
    .write_size = 0,
    .read_buffer = rx_buffer,
    .read_size = sizeof(rx_buffer),
    .timeout_ticks = 0, /* Использует DEFAULT_I2C_TIMEOUT */
    .semaphore = sem
};

I2C_Device_Send(dev_handle, &packet);
xSemaphoreTake(sem, portMAX_DELAY);
/* Данные в rx_buffer */
```

### **Пример: Запись + Чтение (транзакция)**
```c
/* Запись команды, затем чтение ответа */
uint8_t tx_cmd[] = {0x00, 0x01};
uint8_t rx_data[4];
SemaphoreHandle_t sem = xSemaphoreCreateBinary();

i2c_packet_t packet = {
    .write_buffer = tx_cmd,
    .write_size = sizeof(tx_cmd),
    .read_buffer = rx_data,
    .read_buffer = sizeof(rx_data),
    .timeout_ticks = pdMS_TO_TICKS(1000),
    .semaphore = sem
};

I2C_Device_Send(dev_handle, &packet);
xSemaphoreTake(sem, portMAX_DELAY);
```

## **Конфигурация**

### **Лимиты (изменяются в i2c_service.c):**
```c
#define MAX_I2C_PORTS       3     /* Макс. количество I2C шин */
#define I2C_QUEUE_SIZE      20    /* Размер очереди команд на шину */
#define I2C_TASK_STACK      4096  /* Стек задачи I2C */
#define I2C_TASK_PRIO       10    /* Приоритет задачи */
#define DEFAULT_I2C_TIMEOUT 1000  /* Таймаут по умолчанию (мс) */
```

### **Регистрация устройств:**
- Максимум 10 устройств на все шины
- Каждое устройство запоминается для поиска по дескриптору

## **Обработка ошибок**
**Коды возврата `I2C_Device_Send()`:**
- `ESP_OK`: Пакет добавлен в очередь
- `ESP_ERR_NOT_FOUND`: Устройство не зарегистрировано
- `ESP_ERR_INVALID_ARG`: Не указаны буферы
- `ESP_ERR_TIMEOUT`: Очередь переполнена (100 мс timeout)

**Ошибки в задаче I2C:**
- Логируются с текстовым описанием (`esp_err_to_name()`)
- Не влияют на работу сервиса (следующий пакет обрабатывается)

## **Требования к драйверам устройств**
1. **Семафоры:** Обязательно создавать/удалять семафор для каждой транзакции
2. **Таймауты:** Указывать явно или использовать 0 для значения по умолчанию
3. **Буферы:** Должны оставаться валидными до получения семафора
4. **Дескрипторы:** Сохранять дескриптор устройства после регистрации

## **Производительность**
- **Асинхронность:** Не блокирует вызывающий поток
- **Очередь:** 20 команд на шину, FIFO
- **Таймаут очереди:** 100 мс при переполнении
- **Приоритет задачи:** 10 (настраивается)

## **Ограничения**
1. **Один обработчик на шину:** Все устройства на шине обрабатываются одной задачей
2. **Статические буферы:** Максимум 3 шины и 10 устройств
3. **Нет повторных попыток:** При ошибке I2C транзакция завершается с ошибкой
4. **Только master режим:** Только master-устройство (нет slave режима)
