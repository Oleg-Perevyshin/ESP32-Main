// components/ext_storage_w25n01/ext_storage_w25n01.c

#include "driver.h"

#if defined(CONFIG_USE_W25N01)

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_vfs_fat_nand.h>
#include <rom/ets_sys.h>
#include <stdio.h>

#include "../../common/common.h"
#include "../../core/led_status/led_status.h"
#include "../../core/system_console/system_console.h"
#include "../../interfaces/interfaces.h"
#include "../../main/main.h"

/*************************************************************************/
#define WINBOND_MAN_ID             0xEF
#define W25N01GV_DEV_ID_HI         0xAA
#define W25N01GV_DEV_ID_LO         0x21

#define W25N_MAX_BLOCKS            1024
#define W25N_MAX_PAGE              65535
#define W25N_MAX_COLUMN            2112

#define W25N_RESET                 0xFF
#define W25N_READ_JEDEC_ID         0x9F
#define W25N_READ_STATUS_REG       0x05
#define W25N_WRITE_STATUS_REG      0x01
#define W25N_WRITE_ENABLE          0x06
#define W25N_WRITE_DISABLE         0x04
#define W25N_BB_MANAGE             0xA1
#define W25N_READ_BBM              0xA5
#define W25N_LAST_ECC_FAIL         0xA9
#define W25N_BLOCK_ERASE           0xD8
#define W25N_PROG_DATA_LOAD        0x02
#define W25N_RAND_PROG_DATA_LOAD   0x84
#define W25N_PROG_EXECUTE          0x10
#define W25N_PAGE_DATA_READ        0x13
#define W25N_READ                  0x03
#define W25N_FAST_READ             0x0B

#define W25N_PROTECTION_REG_SR1    0xA0
#define W25N_CONFIGURATION_REG_SR2 0xB0
#define W25N_STATUS_REG_SR3        0xC0

#define SPI_DEFAULT_BUFFER_LENGTH  128

void test_file_system(void);

SemaphoreHandle_t   W25N01_SPI_SemaphoreHandler;
spi_device_handle_t W25N01_SPI_Handle;

/* ********************************************************** */
static spi_nand_flash_device_t* nand_flash_handle;

/* Буферы передачи */
uint8_t W25N01_spiTransmitBuffer[SPI_DEFAULT_BUFFER_LENGTH];

typedef struct {
  uint8_t protection;  // SR1: BP[3:0], TB, WP-E, SRP[1:0]
  uint8_t config;      // SR2: OTP-L, OTP-E, SR1-L, ECC-E, BUF
  uint8_t state;       // SR3: LUT-F, ECC[1:0], P-FAIL, E-FAIL, WEL, BUSY
} w25n_status_t;

/* ********************************************************** */
/* Таблица команд с параметрами */
static const struct {
  const char* name;
  uint8_t     command;
  uint8_t     dummy_bits;
  uint8_t     address_bytes;
} commands[] = {
    {"RESET", W25N_RESET, 0, 0},                             /* 0 dummy + 0 адрес */
    {"READ_JEDEC_ID", W25N_READ_JEDEC_ID, 8, 0},             /* 8 dummy + 0 адрес */
    {"READ_STATUS_REG", W25N_READ_STATUS_REG, 0, 1},         /* 0 dummy + 1 адрес */
    {"WRITE_STATUS_REG", W25N_WRITE_STATUS_REG, 0, 1},       /* 0 dummy + 1 адрес */
    {"WRITE_ENABLE", W25N_WRITE_ENABLE, 0, 0},               /* 0 dummy + 0 адрес */
    {"WRITE_DISABLE", W25N_WRITE_DISABLE, 0, 0},             /* 0 dummy + 0 адрес */
    {"BB_MANAGE", W25N_BB_MANAGE, 0, 4},                     /* 0 dummy + 4 адрес */
    {"READ_BBM", W25N_READ_BBM, 8, 0},                       /* 8 dummy + 0 адрес */
    {"LAST_ECC_FAIL", W25N_LAST_ECC_FAIL, 8, 0},             /* 8 dummy + 0 адрес */
    {"BLOCK_ERASE", W25N_BLOCK_ERASE, 8, 2},                 /* 8 dummy + 2 адрес */
    {"PROG_DATA_LOAD", W25N_PROG_DATA_LOAD, 0, 2},           /* 0 dummy + 2 адрес */
    {"RAND_PROG_DATA_LOAD", W25N_RAND_PROG_DATA_LOAD, 0, 2}, /* 0 dummy + 2 адрес */
    {"PROG_EXECUTE", W25N_PROG_EXECUTE, 8, 2},               /* 8 dummy + 2 адрес */
    {"PAGE_DATA_READ", W25N_PAGE_DATA_READ, 8, 2},           /* 8 dummy + 2 адрес */
    {"READ", W25N_READ, 8, 2},                               /* 8 dummy + 2 адрес */
    {"FAST_READ", W25N_FAST_READ, 8, 2},                     /* 8 dummy + 2 адрес */
    {NULL, 0, 0, 0}                                          /* Завершающий элемент */
};

