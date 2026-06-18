# GPI — Драйвер дискретных входов

## Назначение
Чтение цифровых (с антидребезгом) и аналоговых входов с сохранением последнего значения в NVS и WebSocket-уведомлениями.

## Архитектура
- Одна задача (приоритет 5, фиксированный период 100 мс через `vTaskDelayUntil`)
- На канал: один ключ в NVS — `<key>` (uint8_t)
- Цифровые: антидребезг 50 мс, значение 0/1
- Аналоговые: 12 бит raw → 8 бит (0-255)
- При каждом изменении — WebSocket

## API

```c
typedef enum { 
    DIGITAL = 0, 
    ANALOG = 1 
} gpi_type_t;

typedef enum { 
    PULL_NONE = 0, 
    PULL_UP = 1, 
    PULL_DOWN = 2,
    PULL_UPDOWN = 3
} gpi_pull_t;

typedef struct {
    gpio_num_t  pin;         /* Номер пина */
    const char* config_key;  /* Полный ключ, например "GPI.R1" */
    uint8_t     input_type;  /* DIGITAL / ANALOG */
    gpi_pull_t  pull_mode;   /* Подтяжка */
    uint16_t    adc_atten;   /* Для аналоговых: ADC_ATTEN_DB_0/2_5/6/12 */
} gpi_config_t;

void Init_GPI_Config(const char* group_name, const gpi_config_t* configs);
```

## Пример

```c
static const gpi_config_t gpi_configs[] = {
    {.pin = GPIO_NUM_34, .config_key = "GPI.R1", .input_type = DIGITAL, .pull_mode = PULL_UP, .adc_atten = 0},
    {.pin = GPIO_NUM_35, .config_key = "GPI.A1", .input_type = ANALOG,  .pull_mode = PULL_NONE, .adc_atten = ADC_ATTEN_DB_12},
    {GPIO_NUM_NC, NULL, 0, 0, 0}  /* Обязательный терминатор */
};

Init_GPI_Config("GPI", gpi_configs);

/* Чтение */
uint8_t* val = GetConfigParam("GPI.R1");
```

## Особенности
- При первом запуске значение инициализируется 0
- Аналоговые значения: 0-255 (raw ADC >> 4)
- Предпочтительнее использовать ADC1 (GPIO32-39). ADC2 конфликтует с Wi-Fi