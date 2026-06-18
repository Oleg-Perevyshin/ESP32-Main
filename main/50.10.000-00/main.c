/* main/50.10.000-00/main.c */
/* Проект расчитан на экран Waveshare ESP32-S3-Touch-LCD-7 */
/* https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-7 */
#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_err.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_lcd_touch_gt911.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "api_service.h"
#include "config_service.h"
#include "dictionary.h"
#include "file_system.h"
#include "gp_out.h"
#include "http_service.h"
#include "status_led.h"
#include "system_console.h"
#include "ui/ui.h"
#include "ui/vars.h"
#include "update_service.h"
#include "wifi_service.h"


/* ********************************************************** */
/* Интеграция содержимого файлов в прошивку */
extern const char web_ui_yaml_gz_start[] asm("_binary_web_ui_yaml_gz_start");
extern const char web_ui_yaml_gz_end[] asm("_binary_web_ui_yaml_gz_end");

/* Обертка для ui_tick с правильной сигнатурой для LVGL */
static void ui_tick_wrapper(lv_timer_t* timer) {
  (void) timer;
  ui_tick();
}

/* Внешние глобальные конфиги */
extern main_cfg_t mcfg;

/* Параметры задачи LVGL */
#define LVGL_PORT_TASK_CORE         1        /* Номер ядра CPU для задачи LVGL (-1 = любое ядро) */
#define LVGL_PORT_TASK_PRIORITY     6        /* Приоритет задачи LVGL (0-25, выше = важнее) */
#define LVGL_PORT_TASK_STACK_SIZE   8 * 1024 /* Размер стека задачи LVGL в байтах (8 КБ) */
#define LVGL_PORT_TICK_PERIOD_MS    5        /* Период системного тика LVGL в миллисекундах */
#define LVGL_PORT_TASK_MAX_DELAY_MS 100      /* Максимальная задержка задачи LVGL в миллисекундах */

/* I2C конфигурация (общая шина для CH422G и GT911) */
#define I2C_MASTER_NUM              0          /* Номер I2C контроллера (0 или 1) */
#define I2C_MASTER_SDA_IO           GPIO_NUM_8 /* Номер GPIO для линии данных SDA */
#define I2C_MASTER_SCL_IO           GPIO_NUM_9 /* Номер GPIO для линии тактирования SCL */
#define I2C_MASTER_FREQ_HZ          400000     /* Частота тактирования I2C в герцах (400 кГц = стандартный режим) */
#define I2C_MASTER_TIMEOUT_MS       1000       /* Таймаут операций на шине I2C в миллисекундах */
/* GT911 параметры */
#define GT911_H_RES                 800        /* Разрешение по горизонтали (пикселей) */
#define GT911_V_RES                 480        /* Разрешение по вертикали (пикселей) */
#define GT911_I2C_ADDR              0x5D       /* I2C адрес контроллера сенсорной панели GT911 */
#define GT911_INT                   GPIO_NUM_4 /* GPIO4 используется для прерываний от тачскрина GT911 */
/* CH422G параметры */
#define CH422G_MODE_ADDR            0x24 /* Адрес для установки режима */
#define CH422G_CTRL_ADDR            0x38 /* Адрес для управления выходами */
/* Команды CH422G */
#define CH422G_CMD_MODE_OUT         0x01 /* Установить все пины на выход */
#define CH422G_CMD_TP_RST_LOW       0x2C /* Сброс тачскрина (низкий уровень) */
#define CH422G_CMD_TP_RST_HIGH      0x2E /* Сброс тачскрина (высокий уровень) */
#define CH422G_CMD_BL_ON            0x1E /* Включить подсветку */
#define CH422G_CMD_BL_OFF           0x1A /* Выключить подсветку */
/* Пины CH422G (согласно схеме Waveshare) */
#define CH422G_IO_TP_RST            1 /* EXIO1 - Сброс тачскрина */
#define CH422G_IO_BL_EN             2 /* EXIO2 - Подсветка LCD */
#define CH422G_IO_LCD_RST           3 /* EXIO3 - Сброс LCD */
#define CH422G_IO_SD_CS             4 /* EXIO4 - SDCS SD карты */
#define CH422G_IO_USB_CAN_SEL       5 /* EXIO5 - выбор USB/CAN */
#define CH422G_IO_LCD_VDD_EN        6 /* EXIO6 - LCD_VDD_EN */