/* Создаем пакет для отправки по SPI и кладем в общую очередь SPI */
uint8_t W25N01_Send_to_Queue(uint8_t command, uint32_t address, uint8_t* tx_data, uint16_t tx_size, uint8_t* rx_data, uint16_t rx_size) {
  if(W25N01_SPI_Handle == NULL) {
    DEBUG_PRINT(LOG_ERROR, "W25N01_Send_to_Queue", "SPI Handle is NULL");
    return STATUS_ERR;
  }

  /* Определяем параметры команды */
  uint8_t     dummy_bits    = 0;
  uint8_t     address_bytes = 0;
  uint8_t     address_bits  = 0;
  const char* cmd_name      = "UNKNOWN";
  for(uint8_t i = 0; commands[i].name != NULL; i++) {
    if(commands[i].command == command) {
      cmd_name      = commands[i].name;
      dummy_bits    = commands[i].dummy_bits;
      address_bytes = commands[i].address_bytes;
      address_bits  = address_bytes * 8; /* Конвертируем байты в биты */
      break;
    }
  }

  /* Логирование */
  char msg[128];
  char data_preview[32] = "";
  if(tx_data != NULL && tx_size > 0) {
    snprintf(data_preview, sizeof(data_preview), "Data:");
    for(int i = 0; i < tx_size && i < 5; i++) {
      char temp[8];
      snprintf(temp, sizeof(temp), " %02X", tx_data[i]);
      strcat(data_preview, temp);
    }
    if(tx_size > 5) strcat(data_preview, " ...");
  }
  snprintf(msg, sizeof(msg), "%s (%02X) | Addr: %04lX(%d) | Data: %s | DummyBits: %d", cmd_name, command, address, address_bytes, data_preview,
           dummy_bits > 0 ? dummy_bits : 0);
  // DEBUG_PRINT(LOG_DEBUG, "W25N01_SPI", "%s", msg);

  /* Создаем пакет для очереди */
  spi_device_t spi_device = {
      .data_rx      = rx_data,
      .data_tx      = tx_data,                   /* Только данные (без команды и адреса) */
      .length       = tx_size * 8 + rx_size * 8, /* Только данные в битах */
      .rx_len       = rx_size,
      .tx_len       = tx_size,
      .spi_handle   = W25N01_SPI_Handle,
      .semaphore    = W25N01_SPI_SemaphoreHandler,
      .command      = command,
      .address      = address,      /* Адрес для SPI_TRANS_VARIABLE_ADDR */
      .command_bits = 8,            /* Всегда 8 бит команды */
      .address_bits = address_bits, /* Биты адреса (0, 8, 16, 24, 32) */
      .dummy_bits   = dummy_bits,
  };

  /* Отправляем в очередь */
  QueueHandle_t q = Get_SPI_Transmit_Queue(CONFIG_USE_W25N01_HOST);
  if(xQueueSend(q, &spi_device, pdMS_TO_TICKS(100)) != pdPASS) {
    if(xQueueSend(q, &spi_device, pdMS_TO_TICKS(10)) != pdPASS) {
      DEBUG_PRINT(LOG_ERROR, "W25N01_Send_to_Queue", "Queue Persistently Full");
      return STATUS_ERR;
    }
  }

  /* Ждем завершения */
  uint32_t timeout_ms = 50;
  if(command == W25N_BLOCK_ERASE) timeout_ms = 20;
  if(command == W25N_PROG_EXECUTE) timeout_ms = 10;
  if(command == W25N_PAGE_DATA_READ) timeout_ms = 5;
  if(xSemaphoreTake(W25N01_SPI_SemaphoreHandler, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
    return STATUS_OK;
  } else {
    DEBUG_PRINT(LOG_ERROR, "W25N01_Send_to_Queue", "SPI Timeout After %d ms", timeout_ms);
    return STATUS_ERR;
  }
}

void Init_W25N01(uint8_t priority, size_t task_size) {
  esp_err_t ret               = ESP_FAIL;
  W25N01_SPI_SemaphoreHandler = xSemaphoreCreateBinary();
  if(W25N01_SPI_SemaphoreHandler == NULL) fatal_error("Init External Storage", "Failed Create Semaphore");
  /* Регистрируем и инициализируем устройство на шине */
  spi_device_interface_config_t device_config = {
      .command_bits     = 0,                          /* Количество бит (0-16) в фазе команды (только если SPI_TRANS_VARIABLE_CMD не используется) */
      .address_bits     = 0,                          /* Количество бит (0-64) в адресной фазе (только если SPI_TRANS_VARIABLE_ADDR не используется) */
      .dummy_bits       = 0,                          /* Количество фиктивных битов, вставляемых между фазой адреса и данными */
      .mode             = 0,                          /* Режим SPI (CPOL, CPHA) (0 = 0,0; 1 = 0,1; 2 = 1,0; 3 = 1,1) */
      .duty_cycle_pos   = 128,                        /* Коэффициент заполнения положительного тактового сигнала с шагом 1/256 */
      .cs_ena_pretrans  = 0,                          /* Циклы (0–16) перед транзакцией при которых пин CS будет 0 (только полудуплексный режим) */
      .cs_ena_posttrans = 3,                          /* Циклы (0–16) после транзакции при которых пин CS будет 0 */
      .clock_speed_hz   = CONFIG_USE_W25N01_FREQ,     /* Частота тактирования SPI */
      .input_delay_ns   = 0,                          /* Время, необходимое между подтверждением SCK и MISO (желательно указать при SCK более 8MHz) */
      .sample_point     = SPI_SAMPLING_POINT_PHASE_0, /* Настройка точки выборки принимающего бита spi master */
      .spics_io_num     = CONFIG_USE_W25N01_CS_PIN,   /* Пин выбора чипа */
      .flags            = 0,                          /* Побитовое ИЛИ флагов SPI_DEVICE_* */
      .queue_size       = 3,                          /* Сколько транзакций может находиться в очереди с помощью spi_device_queue_trans одновременно */
      .pre_cb           = NULL,                       /* Обратный вызов перед передачей (вызывается в контексте прерывания и должен находиться в IRAM) */
      .post_cb          = NULL,                       /* Обратный вызов после передачи (вызывается в контексте прерывания и должен находиться в IRAM) */
  };
  ret = spi_bus_add_device(CONFIG_USE_W25N01_HOST, &device_config, &W25N01_SPI_Handle);
  if(ret != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Init External Storage", "Failed Add Device, Code: 0x%02X", ret);
    fatal_error("Init External Storage", "");
  }

  /* Инициализация внешнего хранилища в режиме файловой системы */
  // DEBUG_PRINT(LOG_INFO, "Init External Storage", "SPI Device Registered");
  vTaskDelay(pdMS_TO_TICKS(10));
  spi_nand_flash_config_t nand_flash_config = {
      .device_handle = W25N01_SPI_Handle,
      .io_mode       = SPI_NAND_IO_MODE_SIO,
      .flags         = 0,
  };
  ret = spi_nand_flash_init_device(&nand_flash_config, &nand_flash_handle);
  if(ret != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Init External Storage", "Failed Init Device, Code: 0x%02X", ret);
    fatal_error("Init External Storage", "");
  }
  vTaskDelay(pdMS_TO_TICKS(10));
  if(nand_flash_handle == NULL) fatal_error("Init External Storage", "nand_flash_handle is NULL");
  /* Монтирование и регистрация файловой системы FAT */
  esp_vfs_fat_mount_config_t fat_fs_config = {
      .max_files              = 4,
      .format_if_mount_failed = true,
      .allocation_unit_size   = 16 * 1024,
  };
  ret = esp_vfs_fat_nand_mount(BASE_PATH_EXT_FLASH, nand_flash_handle, &fat_fs_config);
  if(ret != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "Init External Storage", "Failed Mount File System, Code: 0x%02X", ret);
    fatal_error("Init External Storage", "");
  }
  vTaskDelay(pdMS_TO_TICKS(10));
  // test_file_system(); /* Тест записи и чтение файла (запись 0.7 MB/s, чтение 0.97 MB/s) */

  /* Инициализация внешнего хранилища как NAND Flash (работать на низком уровне) */
  // W25N_Reset();                                                 /* Сбрасываем модуль памяти */
  // W25N_Read_JEDEC_ID();                                         /* Проверяем ID */
  // W25N_Write_Status_Register(W25N_PROTECTION_REG_SR1, 0x00);    /* Снимаем защиту от записи */
  // W25N_Write_Status_Register(W25N_CONFIGURATION_REG_SR2, 0x18); /* Включаем ECC и Buffer Read Mode (постепенное считывание) */
  // W25N_Erase_All();                                             /* Очищаем память */

  /* Проверка статуса до операций */
  // w25n_status_t status;
  // W25N_Read_All_Status_Registers(&status);

  // W25N_Read_Write_Test();

  /* Создаем задачу для работы с внешним хранилищем */

  vTaskDelay(pdMS_TO_TICKS(25));
  DEBUG_PRINT(LOG_INFO, "Init External Storage", "");
}

