/* components/http_server/http_server.c */
#include "http_server.h"

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_SERVER)

#include <cJSON.h>
#include <ctype.h>
#include <esp_http_server.h>
#include <esp_ota_ops.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/dns.h>
#include <lwip/ip4_addr.h>
#include <lwip/ip_addr.h>
#include <mdns.h>
#include <sys/stat.h>

#include "../../main/main.h"
#include "../common/common.h"
#include "../core/nvs_storage/nvs_storage.h"
#include "../core/system_console/system_console.h"
#include "../file_storage/file_storage.h"
#include "../http_client/http_client.h"
#include "../led_status/led_status.h"
#include "../udp_manager/udp_manager.h"
#include "additions.h"
#include "dns_server.h"

/* ********************************************************** */
/* Задача автоматического выхода */
TaskHandle_t xHandle_AutoLogout;

/* Экземпляр сервера */
httpd_handle_t http_server = NULL;

/* Контекст сервера */
struct server_context_t server_context;

/* Вычисление минимального значения */
#define MIN(a, b)            ((a) < (b) ? (a) : (b))

/* Максимальный размер загружаемого файла */
#define MAX_UPLOAD_FILE_SIZE (1300 * 1024)


/* ********************************************************** */
/* Вход пользователя в Web приложение */
static esp_err_t login_handler(httpd_req_t* req) {
  if(req->method == HTTP_POST) {
    char buf[128];
    int  ret = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if(ret <= 0) {
      if(ret == HTTPD_SOCK_ERR_TIMEOUT) {
        httpd_resp_send_408(req);
      } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad Request");
      }
      return ESP_FAIL;
    }

    buf[ret]       = '\0';
    char* username = NULL;
    char* password = NULL;
    username       = strstr(buf, "userName=");
    password       = strstr(buf, "userPass=");

    if(username) {
      username += strlen("userName=");
      char* end = strchr(username, '&');
      if(end) *end = '\0';
      username = strdup(username);
    }

    if(password) {
      password += strlen("userPass=");
      char* end = strchr(password, '&');
      if(end) *end = '\0';
      password = strdup(password);
    }

    /* Проверка на наличие username и password */
    if(!username || !password) {
      const char* error_message = "Access Denied!";
      httpd_resp_set_status(req, "401 Unauthorized");
      httpd_resp_set_type(req, "text/plain");
      httpd_resp_send(req, error_message, strlen(error_message));
      free(username);
      free(password);
      return ESP_OK;
    }

    /* Проверка аутентификации */
    if((strcmp(username, config.WebUser) == 0 && strcmp(password, config.WebPsw) == 0) ||
       (strcmp(username, CONFIG_USE_SYSTEM_USER) == 0 && strcmp(password, CONFIG_USE_SYSTEM_PASSWORD) == 0)) {
      server_context.authenticated = true;
      vTaskResume(xHandle_AutoLogout);
      const char* success_message = "Access Granted!";
      httpd_resp_set_type(req, "text/plain");
      httpd_resp_send(req, success_message, strlen(success_message));
      free(username);
      free(password);
      return ESP_OK;
    }


    /* Неправильные логин или пароль */
    const char* error_message = "Access Denied!";
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    free(username);
    free(password);
    return ESP_OK;
  }
  return ESP_OK;
}

/* ********************************************************** */
/* Обработчик запроса файла index.html */
static esp_err_t index_html_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html");
  httpd_resp_send(req, (const char*) index_html_start, index_html_end - index_html_start);
  return ESP_OK;
}

/* Обработчик запроса favicon.ico */
static esp_err_t favicon_ico_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "image/x-icon");
  httpd_resp_send(req, (const char*) favicon_ico_start, favicon_ico_end - favicon_ico_start);
  return ESP_OK;
}

/* Обработчик запроса файла index.css */
static esp_err_t index_css_gz_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/css");
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  httpd_resp_send(req, (const char*) index_css_gz_start, index_css_gz_end - index_css_gz_start);
  return ESP_OK;
}

/* Обработчик запроса файла index.js */
static esp_err_t index_js_gz_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "application/javascript");
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  httpd_resp_send(req, (const char*) index_js_gz_start, index_js_gz_end - index_js_gz_start);
  return ESP_OK;
}

/* Обработчик запроса иконки устройства */
static esp_err_t icon48_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "image/png");
  httpd_resp_send(req, (const char*) icon48_png_start, icon48_png_end - icon48_png_start);
  return ESP_OK;
}
static esp_err_t icon120_handler(httpd_req_t* req) {
  httpd_resp_set_type(req, "image/png");
  httpd_resp_send(req, (const char*) icon120_png_start, icon120_png_end - icon120_png_start);
  return ESP_OK;
}