/* RGB-интерфейс (Waveshare ESP32-S3-Touch-LCD-7) */
#define LCD_PCLK_HZ                 16 * 1000 * 1000 /* Частота пиксельного тактового сигнала (16 МГц) */
#define LCD_H_RES                   800              /* Разрешение по горизонтали (пикселей) */
#define LCD_V_RES                   480              /* Разрешение по вертикали (пикселей) */
#define LCD_HBP                     8
#define LCD_HFP                     8
#define LCD_HSYNC_WIDTH             4
#define LCD_VBP                     8
#define LCD_VFP                     8
#define LCD_VSYNC_WIDTH             4
#define LCD_RGB_BUFFER_NUMS         2 /* Количество кадровых буферов RGB */
#define LCD_RGB_BOUNCE_BUFFER_SIZE  10 * LCD_H_RES
/* Определение пинов RGB-интерфейса согласно документации Waveshare */
#define LCD_RGB_GPIO_HSYNC          GPIO_NUM_46 /* GPIO для сигнала горизонтальной синхронизации (HSYNC) */
#define LCD_RGB_GPIO_VSYNC          GPIO_NUM_3  /* GPIO для сигнала вертикальной синхронизации (VSYNC) */
#define LCD_RGB_GPIO_DE             GPIO_NUM_5  /* GPIO для сигнала разрешения данных (Data Enable) */
#define LCD_RGB_GPIO_PCLK           GPIO_NUM_7  /* GPIO для тактового сигнала пикселей (Pixel Clock) */
#define LCD_RGB_GPIO_DISP           GPIO_NUM_NC /* GPIO для включения дисплея (Not Connected - не используется) */

static const gpio_num_t LCD_RGB_DATA_GPIO[] = {
    GPIO_NUM_14, GPIO_NUM_38, GPIO_NUM_18, GPIO_NUM_17, GPIO_NUM_10, GPIO_NUM_39, GPIO_NUM_0,  GPIO_NUM_45,
    GPIO_NUM_48, GPIO_NUM_47, GPIO_NUM_21, GPIO_NUM_1,  GPIO_NUM_2,  GPIO_NUM_42, GPIO_NUM_41, GPIO_NUM_40,
};

static i2c_master_bus_handle_t g_i2c_bus_handle  = NULL;
static esp_lcd_touch_handle_t  g_tp_handle       = NULL;
static esp_lcd_panel_handle_t  g_panel_handle    = NULL;

/* ========== CH422G драйвер ========== */
static i2c_master_dev_handle_t g_ch422g_mode_dev = NULL;
static i2c_master_dev_handle_t g_ch422g_ctrl_dev = NULL;

static esp_err_t ch422g_init(i2c_master_bus_handle_t bus) {
  esp_err_t ret;

  /* Устройство для установки режима (адрес 0x24) */
  i2c_device_config_t mode_dev_config = {
      .dev_addr_length = I2C_ADDR_BIT_LEN_7,
      .device_address  = CH422G_MODE_ADDR,
      .scl_speed_hz    = I2C_MASTER_FREQ_HZ,
  };
  ret = i2c_master_bus_add_device(bus, &mode_dev_config, &g_ch422g_mode_dev);
  if(ret != ESP_OK) {
    SC_LOG_E("CH422G", "Mode device add failed: %s", esp_err_to_name(ret));
    return ret;
  }

  /* Устройство для управления выходами (адрес 0x38) */
  i2c_device_config_t ctrl_dev_config = {
      .dev_addr_length = I2C_ADDR_BIT_LEN_7,
      .device_address  = CH422G_CTRL_ADDR,
      .scl_speed_hz    = I2C_MASTER_FREQ_HZ,
  };
  ret = i2c_master_bus_add_device(bus, &ctrl_dev_config, &g_ch422g_ctrl_dev);
  if(ret != ESP_OK) {
    SC_LOG_E("CH422G", "Control device add failed: %s", esp_err_to_name(ret));
    return ret;
  }

  /* Установка режима: все пины на выход */
  uint8_t mode_cmd = CH422G_CMD_MODE_OUT;
  ret              = i2c_master_transmit(g_ch422g_mode_dev, &mode_cmd, 1, pdMS_TO_TICKS(100));
  if(ret != ESP_OK) {
    SC_LOG_E("CH422G", "Mode set failed: %s", esp_err_to_name(ret));
    return ret;
  }

  SC_LOG_I("CH422G", "Initialized");
  return ESP_OK;
}

static esp_err_t ch422g_send_command(uint8_t cmd) { return i2c_master_transmit(g_ch422g_ctrl_dev, &cmd, 1, pdMS_TO_TICKS(100)); }

