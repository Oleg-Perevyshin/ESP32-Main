/* main/50.00.000-00/main.c */
/* Проект для экрана Sunton ESP32-8048S043 */
#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_err.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_idf_version.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_lcd_touch_gt911.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/semphr.h>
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
  (void) timer; /* Подавление предупреждения о неиспользуемом параметре */
  ui_tick();
}

/* Внешние глобальные конфиги */
extern main_cfg_t mcfg;

/* ********************************************************** */
static i2c_master_bus_handle_t g_i2c_bus_handle = NULL;

/* Параметры задачи LVGL */
#define LVGL_PORT_TASK_CORE         1
#define LVGL_PORT_TASK_PRIORITY     6
#define LVGL_PORT_TASK_STACK_SIZE   8 * 1024
#define LVGL_PORT_TICK_PERIOD_MS    5
#define LVGL_PORT_TASK_MAX_DELAY_MS 50
/* Конфигурация для GT911 */
#define I2C_MASTER_NUM              (0)
#define I2C_MASTER_SDA_IO           GPIO_NUM_19
#define I2C_MASTER_SCL_IO           GPIO_NUM_20
#define I2C_MASTER_FREQ_HZ          400000
#define I2C_MASTER_TIMEOUT_MS       1000
#define GT911_H_RES                 480
#define GT911_V_RES                 272
#define GT911_I2C_ADDR              0x5D
#define GT911_RST                   GPIO_NUM_38
#define GT911_INT                   GPIO_NUM_NC
/* Параметры и определение пинов RGB-интерфейса (Sunton ESP32-8048S043) */
#define LCD_PCLK_HZ                 16 * 1000 * 1000
#define LCD_H_RES                   800
#define LCD_V_RES                   480
#define LCD_HBP                     8 /* Horizontal Back Porch 8 */
#define LCD_HFP                     8 /* Horizontal Front Porch 8 */
#define LCD_HSYNC_WIDTH             4 /* HSYNC pulse width 4 */
#define LCD_VBP                     8 /* Vertical Back Porch 8 */
#define LCD_VFP                     8 /* Vertical Front Porch 8 */
#define LCD_VSYNC_WIDTH             4 /* VSYNC pulse width 4 */
#define LCD_RGB_BOUNCE_BUFFER_SIZE  2 * LCD_H_RES
#define LCD_RGB_BUFFER_NUMS         2
#define LCD_RGB_GPIO_HSYNC          GPIO_NUM_39
#define LCD_RGB_GPIO_VSYNC          GPIO_NUM_41
#define LCD_RGB_GPIO_DE             GPIO_NUM_40
#define LCD_RGB_GPIO_PCLK           GPIO_NUM_42
#define LCD_RGB_GPIO_DISP           GPIO_NUM_NC
#define LCD_BACKLIGHT_GPIO          GPIO_NUM_2
static const gpio_num_t LCD_RGB_DATA_GPIO[] = {
    GPIO_NUM_8,  GPIO_NUM_3,  GPIO_NUM_46, GPIO_NUM_9,  GPIO_NUM_1,  GPIO_NUM_5,  GPIO_NUM_6,  GPIO_NUM_7,
    GPIO_NUM_15, GPIO_NUM_16, GPIO_NUM_4,  GPIO_NUM_45, GPIO_NUM_48, GPIO_NUM_47, GPIO_NUM_21, GPIO_NUM_14,
};

/* Глобальные переменные */
static esp_lcd_touch_handle_t g_tp_handle = NULL;

/* Трансформация координат Touch панели под размер экрана */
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