/* ********************************************************** */
/* Загрузка файла в файловую систему */
static esp_err_t upload_file_handler(httpd_req_t* req) {
  if(server_context.authenticated == false) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/login");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
  }

  /* Проверка размера файла */
  if(req->content_len > MAX_UPLOAD_FILE_SIZE) {
    const char* error_message = "Large File!";
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }

  /* Проверка расширения файла */
  const char* filename = req->uri + sizeof("/upload_file") - 1;
  const char* ext      = strrchr(filename, '.');

  if(!ext || (strcmp(ext, ".bin") != 0 && strcmp(ext, ".pem") != 0 && strcmp(ext, ".txt") != 0)) {
    const char* error_message = "Only .bin, .pem, or .txt Files Allowed!";
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }

  /* Определение пути для сохранения файла */
  char file_path[64];
  if(strcmp(ext, ".bin") == 0) {
    snprintf(file_path, sizeof(file_path), FIRMWARE_UPGRADE_PATH);
  } else if(strcmp(ext, ".pem") == 0) {
    snprintf(file_path, sizeof(file_path), SERVER_CERTIFICATE_PATH);
  } else if(strcmp(ext, ".txt") == 0) {
    snprintf(file_path, sizeof(file_path), "/storage/%s", filename);
  }

  /* Создание файла */
  FILE* file = fopen(file_path, "w");
  if(!file) {
    DEBUG_PRINT(LOG_ERROR, "Upload", "Failed Create File: %s", file_path);
    const char* error_message = "Failed Create File";
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }

  char* buf            = ((struct server_context_t*) req->user_ctx)->scratch;
  int   remaining      = req->content_len;
  int   total_received = 0;
  int   received;

  while(remaining > 0) {
    if((received = httpd_req_recv(req, buf, MIN(remaining, SCRATCH_BUFSIZE))) <= 0) {
      if(received == HTTPD_SOCK_ERR_TIMEOUT) { continue; }
      fclose(file);
      delete_file(file_path);
      const char* error_message = "Failed Receive File";
      httpd_resp_set_status(req, "500 Internal Server Error");
      httpd_resp_set_type(req, "text/plain");
      httpd_resp_send(req, error_message, strlen(error_message));
      return ESP_FAIL;
    }

    if(fwrite(buf, 1, received, file) != received) {
      fclose(file);
      delete_file(file_path);
      const char* error_message = "Failed Write File to Storage";
      httpd_resp_set_status(req, "500 Internal Server Error");
      httpd_resp_set_type(req, "text/plain");
      httpd_resp_send(req, error_message, strlen(error_message));
      return ESP_FAIL;
    }

    total_received += received;
    remaining -= received;

    /* Определяем состояние закачки в процентах (кратно 10) */
    int progress = (total_received * 100) / req->content_len;
    if(progress % 10 == 0) {
      static int progress_old = -1;
      if(progress_old != progress) {
        progress_old = progress;
        DEBUG_PRINT(LOG_INFO, "Status", "Upload Progress: %d%%", progress);
      }
    }
  }

  fclose(file);

  cJSON* root = cJSON_CreateObject();
  if(!root) {
    const char* error_message = "Failed Create Object for File System Info";
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }
  cJSON* files_array = filesystem_info();
  if(!files_array) {
    const char* error_message = "Failed Create Array for File System Info";
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    cJSON_Delete(root);
    return ESP_FAIL;
  }
  cJSON_AddItemToObject(root, "FSList", files_array);
  cJSON_AddNumberToObject(root, "FSTotal", config.FSTotal);
  cJSON_AddNumberToObject(root, "FSUsed", config.FSUsed);
  cJSON_AddNumberToObject(root, "FSFree", config.FSFree);
  WEBSOCKET_PRINT(config.ModuleID, WEBSOCKET, "OK!", "Data", "System", "Update FS", root);
  cJSON_Delete(root);

  const char* success_message = "OK";
  httpd_resp_set_type(req, "text/plain");
  httpd_resp_send(req, success_message, strlen(success_message));
  return ESP_OK;
}