/************************************************************************************/
/* Инициализация чип селекта W25N01 */
// void W25N01_IO_Init(void) {
//   gpio_reset_pin(CONFIG_USE_W25N01_CS_PIN);
//   gpio_set_direction(CONFIG_USE_W25N01_CS_PIN, GPIO_MODE_OUTPUT);
//   gpio_set_pull_mode(CONFIG_USE_W25N01_CS_PIN, GPIO_PULLUP_ENABLE);
//   gpio_set_level(CONFIG_USE_W25N01_CS_PIN, 1);
// }


/* Удаление устройства */
void Unmount_Ext_File_System(void) {
  // esp_vfs_fat_nand_unmount(BASE_PATH_EXT_FLASH, nand_flash_handle);
  // ESP_ERROR_CHECK(spi_nand_flash_deinit_device(nand_flash_handle));
  ESP_ERROR_CHECK(spi_bus_remove_device(W25N01_SPI_Handle));
  DEBUG_PRINT(LOG_INFO, "Ext File System Unmounted", "");
}


/* ********************************************************** */
/* ********************************************************** */
/* Тест записи и чтение файла */
void test_file_system(void) {
  uint64_t bytes_total, bytes_free;
  esp_vfs_fat_info(BASE_PATH_EXT_FLASH, &bytes_total, &bytes_free);
  DEBUG_PRINT(LOG_INFO, "Test File System", "File System Mounted, Total Size %llu.%02llu MB, Free %llu.%02llu MB", bytes_total / (1024 * 1024),
              (bytes_total / 1024) % 1024 * 100 / 1024, bytes_free / (1024 * 1024), (bytes_free / 1024) % 1024 * 100 / 1024);

  const char* test_path = "/nandflash/hello.txt";
  FILE*       f         = fopen(test_path, "w");
  if(f == NULL) fatal_error("Test File System", "Failed Open File for Writing");
  fprintf(f, "This file content was created using ESP-IDF %s\n", esp_get_idf_version());
  fclose(f);
  DEBUG_PRINT(LOG_INFO, "Test File System", "File Written");
  f = fopen(test_path, "r");
  if(f == NULL) fatal_error("Test File System", "Failed Open File for Reading");
  char line[128];
  fgets(line, sizeof(line), f);
  fclose(f);
  remove(test_path);
  DEBUG_PRINT(LOG_INFO, "Test File System", "Content from File: %s", line);

  const size_t test_size_bytes = 16 * 1024 * 1024; /* 16 MB */
  const size_t chunk_size      = 2048;
  uint8_t*     buffer          = malloc(chunk_size);
  if(buffer == NULL) fatal_error("Test File System", "Failed Allocate Buffer");
  memset(buffer, 0xA5, chunk_size);
  DEBUG_PRINT(LOG_DEBUG, "Speed Test", "Starting Write Test...");
  uint32_t start_write = esp_log_timestamp();
  f                    = fopen(test_path, "wb");
  for(size_t written = 0; written < test_size_bytes; written += chunk_size) { fwrite(buffer, 1, chunk_size, f); }
  fclose(f);
  float write_speed = (float) test_size_bytes / (1024.0f * 1024.0f) / ((esp_log_timestamp() - start_write) / 1000.0f);
  DEBUG_PRINT(LOG_DEBUG, "Test File System", "Write Speed: %.2f MB/s", write_speed);

  f = fopen(test_path, "rb");
  if(f == NULL) fatal_error("Test File System", "Failed Open File for Read");
  DEBUG_PRINT(LOG_DEBUG, "Speed Test", "Starting Read Test...");
  uint32_t start_read = esp_log_timestamp();
  while(fread(buffer, 1, chunk_size, f) == chunk_size) { /* Читаем без обработки */
  }
  fclose(f);
  float read_speed = (float) test_size_bytes / (1024.0f * 1024.0f) / ((esp_log_timestamp() - start_read) / 1000.0f);
  DEBUG_PRINT(LOG_DEBUG, "Test File System", "Read Speed: %.2f MB/s", read_speed);
  free(buffer);
  remove(test_path);

  esp_vfs_fat_info(BASE_PATH_EXT_FLASH, &bytes_total, &bytes_free);
  DEBUG_PRINT(LOG_INFO, "Test File System", "File System Mounted, Total Size %llu.%02llu MB, Free %llu.%02llu MB", bytes_total / (1024 * 1024),
              (bytes_total / 1024) % 1024 * 100 / 1024, bytes_free / (1024 * 1024), (bytes_free / 1024) % 1024 * 100 / 1024);
}