/* Инициализация дисплея и Touch панели */
esp_err_t rgb_lcd_init() {
  esp_err_t result = ESP_FAIL;

  /* Проверка PSRAM */
  if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) == 0) {
    SC_LOG_E("Init LCD", "PSRAM Not Init Or Not Available");
    return ESP_ERR_NO_MEM;
  }
  SC_LOG_D("Init LCD", "PSRAM Available: %d bytes", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

  /* Инициализация I2C для тачскрина */
  i2c_master_bus_config_t i2c_bus_config = {
      .i2c_port                     = I2C_MASTER_NUM,
      .sda_io_num                   = I2C_MASTER_SDA_IO,
      .scl_io_num                   = I2C_MASTER_SCL_IO,
      .clk_source                   = I2C_CLK_SRC_DEFAULT,
      .glitch_ignore_cnt            = 7,
      .flags.enable_internal_pullup = true,
  };
  i2c_master_bus_handle_t bus_handle;
  result = i2c_new_master_bus(&i2c_bus_config, &bus_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "I2C Master Bus Init Failed: %s", esp_err_to_name(result));
    return result;
  }
  g_i2c_bus_handle = bus_handle;

  /* Сброс GT911 */
  if(GT911_RST != GPIO_NUM_NC) {
    gpio_config_t rst_conf = {
        .pin_bit_mask = (1ULL << GT911_RST),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&rst_conf);
    gpio_set_level(GT911_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(GT911_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  /* Конфигурация touch для lvgl_port */
  esp_lcd_panel_io_handle_t     tp_io_handle = NULL;
  esp_lcd_panel_io_i2c_config_t tp_io_config = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
  tp_io_config.dev_addr                      = GT911_I2C_ADDR;
  tp_io_config.scl_speed_hz                  = I2C_MASTER_FREQ_HZ;
  result                                     = esp_lcd_new_panel_io_i2c(bus_handle, &tp_io_config, &tp_io_handle);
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
    SC_LOG_E("Init LCD", "Init LVGL Port Failed: %s", esp_err_to_name(result));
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
              .flags = {.hsync_idle_low = false, .vsync_idle_low = false, .de_idle_high = false, .pclk_active_neg = true, .pclk_idle_high = false},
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
      .flags = {.disp_active_low = 0, .refresh_on_demand = 0, .fb_in_psram = true, .double_fb = true, .no_fb = 0, .bb_invalidate_cache = 0},
  };

  esp_lcd_panel_handle_t panel_handle = NULL;
  result                              = esp_lcd_new_rgb_panel(&panel_config, &panel_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "RGB Panel Create Failed: %s", esp_err_to_name(result));
    return result;
  }

  result = esp_lcd_panel_init(panel_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "Init RGB Panel Failed: %s", esp_err_to_name(result));
    return result;
  }

  /* Конфигурация дисплея для lvgl_port */
  lvgl_port_display_cfg_t disp_cfg = {
      .panel_handle  = panel_handle,
      .hres          = LCD_H_RES,
      .vres          = LCD_V_RES,
      .buffer_size   = LCD_H_RES * LCD_V_RES,
      .double_buffer = true,
      .color_format  = LV_COLOR_FORMAT_RGB565,
  };
  lvgl_port_display_rgb_cfg_t rgb_cfg = {.flags.avoid_tearing = false, .flags.bb_mode = false};
  lv_display_t*               disp    = lvgl_port_add_disp_rgb(&disp_cfg, &rgb_cfg);
  if(disp == NULL) {
    SC_LOG_E("Init LCD", "Display Registration Failed");
    return ESP_FAIL;
  }
  lv_display_set_resolution(disp, LCD_H_RES, LCD_V_RES);

  /* Регистрация Touch панели через lvgl_port */
  esp_lcd_touch_config_t tp_cfg = {
      .x_max               = GT911_H_RES,
      .y_max               = GT911_V_RES,
      .rst_gpio_num        = GT911_RST,
      .int_gpio_num        = GT911_INT,
      .levels              = {.reset = 0, .interrupt = 0},
      .flags               = {.swap_xy = 0, .mirror_x = 0, .mirror_y = 0},
      .process_coordinates = transform_touch_coords,
  };
  result = esp_lcd_touch_new_i2c_gt911(tp_io_handle, &tp_cfg, &g_tp_handle);
  if(result != ESP_OK) {
    SC_LOG_E("Init LCD", "Init Touch Controller Failed: %s", esp_err_to_name(result));
    return result;
  }

  /* Добавляем touch как input device через lvgl_port и регистрируем callback для преобразования координат */
  const lvgl_port_touch_cfg_t touch_cfg   = {.disp = disp, .handle = g_tp_handle};
  lv_indev_t*                 touch_indev = lvgl_port_add_touch(&touch_cfg);
  if(touch_indev == NULL) {
    SC_LOG_E("Init LCD", "Touch Device Registration Failed");
    return ESP_FAIL;
  }

  return ESP_OK;
}

/* Управление подсветкой */
void lcd_backlight(bool is_on) {
  gpio_set_level(LCD_BACKLIGHT_GPIO, is_on);
  SC_LOG_I("LCD Backlight", "%s", is_on == true ? "On" : "Off");
}



/* Настройки STA */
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

/* Настройкм AP */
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
    .cat_dev_id              = "50.00.000-00",
    .dev_fw                  = 1,
    .model_description       = "POE-Device for IoT",
    .server_domain           = "cloud.poe-gw.keenetic.pro",
    .manufacturer            = "DevCloud",
    .manufacturer_url        = "https://cloud.poe-gw.keenetic.pro/",
    .device_url              = "https://cloud.poe-gw.keenetic.pro/products/50.00.000-00",
    .system_user             = "system_root",
    .system_password         = "system_password",
    .server_certificate_path = "/storage/Certificate.pem",
    .backup_config_path      = "/storage/BackupConfig.json",
};