static void ch422g_touch_reset(void) {
  ch422g_send_command(CH422G_CMD_TP_RST_LOW);
  vTaskDelay(pdMS_TO_TICKS(100));
  ch422g_send_command(CH422G_CMD_TP_RST_HIGH);
  vTaskDelay(pdMS_TO_TICKS(200));
  SC_LOG_I("CH422G", "Touch reset completed");
}

static void ch422g_backlight_set(bool on) {
  if(on) {
    ch422g_send_command(CH422G_CMD_BL_ON);
  } else {
    ch422g_send_command(CH422G_CMD_BL_OFF);
  }
  SC_LOG_I("LCD Backlight", "%s", on ? "On" : "Off");
}


/* ========== Трансформация координат ========== */
static void transform_touch_coords(esp_lcd_touch_handle_t tp, uint16_t* x, uint16_t* y, uint16_t* strength, uint8_t* point_num,
                                   uint8_t max_point_num) {
  (void) tp;
  (void) strength;
  (void) max_point_num;
  for(uint8_t i = 0; i < *point_num; i++) {
    if(x) x[i] = (x[i] * LCD_H_RES) / GT911_H_RES;
    if(y) y[i] = (y[i] * LCD_V_RES) / GT911_V_RES;
    if(x && x[i] >= LCD_H_RES) x[i] = LCD_H_RES - 1;
    if(y && y[i] >= LCD_V_RES) y[i] = LCD_V_RES - 1;
  }
}