#endif



// /* ********************************************************** */
// /* Сброс */
// void W25N_Reset(void) {
//   if(W25N01_Send_to_Queue(W25N_RESET, 0, NULL, 0, NULL, 0) == STATUS_OK) {
//     vTaskDelay(pdMS_TO_TICKS(10));
//   } else {
//     DEBUG_PRINT(LOG_ERROR, "W25N_Reset", "RESET Command Failed");
//     fatal_error("W25N_Reset", "");
//   }
// }

// /* Чтение JEDEC ID (идентификатор производителя) */
// void W25N_Read_JEDEC_ID(void) {
//   uint8_t id[3];
//   if(W25N01_Send_to_Queue(W25N_READ_JEDEC_ID, 0, NULL, 0, id, 3) == STATUS_OK) {
//     if(id[0] != WINBOND_MAN_ID || id[1] != W25N01GV_DEV_ID_HI || id[2] != W25N01GV_DEV_ID_LO) {
//       DEBUG_PRINT(LOG_ERROR, "W25N_Read_JEDEC_ID", "Expected: EF AA 21, Got: %02X %02X %02X", id[0], id[1], id[2]);
//       fatal_error("W25N_Read_JEDEC_ID", "");
//     }
//   } else {
//     DEBUG_PRINT(LOG_ERROR, "W25N_Read_JEDEC_ID", "JEDEC ID Read Failed");
//     fatal_error("W25N_Read_JEDEC_ID", "");
//   }
// }