/* Инициализация устройства */
void app_main(void) {
  vTaskDelay(pdMS_TO_TICKS(2500));     /* Стартовая задержка перед запуском приложения */
  Init_DefaultEventLoop();             /* Создаём системный цикл событий */

  Init_SC_Tx(SC_IFACE_UART);           /* Инициализация системной консоли (передатчик) */
  Init_SC_Rx(SC_IFACE_UART, 11, 4096); /* Инициализация системной консоли (приемник) */

  Init_Config_Service(&cfg);           /* Инициализация сервиса конфигураций и регистрация общих настроек */

  Init_API_EventGroup();               /* Создание группы событий для API */
  Init_File_System();                  /* Инициализация файловой системы */
  Init_WiFi_Service(5, 5120);          /* Инициализация WiFi */
  Init_UDP_Service(8, 4096);           /* Инициализация сервиса UDP */
  Init_HTTP_Server(6, 2048);           /* Инициализация HTTP сервера */
  Init_HTTP_Client();                  /* Инициализация HTTP клиента и Web Socket */
  Init_Update_Service();               /* Инициализация OTA менеджера */

  gpio_config_t bl_conf = {
      .pin_bit_mask = (1ULL << LCD_BACKLIGHT_GPIO),
      .mode         = GPIO_MODE_OUTPUT,
      .pull_up_en   = GPIO_PULLUP_DISABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type    = GPIO_INTR_DISABLE,
  };
  if(gpio_config(&bl_conf) != ESP_OK) {
    SC_LOG_E("Init Backlight", "GPIO Config Failed");
    while(1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
  } else SC_LOG_I("Init Backlight", "");
  gpio_set_level(LCD_BACKLIGHT_GPIO, false);

  if(rgb_lcd_init() != ESP_OK) {
    SC_LOG_E("Init LCD", "Init Failed");
    while(1) { vTaskDelay(pdMS_TO_TICKS(1000)); }
  } else SC_LOG_I("Init LCD", "");
  lcd_backlight(true);
  vTaskDelay(pdMS_TO_TICKS(100));

  if(lvgl_port_lock(-1)) {
    ui_init();
    lv_timer_create(ui_tick_wrapper, 10, NULL);
    lvgl_port_unlock();
  }

  SC_LOG_I("App Started", "");
}


/* ********************************************************** */
/* ********************************************************** */
/* ********************************************************** */
/* Чтение X_MAX и Y_MAX из регистров GT911 */
void read_gt911_config(i2c_master_bus_handle_t bus_handle) {
  uint8_t                 reg_data[4];
  uint8_t                 reg_addr[2];
  i2c_master_dev_handle_t dev_handle;
  if(bus_handle == NULL) return SC_LOG_E("Read GT911", "Invalid I2C Bus Handle");
  i2c_device_config_t dev_config = {
      .dev_addr_length = I2C_ADDR_BIT_LEN_7,
      .device_address  = GT911_I2C_ADDR,
      .scl_speed_hz    = I2C_MASTER_FREQ_HZ,
  };
  esp_err_t ret = i2c_master_bus_add_device(bus_handle, &dev_config, &dev_handle);
  if(ret != ESP_OK) return SC_LOG_E("Read GT911", "Failed Add GT911 Device: %s", esp_err_to_name(ret));

  /* Чтение регистра 0x8048 (X_MAX high, X_MAX low) */
  reg_addr[0]    = 0x80;
  reg_addr[1]    = 0x48;
  ret            = i2c_master_transmit_receive(dev_handle, reg_addr, 2, reg_data, 2, pdMS_TO_TICKS(I2C_MASTER_TIMEOUT_MS));
  uint16_t x_max = (ret == ESP_OK) ? (reg_data[0] | (reg_data[1] << 8)) : 0;

  /* Чтение регистра 0x804A (Y_MAX high, Y_MAX low) */
  reg_addr[0]    = 0x80;
  reg_addr[1]    = 0x4A;
  ret            = i2c_master_transmit_receive(dev_handle, reg_addr, 2, &reg_data[2], 2, pdMS_TO_TICKS(I2C_MASTER_TIMEOUT_MS));
  uint16_t y_max = (ret == ESP_OK) ? (reg_data[2] | (reg_data[3] << 8)) : 0;

  i2c_master_bus_rm_device(dev_handle);
  if(ret == ESP_OK) SC_LOG_I("Read GT911", "GT911 Config: X_MAX=%u, Y_MAX=%u", x_max, y_max);
  else SC_LOG_E("Read GT911", "Failed Read GT911 Config: %s", esp_err_to_name(ret));
}