/* ========== Инициализация дисплея ========== */
esp_err_t rgb_lcd_init() {
  esp_err_t result = ESP_FAIL;

  /* Проверка PSRAM */
  if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) == 0) {
    SC_LOG_E("Init LCD", "PSRAM Not Available");
    return ESP_ERR_NO_MEM;
  }
  SC_LOG_I("Init LCD", "PSRAM Available: %d Bytes", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

  /* Инициализация I2C шины */
  i2c_master_bus_config_t i2c_bus_config = {
      .i2c_port                     = I2C_MASTER_NUM,
      .sda_io_num                   = I2C_MASTER_SDA_IO,
      .scl_io_num                   = I2C_MASTER_SCL_IO,
      .clk_source                   = I2C_CLK_SRC_DEFAULT,
      .glitch_ignore_cnt            = 7,
      .flags.enable_internal_pullup = true,
  };
  result = i2c_new_master_bus(&i2c_bus_config, &g_i2c_bus_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "I2C Bus Init Failed: %s", esp_err_to_name(result));
    return result;
  }

  /* Инициализация CH422G */
  result = ch422g_init(g_i2c_bus_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "CH422G Init Failed");
    return result;
  }

  /* Сброс GT911 через CH422G */
  ch422g_touch_reset();

  /* Конфигурация Touch IO */
  esp_lcd_panel_io_handle_t     tp_io_handle = NULL;
  esp_lcd_panel_io_i2c_config_t tp_io_config = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
  tp_io_config.dev_addr                      = GT911_I2C_ADDR;
  tp_io_config.scl_speed_hz                  = I2C_MASTER_FREQ_HZ;
  result                                     = esp_lcd_new_panel_io_i2c(g_i2c_bus_handle, &tp_io_config, &tp_io_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "Touch IO Create Failed: %s", esp_err_to_name(result));
    return result;
  }

  /* Инициализация LVGL Port */
  const lvgl_port_cfg_t lvgl_cfg = {
      .task_affinity     = LVGL_PORT_TASK_CORE,
      .task_priority     = LVGL_PORT_TASK_PRIORITY,
      .task_stack        = LVGL_PORT_TASK_STACK_SIZE,
      .timer_period_ms   = LVGL_PORT_TICK_PERIOD_MS,
      .task_max_sleep_ms = LVGL_PORT_TASK_MAX_DELAY_MS,
      .task_stack_caps   = MALLOC_CAP_DEFAULT,
  };
  result = lvgl_port_init(&lvgl_cfg);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "LVGL Port Init Failed: %s", esp_err_to_name(result));
    return result;
  }

  /* Конфигурация RGB панели */
  esp_lcd_rgb_panel_config_t panel_config = {
      .clk_src = LCD_CLK_SRC_DEFAULT,
      .timings =
          {
              .pclk_hz           = LCD_PCLK_HZ,
              .h_res             = LCD_H_RES,
              .v_res             = LCD_V_RES,
              .hsync_back_porch  = LCD_HBP,
              .hsync_front_porch = LCD_HFP,
              .hsync_pulse_width = LCD_HSYNC_WIDTH,
              .vsync_back_porch  = LCD_VBP,
              .vsync_front_porch = LCD_VFP,
              .vsync_pulse_width = LCD_VSYNC_WIDTH,
              .flags             = {.pclk_active_neg = true},
          },
      .data_width            = 16,
      .num_fbs               = LCD_RGB_BUFFER_NUMS,
      .bounce_buffer_size_px = 0,
      // .bounce_buffer_size_px = LCD_RGB_BOUNCE_BUFFER_SIZE,
      .dma_burst_size        = 64,
      .hsync_gpio_num        = LCD_RGB_GPIO_HSYNC,
      .vsync_gpio_num        = LCD_RGB_GPIO_VSYNC,
      .de_gpio_num           = LCD_RGB_GPIO_DE,
      .pclk_gpio_num         = LCD_RGB_GPIO_PCLK,
      .disp_gpio_num         = LCD_RGB_GPIO_DISP,
      .data_gpio_nums        = {LCD_RGB_DATA_GPIO[0], LCD_RGB_DATA_GPIO[1], LCD_RGB_DATA_GPIO[2], LCD_RGB_DATA_GPIO[3], LCD_RGB_DATA_GPIO[4],
                                LCD_RGB_DATA_GPIO[5], LCD_RGB_DATA_GPIO[6], LCD_RGB_DATA_GPIO[7], LCD_RGB_DATA_GPIO[8], LCD_RGB_DATA_GPIO[9],
                                LCD_RGB_DATA_GPIO[10], LCD_RGB_DATA_GPIO[11], LCD_RGB_DATA_GPIO[12], LCD_RGB_DATA_GPIO[13], LCD_RGB_DATA_GPIO[14],
                                LCD_RGB_DATA_GPIO[15]},
      .flags                 = {.fb_in_psram = true},
  };
  result = esp_lcd_new_rgb_panel(&panel_config, &g_panel_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "RGB Panel Create Failed: %s", esp_err_to_name(result));
    return result;
  }

  result = esp_lcd_panel_init(g_panel_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "RGB Panel Init Failed: %s", esp_err_to_name(result));
    return result;
  }

  /* Регистрация дисплея в LVGL */
  lvgl_port_display_cfg_t disp_cfg = {
      .panel_handle  = g_panel_handle,
      .hres          = LCD_H_RES,
      .vres          = LCD_V_RES,
      .buffer_size   = LCD_H_RES * LCD_V_RES,
      .double_buffer = true,
      .color_format  = LV_COLOR_FORMAT_RGB565,
  };
  lvgl_port_display_rgb_cfg_t rgb_cfg = {0};
  lv_display_t*               disp    = lvgl_port_add_disp_rgb(&disp_cfg, &rgb_cfg);
  if(disp == NULL) {
    SC_LOG_E("Init LCD", "Display Registration Failed");
    return ESP_FAIL;
  }
  lv_display_set_resolution(disp, LCD_H_RES, LCD_V_RES);

  /* Конфигурация Touch */
  esp_lcd_touch_config_t tp_cfg = {
      .x_max               = GT911_H_RES,
      .y_max               = GT911_V_RES,
      .rst_gpio_num        = GPIO_NUM_NC,
      .int_gpio_num        = GT911_INT,
      .levels              = {.reset = 0, .interrupt = 0},
      .flags               = {0},
      .process_coordinates = transform_touch_coords,
  };
  result = esp_lcd_touch_new_i2c_gt911(tp_io_handle, &tp_cfg, &g_tp_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "Touch Controller Init Failed: %s", esp_err_to_name(result));
    return result;
  }

  /* Регистрация touch как input device */
  const lvgl_port_touch_cfg_t touch_cfg = {
      .disp   = disp,
      .handle = g_tp_handle,
  };
  lv_indev_t* touch_indev = lvgl_port_add_touch(&touch_cfg);
  if(touch_indev == NULL) {
    SC_LOG_E("Init LCD", "Touch Device Registration Failed");
    return ESP_FAIL;
  }

  ch422g_backlight_set(true);
  vTaskDelay(pdMS_TO_TICKS(100));

  SC_LOG_I("Init LCD", "");
  return ESP_OK;
}