// /* Чтение всех регистров состояния (Protection, Configuration, Status) */
// void W25N_Read_All_Status_Registers(w25n_status_t* status) {
//   W25N01_Send_to_Queue(W25N_READ_STATUS_REG, W25N_PROTECTION_REG_SR1, NULL, 0, &status->protection, 1); /* Читаем регистр Protection */
//   W25N01_Send_to_Queue(W25N_READ_STATUS_REG, W25N_CONFIGURATION_REG_SR2, NULL, 0, &status->config, 1);  /* Читаем регистр Configuration */
//   W25N01_Send_to_Queue(W25N_READ_STATUS_REG, W25N_STATUS_REG_SR3, NULL, 0, &status->state, 1);          /* Читаем регистр Status */
//   DEBUG_PRINT(LOG_INFO, "W25N Status", "Protection: 0x%02X, Configuration: 0x%02X, Status: 0x%02X", status->protection, status->config, status->state);
// }

// /* Чтение регистра Status */
// uint8_t W25N_Read_Status_Register(uint8_t reg_address) {
//   uint8_t status;
//   if(W25N01_Send_to_Queue(W25N_READ_STATUS_REG, reg_address, NULL, 0, &status, 1) == STATUS_OK) {
//     return status;
//   } else {
//     DEBUG_PRINT(LOG_ERROR, "W25N_Read_Status_Register", "");
//     return STATUS_ERR;
//   }
// }