/* Скачивание файла из файловой системы */
static esp_err_t download_file_handler(httpd_req_t* req) {
  /* Получаем путь к файлу из URI */
  const char* file_path = req->uri + sizeof("/download_file") - 1;

  /* Открываем файл для чтения */
  FILE* file            = fopen(file_path, "rb");
  if(!file) {
    httpd_resp_set_status(req, "404 Not Found");
    const char* error_message = "File not found";
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }

  /* Получаем размер файла */
  fseek(file, 0, SEEK_END);
  size_t file_size = ftell(file);
  fseek(file, 0, SEEK_SET);

  /* Извлекаем имя файла из пути */
  const char* filename = strrchr(file_path, '/');
  if(filename) {
    filename++;
  } else {
    filename = file_path;
  }

  /* Устанавливаем заголовки ответа */
  httpd_resp_set_type(req, "application/octet-stream");
  char content_disposition[64];
  snprintf(content_disposition, sizeof(content_disposition), "attachment; filename=\"%s\"", filename);
  httpd_resp_set_hdr(req, "Content-Disposition", content_disposition);

  /* Преобразуем размер файла в строку */
  char content_length[20];
  snprintf(content_length, sizeof(content_length), "%zu", file_size);
  httpd_resp_set_hdr(req, "Content-Length", content_length);

  /* Отправляем файл */
  char* buffer = (char*) malloc(file_size);
  fread(buffer, 1, file_size, file);
  fclose(file);

  httpd_resp_send(req, buffer, file_size);
  free(buffer);

  return ESP_OK;
}

/* ********************************************************** */
/* Обработчик запроса файла description.xml */
static esp_err_t description_xml_handler(httpd_req_t* req) {
  char response[2048];
  int  length = snprintf(response, sizeof(response), DESCRIPTION_XML_TEMPLATE,
                         config.StaIP,                  // URLBase
                         config.DevName,                // friendlyName
                         CONFIG_USE_MANUFACTURER,       // manufacturer
                         CONFIG_USE_MANUFACTURER_URL,   // manufacturerURL
                         CONFIG_USE_MODEL_DESCRIPTION,  // modelDescription
                         config.DevName,                // modelName
                         CONFIG_USE_DEVICE_ID,          // modelNumber
                         CONFIG_USE_DEVICE_URL,         // modelURL
                         config.DevSN,                  // serialNumber
                         config.DevSN                   // UDN
   );

  if(length < 0 || length >= sizeof(response)) { return httpd_resp_send_500(req); }

  httpd_resp_set_type(req, "application/xml");
  httpd_resp_send(req, response, length);
  return ESP_OK;
}

/* ********************************************************** */
/* Обработчик всех остальных путей (не существующих) */
static esp_err_t error_404_handler(httpd_req_t* req, httpd_err_code_t err_code) {
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, NULL, 0);
  return ESP_OK;
}


/* ********************************************************** */
/* Задача для автоматического выхода (Logout) */
static void Task_AutoLogout(void* pvParameters) {
  vTaskSuspend(xHandle_AutoLogout);

  /* Счетчик секунд автоматического выхода */
  static uint16_t counterLogout = 0;
  while(1) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    counterLogout++;
    if(counterLogout >= 300) {
      server_context.authenticated = false;
      counterLogout                = 0;
      DEBUG_PRINT(LOG_DEBUG, "Task AutoLogout", "Logout Completed");
      vTaskSuspend(xHandle_AutoLogout);
    }
  }

  DEBUG_PRINT(LOG_ERROR, "Auto Logout", "Task Stopped");
  vTaskDelete(NULL);
}


/* ********************************************************** */
/* ********************************************************** */
/* Обработчик запроса для Captive Portal */
static esp_err_t captive_portal_handler(httpd_req_t* req) {
  char        response[4096];
  const char* capPortalChecked = config.CapPortal == 2 ? "checked" : "";
  int         length           = snprintf(response, sizeof(response), CAPTIVE_PORTAL_HTML_TEMPLATE,
                                          config.DevName,   // Имя устройства
                                          config.StaSSID,   // StaSSID
                                          config.StaPSK,    // Пароль
                                          capPortalChecked  // Флаг Captive Portal
                    );

  if(length < 0 || length >= sizeof(response)) { return httpd_resp_send_500(req); }

  httpd_resp_set_type(req, "text/html");
  httpd_resp_send(req, response, length);
  return ESP_OK;
}

