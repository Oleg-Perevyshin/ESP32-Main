# GPO — Драйвер дискретных выходов

## Назначение
Управление выходами (реле, клапаны, свет) с автоматическим выключением по таймауту, сохранением в NVS и WebSocket-уведомлениями.

## Архитектура
- Одна задача (приоритет 5, фиксированный период 100 мс через `vTaskDelayUntil`)
- На канал: два ключа в NVS — `<key>` (состояние, uint8_t) и `<key>Del` (таймаут в секундах, uint32_t)
- По таймауту состояние сбрасывается в 0, NVS обновляется
- При каждом изменении состояния — WebSocket

## API

```c
typedef struct {
    gpio_num_t  pin;           /* Номер пина */
    const char* config_key;    /* Полный ключ, например "GPO.R1" */
    uint8_t     active_level;  /* 0 или 1 — уровень логической 1 = ВКЛ */
    uint8_t     default_state; /* 0/1 при первом запуске */
    uint32_t    default_delay; /* Таймаут в секундах, 0 = без таймаута */
} gpo_config_t;

void Init_GPO_Config(const char* group_name, const gpo_config_t* configs);
```

## Пример

```c
static const gpo_config_t gpo_configs[] = {
    {.pin = GPIO_NUM_5, .config_key = "GPO.R1", .active_level = 0, .default_state = 0, .default_delay = 0},
    {GPIO_NUM_NC, NULL, 0, 0, 0}  /* Обязательный терминатор */
};

Init_GPO_Config("GPO", gpo_configs);

/* Управление */
uint8_t* state = GetConfigParam("GPO.R1");
*state = 1;  /* ВКЛ */

uint32_t* delay = GetConfigParam("GPO.R1Del");
*delay = 10;   /* Выключится через 10 секунд */
```

## Особенности
- `active_level = 0` инвертирует логику (низкий уровень = ВКЛ)
- Таймаут автоматически записывает 0 в состояние и отправляет WebSocket
- Сохранение в NVS через `Config_Save_NVS("GPO")`