// /* ********************************************************** */
// /* Функция ожидания завершения операции */
// uint8_t W25N_Wait_Busy(uint32_t timeout_ms) {
//   uint32_t start_time = xTaskGetTickCount();
//   while((xTaskGetTickCount() - start_time) < pdMS_TO_TICKS(timeout_ms)) {
//     uint8_t status = W25N_Read_Status_Register(W25N_STATUS_REG_SR3);
//     if(!(status & 0x01)) return STATUS_OK;
//     vTaskDelay(pdMS_TO_TICKS(1));
//   }
//   DEBUG_PRINT(LOG_ERROR, "W25N_Wait_Busy", "Timeout After %d ms", timeout_ms);
//   return STATUS_ERR;
// }

// /* Разрешение записи */
// void W25N_Write_Enable(void) {
//   if(W25N01_Send_to_Queue(W25N_WRITE_ENABLE, 0, NULL, 0, NULL, 0) != STATUS_OK) DEBUG_PRINT(LOG_ERROR, "W25N", "Write Enable");
//   vTaskDelay(pdMS_TO_TICKS(1));
// }

// /* Запрет записи */
// void W25N_Write_Disable(void) {
//   if(W25N01_Send_to_Queue(W25N_WRITE_DISABLE, 0, NULL, 0, NULL, 0) != STATUS_OK) DEBUG_PRINT(LOG_ERROR, "W25N", "Write Disable");
//   vTaskDelay(pdMS_TO_TICKS(1));
// }


// /* Запись в регистр Status */
// void W25N_Write_Status_Register(uint8_t reg_addr, uint8_t value) {
//   W25N_Write_Enable();
//   if(W25N01_Send_to_Queue(W25N_WRITE_STATUS_REG, reg_addr, &value, 1, NULL, 0) != STATUS_OK) DEBUG_PRINT(LOG_ERROR, "W25N", "Write Status Register");
//   vTaskDelay(pdMS_TO_TICKS(1));
// }

// /* Очищаем буфер, записываем новые данные (без сохранения во Flash) */
// void W25N_Data_Load(uint16_t col_addr, uint8_t* data, uint16_t size) {
//   W25N_Write_Enable();
//   if(W25N01_Send_to_Queue(W25N_PROG_DATA_LOAD, col_addr, data, size, NULL, 0) != STATUS_OK) { DEBUG_PRINT(LOG_ERROR, "W25N_Data_Load", ""); }
// }

// /* Добавляем новые данные в буфер (без сохранения во Flash) */
// void W25N_Random_Data_Load(uint16_t col_addr, uint8_t* data, uint16_t size) {
//   W25N_Write_Enable();
//   if(W25N01_Send_to_Queue(W25N_RAND_PROG_DATA_LOAD, col_addr, data, size, NULL, 0) != STATUS_OK) DEBUG_PRINT(LOG_ERROR, "W25N_Random_Data_Load", "");
// }

// /* Сохраняем данные из буфера во Flash */
// void W25N_Program_Execute(uint16_t page_addr) {
//   if(W25N01_Send_to_Queue(W25N_PROG_EXECUTE, page_addr, NULL, 0, NULL, 0) != STATUS_OK) DEBUG_PRINT(LOG_ERROR, "W25N_Program_Execute", "");
//   W25N_Wait_Busy(10); /* tPP */
// }