/* Сохранение настроек из Captive Portal */
static esp_err_t save_config_handler(httpd_req_t* req) {
  char buf[100]            = {0};
  char return_message[256] = {0};

  /* Чтение тела запроса */
  int ret                  = httpd_req_recv(req, buf, sizeof(buf) - 1);
  if(ret <= 0) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed Read Request");
    return ESP_FAIL;
  }
  buf[ret]    = '\0';

  /* Парсинг параметров */
  cJSON* json = cJSON_Parse(buf);
  if(json == NULL) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
    return ESP_FAIL;
  }

  /* Проверка DevName */
  cJSON* devNameJson = cJSON_GetObjectItem(json, "DevName");
  if(devNameJson && cJSON_IsString(devNameJson) && strlen(devNameJson->valuestring) > 0) {
    set_value_to_store("DevName", devNameJson->valuestring, NVS_TYPE_STR);
  } else {
    strncat(return_message, "Missing Device Name!\n", sizeof(return_message) - strlen(return_message) - 1);
  }

  /* Проверка StaSSID */
  cJSON* staSSIDJson = cJSON_GetObjectItem(json, "StaSSID");
  if(staSSIDJson && cJSON_IsString(staSSIDJson) && strlen(staSSIDJson->valuestring) > 0) {
    set_value_to_store("StaSSID", staSSIDJson->valuestring, NVS_TYPE_STR);
  } else {
    strncat(return_message, "Missing WiFi SSID!\n", sizeof(return_message) - strlen(return_message) - 1);
  }

  /* Проверка StaPSK */
  cJSON* staPSKJson = cJSON_GetObjectItem(json, "StaPSK");
  if(staPSKJson && cJSON_IsString(staPSKJson) && strlen(staPSKJson->valuestring) > 0) {
    set_value_to_store("StaPSK", staPSKJson->valuestring, NVS_TYPE_STR);
  } else {
    strncat(return_message, "Missing Password!\n", sizeof(return_message) - strlen(return_message) - 1);
  }

  /* Если есть отсутствующие параметры */
  if(strlen(return_message) > 0) {
    httpd_resp_send(req, return_message, strlen(return_message));
    cJSON_Delete(json);
    return ESP_OK;
  }
  cJSON_Delete(json);

  /* Все параметры присутствуют, сохраняем настройки, отключаем Captive Portal, переключаемся в режим APSTA */
  httpd_resp_send(req, "Settings Saved!\nDevice Restarting...", strlen("Settings Saved!\nDevice Restarting..."));
  config.CapPortal = 1;
  config.WiFiMode  = WIFI_MODE_APSTA;
  flag_nvs_task    = NVS_SAVE_CONFIG_TASK;
  restart();
  return ESP_OK;
}


/* ********************************************************** */
/* ********************************************************** */
/* Запуск Web сервера (передаем путь где хранятся статические файлы типа backup.json, scripts.json и подобные */
static httpd_handle_t start_http_server(const char* base_path) {
  /* Инициализация структуры контекста сервера server_context */
  memset(&server_context, 0, sizeof(struct server_context_t));
  strlcpy(server_context.base_path, base_path, sizeof(server_context.base_path));
  server_context.authenticated        = (strcmp(config.WebPsw, "") == 0);

  httpd_config_t config_http_server   = HTTPD_DEFAULT_CONFIG();
  config_http_server.max_uri_handlers = 15;
  config_http_server.stack_size       = 8192;
  config_http_server.uri_match_fn     = httpd_uri_match_wildcard;
  config_http_server.lru_purge_enable = true;

  if(httpd_start(&http_server, &config_http_server) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "HTTP Server", "Failed Start");
    return NULL;
  }

  /* Регистрация обработчиков путей запросов */
  httpd_uri_t uris[15];      /* Массив для всех обработчиков */
  size_t      uri_count = 0; /* Счетчик зарегистрированных обработчиков */

  if(config.CapPortal == 2) {
    uris[uri_count++] = (httpd_uri_t) {.uri = "/favicon.ico", .method = HTTP_GET, .handler = favicon_ico_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/saveConfig", .method = HTTP_POST, .handler = save_config_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/*", .method = HTTP_GET, .handler = captive_portal_handler, .user_ctx = &server_context};
  } else {
    uris[uri_count++] = (httpd_uri_t) {.uri = "/login", .method = HTTP_POST, .handler = login_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/", .method = HTTP_GET, .handler = index_html_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/favicon.ico", .method = HTTP_GET, .handler = favicon_ico_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/index.css", .method = HTTP_GET, .handler = index_css_gz_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/index.js", .method = HTTP_GET, .handler = index_js_gz_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/icon48.png", .method = HTTP_GET, .handler = icon48_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/icon120.png", .method = HTTP_GET, .handler = icon120_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/upload_file/*", .method = HTTP_POST, .handler = upload_file_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/download_file/*", .method = HTTP_GET, .handler = download_file_handler, .user_ctx = &server_context};
    uris[uri_count++] = (httpd_uri_t) {.uri = "/description.xml", .method = HTTP_GET, .handler = description_xml_handler, .user_ctx = &server_context};
    uris[uri_count++] =
        (httpd_uri_t) {.uri = "/ws", .method = HTTP_GET, .handler = ws_handler, .user_ctx = NULL, .is_websocket = true, .handle_ws_control_frames = true};
  }

  /* Регистрация обработчиков */
  for(size_t i = 0; i < uri_count; i++) {
    if(httpd_register_uri_handler(http_server, &uris[i]) != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "HTTP Server", "Failed Register URI: %s", uris[i].uri);
      return NULL;
    }
  }

  /* Регистрация обработчика ошибки 404 */
  if(httpd_register_err_handler(http_server, HTTPD_404_NOT_FOUND, error_404_handler) != ESP_OK) {
    DEBUG_PRINT(LOG_ERROR, "HTTP Server", "Failed Register URI: HTTPD_404_NOT_FOUND");
    return NULL;
  }

  return http_server;
}