/* ========== Настройки STA ========== */
const char* get_var_sta_ssid() { return mcfg.StaSSID; }
void        set_var_sta_ssid(const char* value) { strlcpy(mcfg.StaSSID, value, sizeof(mcfg.StaSSID)); }
const char* get_var_sta_psk() { return mcfg.StaPSK; }
void        set_var_sta_psk(const char* value) { strlcpy(mcfg.StaPSK, value, sizeof(mcfg.StaPSK)); }
bool        get_var_is_dhcp() { return mcfg.IPMode != 1; }
void        set_var_is_dhcp(bool value) { mcfg.IPMode = value ? 1 : 0; }
const char* get_var_sta_ip() { return mcfg.StaIP; }
void        set_var_sta_ip(const char* value) { strlcpy(mcfg.StaIP, value, sizeof(mcfg.StaIP)); }
const char* get_var_sta_ms() { return mcfg.StaMS; }
void        set_var_sta_ms(const char* value) { strlcpy(mcfg.StaMS, value, sizeof(mcfg.StaMS)); }
const char* get_var_sta_gw() { return mcfg.StaGW; }
void        set_var_sta_gw(const char* value) { strlcpy(mcfg.StaGW, value, sizeof(mcfg.StaGW)); }

/* ========== Настройки AP ========== */
const char* get_var_ap_ssid() { return mcfg.ApSSID; }
void        set_var_ap_ssid(const char* value) { strlcpy(mcfg.ApSSID, value, sizeof(mcfg.ApSSID)); }
const char* get_var_ap_psk() { return mcfg.ApPSK; }
void        set_var_ap_psk(const char* value) { strlcpy(mcfg.ApPSK, value, sizeof(mcfg.ApPSK)); }
const char* get_var_ap_ip() { return mcfg.ApIP; }
void        set_var_ap_ip(const char* value) { strlcpy(mcfg.ApIP, value, sizeof(mcfg.ApIP)); }
const char* get_var_ap_ms() { return mcfg.ApMS; }
void        set_var_ap_ms(const char* value) { strlcpy(mcfg.ApMS, value, sizeof(mcfg.ApMS)); }
const char* get_var_ap_gw() { return mcfg.ApGW; }
void        set_var_ap_gw(const char* value) { strlcpy(mcfg.ApGW, value, sizeof(mcfg.ApGW)); }



/* ********************************************************** */
/* Главные параметры продукта */
static const config_params_t cfg = {
    .cat_dev_id              = "50.10.000-00",
    .dev_fw                  = 1,
    .model_description       = "POE-Device for IoT",
    .server_domain           = "cloud.poe-gw.keenetic.pro",
    .manufacturer            = "DevCloud",
    .manufacturer_url        = "https://cloud.poe-gw.keenetic.pro/",
    .device_url              = "https://cloud.poe-gw.keenetic.pro/products/50.10.000-00",
    .system_user             = "system_root",
    .system_password         = "system_password",
    .server_certificate_path = "/storage/Certificate.pem",
    .backup_config_path      = "/storage/BackupConfig.json",
};

/* Инициализация устройства */
void app_main(void) {
  vTaskDelay(pdMS_TO_TICKS(2500));       /* Стартовая задержка перед запуском приложения */
  Init_DefaultEventLoop();               /* Создаём системный цикл событий */

  Init_SC_Tx(SC_IFACE_UART);             /* Инициализация системной консоли (передатчик) */
  Init_SC_Rx(SC_IFACE_UART, 11, 4096);   /* Инициализация системной консоли (приемник) */

  Init_Status_Led(GPIO_NUM_13, 1, true); /* Инициализация светодиода СТАТУС */

  Init_Config_Service(&cfg);             /* Инициализация сервиса конфигураций и регистрация общих настроек */

  Init_API_EventGroup();                 /* Создание группы событий для API */
  Init_File_System();                    /* Инициализация файловой системы */
  Init_WiFi_Service(5, 5120);            /* Инициализация WiFi */
  Init_UDP_Service(8, 4096);             /* Инициализация сервиса UDP */
  Init_HTTP_Server(6, 2048);             /* Инициализация HTTP сервера */
  Init_HTTP_Client();                    /* Инициализация HTTP клиента и Web Socket */
  Init_Update_Service();                 /* Инициализация OTA менеджера */

  if(rgb_lcd_init() != ESP_OK) {
    vTaskDelay(pdMS_TO_TICKS(10000));
    Restart_Device();
  }

  if(lvgl_port_lock(-1)) {
    ui_init();
    lv_timer_create(ui_tick_wrapper, 10, NULL);
    lvgl_port_unlock();
  }

  SC_LOG_I("App Started", "");
}