// /* Читаем данные из Flash в буфер по указанному адресу */
// void W25N_Page_Data_Read(uint16_t page_addr) {
//   if(W25N01_Send_to_Queue(W25N_PAGE_DATA_READ, page_addr, NULL, 0, NULL, 0) != STATUS_OK) DEBUG_PRINT(LOG_ERROR, "W25N_Page_Data_Read", "");
//   W25N_Wait_Busy(5); /* tRD */
// }

// /* Читаем данные из буфера с указанными параметрами */
// void W25N_Read(uint16_t col_addr, uint8_t* buffer, uint16_t size) {
//   if(W25N01_Send_to_Queue(W25N_READ, col_addr, NULL, 0, buffer, size) != STATUS_OK) DEBUG_PRINT(LOG_ERROR, "W25N_Read", "");
// }

// /* Очистка страницы */
// int8_t W25N_Block_Erase(uint16_t page_addr) {
//   W25N_Write_Enable();
//   if(W25N01_Send_to_Queue(W25N_BLOCK_ERASE, page_addr, NULL, 0, NULL, 0) != STATUS_OK) {
//     DEBUG_PRINT(LOG_ERROR, "W25N_Block_Erase", "Send Failed for Page 0x%04X", page_addr);
//     return STATUS_ERR;
//   }
//   W25N_Wait_Busy(10);                                         /* tBE = 2-10ms, берем с запасом */
//   if(W25N_Read_Status_Register(W25N_STATUS_REG_SR3) & 0x04) { /* Проверяем Status Register 3 на ошибки (E-FAIL Bit) */
//     DEBUG_PRINT(LOG_ERROR, "W25N_Block_Erase", "Erase Failed for Page 0x%04X", page_addr);
//     return STATUS_ERR;
//   }
//   return STATUS_OK;
// }

// /* Очистка все памяти */
// void W25N_Erase_All(void) {
//   uint16_t erased_blocks = 0;
//   uint16_t failed_blocks = 0;
//   for(uint16_t block_address = 0; block_address < W25N_MAX_BLOCKS; block_address++) {
//     if(W25N_Block_Erase(block_address * 64) == STATUS_OK) erased_blocks++;
//     else failed_blocks++;
//     if(block_address % 64 == 0) DEBUG_PRINT(LOG_DEBUG, "W25N Erase Progress", "%d%%", (block_address * 100) / W25N_MAX_BLOCKS);
//   }
//   DEBUG_PRINT(LOG_INFO, "W25N_Erase_All", "Completed: %d/%d Blocks (Failed: %d)", erased_blocks, W25N_MAX_BLOCKS, failed_blocks);
// }


// /* ********************************************************** */
// void W25N_Read_Write_Test(void) {
//   uint8_t write_data1[7] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE};
//   uint8_t write_data2[7] = {0xED, 0xCB, 0xA9, 0x87, 0x65, 0x43, 0x21};
//   uint8_t read_data[7]   = {0};

//   DEBUG_PRINT(LOG_DEBUG, "W25N Test", "Starting Test...");

//   /* Тестирование Random Program Data Load */
//   W25N_Block_Erase(0x0000);
//   W25N_Random_Data_Load(0x0000, write_data1, sizeof(write_data1));
//   W25N_Program_Execute(0x0000);
//   W25N_Page_Data_Read(0x0000);
//   W25N_Read(0x0000, read_data, sizeof(read_data));
//   DEBUG_PRINT(LOG_DEBUG, "W25N Test", "Write: %02X %02X %02X", write_data1[0], write_data1[1], write_data1[2]);
//   DEBUG_PRINT(LOG_DEBUG, "W25N Test", "Read:  %02X %02X %02X", read_data[0], read_data[1], read_data[2]);

//   /* Тестирование Program Data Load */
//   W25N_Block_Erase(0x0000);
//   W25N_Data_Load(0x0000, write_data2, sizeof(write_data2));
//   W25N_Program_Execute(0x0000);
//   W25N_Page_Data_Read(0x0000);
//   W25N_Read(0x0000, read_data, sizeof(read_data));
//   DEBUG_PRINT(LOG_DEBUG, "W25N Test", "Write: %02X %02X %02X", write_data2[0], write_data2[1], write_data2[2]);
//   DEBUG_PRINT(LOG_DEBUG, "W25N Test", "Read:  %02X %02X %02X", read_data[0], read_data[1], read_data[2]);
// }