/* ********************************************************** */
/* Соединение с точной доступа прервано - останавливаем сервера и mDNS */
static void disconnect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  stop_dns_server();
  mdns_free();
  DEBUG_PRINT(LOG_INFO, "DeInit mDNS", "");
  httpd_handle_t server = http_server;
  if(server != NULL) {
    if(httpd_stop(server) == ESP_OK) {
      http_server = NULL;
      DEBUG_PRINT(LOG_INFO, "DeInit HTTP Server", "");
    } else {
      DEBUG_PRINT(LOG_ERROR, "disconnect_handler", "HTTP Server Not Stopped");
    }
  } else {
    DEBUG_PRINT(LOG_INFO, "DeInit HTTP Server", "");
  }
}

/* Получили IP адрес, запускаем сервер и mDNS */
static void connect_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  /* Инициализации HTTP сервера */
  if(http_server == NULL) {
    http_server = start_http_server("/storage");
    if(http_server == NULL) {
      DEBUG_PRINT(LOG_ERROR, "connect_handler", "HTTP Server Not Running");
      return;
    }
    DEBUG_PRINT(LOG_INFO, "Init HTTP Server", "");
    Init_WebSocket_Server();
  }

  /* Инициализация Captive Portal или mDNS */
  if(config.CapPortal == 2) {
    start_dns_server();
  } else {
    if(mdns_init() != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "Init mDNS", "");
      return;
    }
    if(mdns_hostname_set(config.HostName) != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "Init mDNS", "Set HostName");
      return;
    }
    if(mdns_instance_name_set(CONFIG_USE_MODEL_DESCRIPTION) != ESP_OK) { DEBUG_PRINT(LOG_ERROR, "Init mDNS", "Set Instance"); }
    if(mdns_service_add("WiFi Module by PAS", "_http", "_tcp", 80, NULL, 0) != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "Init mDNS", "Add Service");
      return;
    }
    if(mdns_service_instance_name_set("_http", "_tcp", CONFIG_USE_MODEL_DESCRIPTION) != ESP_OK) {
      DEBUG_PRINT(LOG_ERROR, "Init mDNS", "Set Instance Name");
      return;
    }
    DEBUG_PRINT(LOG_INFO, "Init mDNS", "");
  }
}


/* ********************************************************** */
/* Инициализация Web Сервера */
void Init_HTTP_Server(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size == 0) { fatal_error("Init HTTP Server", "Invalid Input Data"); }

  if(config.CapPortal == 2) {
    /* Регистрируем обработчики событий */
    if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, disconnect_handler, NULL) != ESP_OK) {
      fatal_error("Init HTTP Server", "Event Registration AP Stop");
    }

    if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, connect_handler, NULL) != ESP_OK) {
      fatal_error("Init HTTP Server", "Event Registration AP Start");
    }
  } else {
    /* Регистрируем обработчики событий */
    if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, disconnect_handler, NULL) != ESP_OK) {
      fatal_error("Init HTTP Server", "Event Registration STA Disconnected");
    }

    if(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, connect_handler, NULL) != ESP_OK) {
      fatal_error("Init HTTP Server", "Event Registration STA Got IP Address");
    }

    if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, disconnect_handler, NULL) != ESP_OK) {
      fatal_error("Init HTTP Server", "Event Registration AP Stop");
    }

    if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, connect_handler, NULL) != ESP_OK) {
      fatal_error("Init HTTP Server", "Event Registration AP Start");
    }

    /* Запускаем задачу автоматического выхода */
    if(xTaskCreate(Task_AutoLogout, "Task AutoLogout", task_size, NULL, priority, &xHandle_AutoLogout) != pdPASS) {
      fatal_error("Init HTTP Server", "Task Not Started");
    }
  }

  DEBUG_PRINT(LOG_INFO, "PreInit HTTP Server", "");
}

#endif