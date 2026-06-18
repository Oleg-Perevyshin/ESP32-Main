/* components/core/http_service/http_server.c */
#include <esp_event.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <mdns.h>

#include "http_service.h"


/* ********************************************************** */
const char* DESCRIPTION_XML_TEMPLATE =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">\n"
    "  <specVersion>\n"
    "    <major>1</major>\n"
    "    <minor>0</minor>\n"
    "  </specVersion>\n"
    "  <URLBase>http://%s/</URLBase>\n"             /* 1: IP адрес */
    "  <device>\n"
    "    <deviceType>upnp:rootdevice</deviceType>\n"
    "    <friendlyName>%s</friendlyName>\n"         /* 2: Пользовательское имя устройства */
    "    <manufacturer>%s</manufacturer>\n"         /* 3: Производитель */
    "    <manufacturerURL>%s</manufacturerURL>\n"   /* 4: Сайт компании */
    "    <modelDescription>%s</modelDescription>\n" /* 5: Описание продукта */
    "    <modelName>%s</modelName>\n"               /* 6: Имя модкли */
    "    <modelNumber>%s</modelNumber>\n"           /* 7: Model version/number */
    "    <modelURL>%s</modelURL>\n"                 /* 8: Ссылка на страницу продукта */
    "    <serialNumber>%s</serialNumber>\n"         /* 9: Серийный номер */
    "    <UDN>uuid:%s</UDN>\n"                      /* 10: Серийный номер как UUID */
    "    <presentationURL>/</presentationURL>\n"
    "  </device>\n"
    "</root>\n";


const char* CAPTIVE_PORTAL_HTML_TEMPLATE =
    "<!DOCTYPE html>"
    "<html lang='en'>"
    "<head>"
    "<meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width, initial-scale=1.0'>"
    "<title>Connect Settings | POE-Device</title>"
    "<style>"
    "body { display: flex; justify-content: center; font-family: Arial, sans-serif; background-color: #eee; padding: 1rem; text-align: center; }"
    ".wrapper { width: 18rem; border: 1px solid #999; border-radius: 1rem; background-color: aliceblue; }"
    ".form { display: flex; flex-direction: column; padding: 0 2rem; align-items: center; }"
    ".label { display: inline-block; width: 100%%; font-weight: bold; }"
    ".input { margin: 0.5rem; padding: 0.5rem; border: 1px solid #ccc; border-radius: 0.5rem; width: 100%%; text-align: center; }"
    ".button { margin: 1rem; padding: 0.5rem; border: 0; border-radius: 0.5rem; width: 100%%; height: 2.5rem; background-color: skyblue; }"
    ".info { padding: 0.5rem 1rem; color: red; }"
    "</style>"
    "</head>"
    "<body>"
    "<div class='wrapper'><h2>Connect Settings</h2>"
    "<hr />"
    "<form id='configForm' class='form' action='/saveConfig' method='POST'>"
    "<label for='devName' class='label'>Device Name:</label>"
    "<input type='text' id='devName' name='DevName' class='input' value='%s'>"
    "<label for='staSSID' class='label'>WiFi SSID:</label>"
    "<input type='text' id='staSSID' name='StaSSID' class='input' value='%s'>"
    "<label for='staPSK' class='label'>Password:</label>"
    "<input type='password' id='staPSK' name='StaPSK' class='input' value='%s'>"
    "<button type='submit' class='button'>Save</button>"
    "</form>"
    "<hr />"
    "<div id='info' class='info'>Fill in All Fields</div>"
    "</div>"
    "<script>"
    "document.getElementById('configForm').onsubmit = async function(event) {"
    "  event.preventDefault();"
    "  const devName = document.getElementById('devName').value;"
    "  const staSSID = document.getElementById('staSSID').value;"
    "  const staPSK = document.getElementById('staPSK').value;"
    "  const jsonData = JSON.stringify({ DevName: devName, StaSSID: staSSID, StaPSK: staPSK });"
    "  const res = await fetch(this.action, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: jsonData });"
    "  const infoDiv = document.getElementById('info');"
    "  infoDiv.innerText = '';"
    "  if (res.ok) {"
    "    const message = await res.text();"
    "    infoDiv.innerText = message;"
    "  } else {"
    "    infoDiv.innerText = 'Error: ' + res.statusText;"
    "  }"
    "};"
    "</script>"
    "</body>"
    "</html>";

/* ********************************************************** */
/* Задача автоматического выхода */
TaskHandle_t xHandle_AutoLogout;

/* Экземпляр сервера */
httpd_handle_t http_server = NULL;

/* Контекст сервера */
struct server_context_t server_context;

extern const char* SYSTEM_USER;
extern const char* SYSTEM_PASSWORD;
extern const char* MANUFACTURER;
extern const char* MANUFACTURER_URL;
extern const char* DEV_ID;
extern const char* DEVICE_URL;
extern const char* MODEL_DESCRIPTION;
extern const char* SERVER_CERTIFICATE_PATH;

/* Максимальный размер загружаемого файла */
#define MAX_UPLOAD_FILE_SIZE (1300 * 1024)

/* ********************************************************** */
/* Интеграция содержимого файлов в прошивку */
extern const char          index_html_start[] asm("_binary_index_html_start");
extern const char          index_html_end[] asm("_binary_index_html_end");
extern const unsigned char favicon_ico_start[] asm("_binary_favicon_ico_start");
extern const unsigned char favicon_ico_end[] asm("_binary_favicon_ico_end");
extern const char          index_css_gz_start[] asm("_binary_index_css_gz_start");
extern const char          index_css_gz_end[] asm("_binary_index_css_gz_end");
extern const char          index_js_gz_start[] asm("_binary_index_js_gz_start");
extern const char          index_js_gz_end[] asm("_binary_index_js_gz_end");
extern const char          web_ui_yaml_gz_start[] asm("_binary_web_ui_yaml_gz_start");
extern const char          web_ui_yaml_gz_end[] asm("_binary_web_ui_yaml_gz_end");

/* ********************************************************** */
/* Вход пользователя в Web приложение */
static esp_err_t login(httpd_req_t* req) {
  if(req->method == HTTP_POST) {
    char buf[128];
    int  ret = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if(ret <= 0) {
      if(ret == HTTPD_SOCK_ERR_TIMEOUT) httpd_resp_send_408(req);
      else httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad Request");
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
      //*************** Потом удалить *******************************/
      // httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
      // httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
      // httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
      //**********************************************/
      httpd_resp_send(req, error_message, strlen(error_message));
      free(username);
      free(password);
      return ESP_OK;
    }

    /* Проверка аутентификации */
    if((strcmp(username, mcfg.WebUser) == 0 && strcmp(password, mcfg.WebPsw) == 0) ||
       (strcmp(username, SYSTEM_USER) == 0 && strcmp(password, SYSTEM_PASSWORD) == 0)) {
      server_context.authenticated = true;
      vTaskResume(xHandle_AutoLogout);
      //*************** Потом удалить *******************************/
      // httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
      // httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
      // httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
      //**********************************************/
      httpd_resp_set_hdr(req, "DevSN", mcfg.DevSN);
      httpd_resp_set_hdr(req, "Access-Control-Expose-Headers", "DevSN");
      httpd_resp_set_type(req, "text/plain");
      // httpd_resp_set_type(req, "text/yaml");
      httpd_resp_send(req, (const char*) web_ui_yaml_gz_start, web_ui_yaml_gz_end - web_ui_yaml_gz_start);
      free(username);
      free(password);
      return ESP_OK;
    }

    /* Неправильные логин или пароль */
    const char* error_message = "Access Denied!";
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_type(req, "text/plain");
    //*************** Потом удалить *******************************/
    // httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    // httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    // httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
    //**********************************************/
    httpd_resp_send(req, error_message, strlen(error_message));
    free(username);
    free(password);
    return ESP_OK;
  }
  return ESP_OK;
}

/* ********************************************************** */
/* Обработчики HTTP запросов */
static esp_err_t favicon_ico(httpd_req_t* req) {
  httpd_resp_set_type(req, "image/x-icon");
  return httpd_resp_send(req, (const char*) favicon_ico_start, favicon_ico_end - favicon_ico_start);
}

static esp_err_t index_html(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, (const char*) index_html_start, index_html_end - index_html_start);
}

static esp_err_t index_css_gz(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
  httpd_resp_set_type(req, "text/css");
  return httpd_resp_send(req, (const char*) index_css_gz_start, index_css_gz_end - index_css_gz_start);
}

static esp_err_t index_js_gz(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
  httpd_resp_set_type(req, "application/javascript");
  return httpd_resp_send(req, (const char*) index_js_gz_start, index_js_gz_end - index_js_gz_start);
}

static esp_err_t web_ui_yaml_gz(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  httpd_resp_set_type(req, "text/yaml");
  return httpd_resp_send(req, (const char*) web_ui_yaml_gz_start, web_ui_yaml_gz_end - web_ui_yaml_gz_start);
}

static esp_err_t upload_file(httpd_req_t* req) {
  /* Проверяем авторизованность пользователя */
  if(server_context.authenticated == false) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/login");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
  }

  /* Проверяем размер файла */
  if(req->content_len > MAX_UPLOAD_FILE_SIZE) {
    const char* error_message = "Large File!";
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }

  /* Проверяем расширение файла */
  const char* filename = req->uri + sizeof("/upload_file") - 1;
  const char* ext      = strrchr(filename, '.');
  if(!ext || (strcmp(ext, ".bin") != 0 && strcmp(ext, ".pem") != 0 && strcmp(ext, ".txt") != 0)) {
    const char* error_message = "Only .bin, .pem, or .txt Files Allowed!";
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }

  /* Определяем пути для сохранения файла */
  char file_path[32];
  if(strcmp(ext, ".bin") == 0) snprintf(file_path, sizeof(file_path), "/storage/%s", filename);
  else if(strcmp(ext, ".pem") == 0) snprintf(file_path, sizeof(file_path), SERVER_CERTIFICATE_PATH);
  else if(strcmp(ext, ".txt") == 0) snprintf(file_path, sizeof(file_path), "/storage/%s", filename);

  /* Создаем файл и записываем полученные данные из POST запроса */
  FILE* file = fopen(file_path, "w");
  if(!file) {
    SC_LOG_E("Upload", "Failed Create File: %s", file_path);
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
      Delete_File(file_path, false);
      const char* error_message = "Failed Receive File";
      httpd_resp_set_status(req, "500 Internal Server Error");
      httpd_resp_set_type(req, "text/plain");
      httpd_resp_send(req, error_message, strlen(error_message));
      return ESP_FAIL;
    }

    if(fwrite(buf, 1, received, file) != received) {
      fclose(file);
      Delete_File(file_path, false);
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
        SC_LOG_I("Status", "Upload Progress: %d%%", progress);
      }
    }
  }
  fclose(file);

  /* Возвращаем новую информацио о файловой системе */
  JSON* files_array = File_System_Info();
  if(!files_array) {
    const char* error_message = "Failed Create Array for File System Info";
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, error_message, strlen(error_message));
    return ESP_FAIL;
  }
  meta_data_t meta_data = {.module_sn = mcfg.DevSN, .h_code = H_OK, .a_code = A_DATA};
  WS_Send(&meta_data, files_array, LOG_INFO, "System", "Update FS");
  if(files_array) JSON_Delete(files_array);

  const char* success_message = "OK";
  httpd_resp_set_type(req, "text/plain");
  httpd_resp_send(req, success_message, strlen(success_message));
  return ESP_OK;
}

static esp_err_t description_xml(httpd_req_t* req) {
  char response[2048];
  int  length = snprintf(response, sizeof(response), DESCRIPTION_XML_TEMPLATE, mcfg.StaIP, /* URLBase */
                         mcfg.DevName,                                                     /* friendlyName */
                         MANUFACTURER,                                                     /* manufacturer */
                         MANUFACTURER_URL,                                                 /* manufacturerURL */
                         MODEL_DESCRIPTION,                                                /* modelDescription */
                         mcfg.DevName,                                                     /* modelName */
                         DEV_ID,                                                           /* modelNumber */
                         DEVICE_URL,                                                       /* modelURL */
                         mcfg.DevSN,                                                       /* serialNumber */
                         mcfg.DevSN                                                        /* UDN */
  );
  if(length < 0 || length >= sizeof(response)) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "application/xml");
  return httpd_resp_send(req, response, length);
}

esp_err_t ws_server_handler(httpd_req_t* req) {
  /* Клиент подключился */
  if(req->method == HTTP_GET) {
    SC_LOG_I("WS Server Handler", "New Connected, req: %p", req);
    return ESP_OK;
  }

  /* Получаем длину кадра */
  httpd_ws_frame_t ws_pkt = {0};
  esp_err_t        res    = httpd_ws_recv_frame(req, &ws_pkt, 0);
  if(res != ESP_OK) return res;
  if(ws_pkt.len == 0) return ESP_OK;

  /* Проверка на закрытие соединения */
  if(ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
    SC_LOG_D("WS Server Handler", "WS Server Connect Closed");
    return ESP_OK;
  }

  /* Проверяем тип пакета, принимаем только TEXT и BINARY (cbore) */
  if(ws_pkt.type != HTTPD_WS_TYPE_TEXT && ws_pkt.type != HTTPD_WS_TYPE_BINARY) return ESP_OK;

  /* Выделяем буфер и получаем данные */
  char* frame_payload = malloc(ws_pkt.len + 1);
  if(!frame_payload) {
    SC_LOG_E("WS Server Handler", "Memory Allocation Failed");
    return ESP_ERR_NO_MEM;
  }
  ws_pkt.payload = (uint8_t*) frame_payload;
  res            = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
  if(res != ESP_OK) {
    free(frame_payload);
    SC_LOG_E("WS Server Handler", "Receive Frame Failed");
    return res;
  }
  frame_payload[ws_pkt.len] = '\0';
  // SC_LOG_D("WS Server Recevier", "%s", frame_payload);

  /* Парсим JSON */
  JSON* root                = NULL;
  if(ws_pkt.type == HTTPD_WS_TYPE_TEXT) root = JSON_Parse(frame_payload);
  else if(ws_pkt.type == HTTPD_WS_TYPE_BINARY) root = CBOR_to_JSON((uint8_t*) frame_payload, ws_pkt.len);
  free(frame_payload);
  if(!root) {
    SC_LOG_E("WS Server Handler", "Failed Parse JSON");
    return ESP_FAIL;
  }

  /* Извлекаем HEADER, ARGUMENT, VALUE и проверяем поля */
  JSON* header   = JSON_GetObjectItem(root, "HEADER");
  JSON* argument = JSON_GetObjectItem(root, "ARGUMENT");
  JSON* value    = JSON_GetObjectItem(root, "VALUE");
  if(!JSON_IsType(header, JSON_CHECK_STRING) || !JSON_IsType(argument, JSON_CHECK_STRING) || !JSON_IsType(value, JSON_CHECK_OBJECT)) {
    SC_LOG_E("WS Client Event Handler", "Missing Required JSON Fields");
    JSON_Delete(root);
    return ESP_FAIL;
  }
  const char* header_str   = header->value_str;
  const char* argument_str = argument->value_str;

  /* Проверяем DevSN (используем для авторизации) и определяем целевой SN (DevSN или ModSN) */
  JSON* dev_sn             = JSON_GetObjectItem(value, "DevSN");
  if(!JSON_IsType(dev_sn, JSON_CHECK_STRING)) {
    SC_LOG_E("WS Client Event Handler", "Missing DevSN Fields");
    JSON_Delete(root);
    return ESP_FAIL;
  }
  const char* dev_sn_str = dev_sn->value_str;
  if(!validate_serial_number(dev_sn_str) || strcmp(dev_sn_str, mcfg.DevSN) != 0) {
    SC_LOG_W("WS Client Event Handler", "Invalid DevSN %s For Device %s", dev_sn_str ? dev_sn_str : "---", mcfg.DevSN);
    JSON_Delete(root);
    return ESP_FAIL;
  }
  const char* target_sn = NULL;
  JSON*       module_sn = JSON_GetObjectItem(value, "ModSN");
  if(JSON_IsType(module_sn, JSON_CHECK_STRING)) target_sn = module_sn->value_str;
  else target_sn = dev_sn_str;

  /* Преобразуем VALUE в строку */
  char* value_str = JSON_Print(value);
  if(!value_str) {
    SC_LOG_E("WS Server Handler", "Failed Convert VALUE to String");
    JSON_Delete(root);
    return ESP_FAIL;
  }

  /* Маршрутизация по заголовку */
  uint16_t    h_code    = dict_find_code(header_str, header_map);
  uint16_t    a_code    = dict_find_code(argument_str, argument_map);
  meta_data_t meta_data = {.module_sn = target_sn, .a_code = a_code, .h_code = h_code};
  if(a_code != 0) {
    switch(h_code) {
      case 0: Parser_GET(IFACE_WS, &meta_data, value_str); break;
      case 1: Parser_SET(IFACE_WS, &meta_data, value_str); break;
      case 2: Parser_OK(IFACE_WS, &meta_data, value_str); break;
      case 3: Parser_ER(IFACE_WS, &meta_data, value_str); break;
      default: SC_LOG_W("WS Server", "Unknown Header: %s", header_str); break;
    }
  } else SC_LOG_W("WS Server", "Unknown Argument");

  /* Освобождаем память */
  if(value_str) free(value_str);
  JSON_Delete(root);
  return ESP_OK;
}


/* ********************************************************** */
/* Обработчик всех остальных путей (не существующих) */
static esp_err_t error_404_handler(httpd_req_t* req, httpd_err_code_t err_code) {
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "/");
  return httpd_resp_send(req, NULL, 0);
}

/* ********************************************************** */
/* Задача для автоматического выхода (Logout) */
static void autologout_task(void* pvParameters) {
  vTaskSuspend(xHandle_AutoLogout);
  static uint16_t counterLogout = 0;
  while(1) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    counterLogout++;
    if(counterLogout >= 300) {
      server_context.authenticated = false;
      counterLogout                = 0;
      SC_LOG_D("Task AutoLogout", "Logout Completed");
      vTaskSuspend(xHandle_AutoLogout);
    }
  }
  SC_LOG_E("Auto Logout", "Task Stopped");
  vTaskDelete(NULL);
}

/* ********************************************************** */
/* ********************************************************** */
/* Обработчик запроса для Captive Portal */
static esp_err_t captive_portal(httpd_req_t* req) {
  char        response[4096];
  const char* capPortalChecked = mcfg.CapPortal == 1 ? "checked" : "";
  int         length           = snprintf(response, sizeof(response), CAPTIVE_PORTAL_HTML_TEMPLATE, mcfg.DevName, /* Имя устройства */
                                          mcfg.StaSSID,                                                           /* StaSSID */
                                          mcfg.StaPSK,                                                            /* Пароль */
                                          capPortalChecked                                                        /* Флаг Captive Portal */
  );
  if(length < 0 || length >= sizeof(response)) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "text/html");
  httpd_resp_send(req, response, length);
  return ESP_OK;
}

/* Сохранение настроек из Captive Portal */
static esp_err_t save_config(httpd_req_t* req) {
  char buf[256]            = {0};
  char return_message[256] = {0};
  return_message[0]        = '\0';

  /* Проверка размера запроса */
  if(req->content_len > sizeof(buf) - 1) {
    httpd_resp_send_err(req, HTTPD_413_CONTENT_TOO_LARGE, "Payload Too Large");
    return ESP_FAIL;
  }

  /* Чтение тела запроса */
  int ret = httpd_req_recv(req, buf, sizeof(buf) - 1);
  if(ret <= 0) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed Read Request");
    return ESP_FAIL;
  }
  buf[ret]   = '\0';

  /* Парсинг параметров */
  JSON* json = JSON_Parse(buf);
  if(json == NULL) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
    return ESP_FAIL;
  }

  /* Проверка DevName (макс 15 символов + '\0') */
  JSON* devNameJson = JSON_GetObjectItem(json, "DevName");
  if(JSON_IsType(devNameJson, JSON_CHECK_STRING) && devNameJson->value_str && devNameJson->value_str[0] != '\0') {
    if(strlen(devNameJson->value_str) < sizeof(mcfg.DevName)) {
      strlcpy(mcfg.DevName, devNameJson->value_str, sizeof(mcfg.DevName));
    } else strncat(return_message, "Device Name Too Long!\n", sizeof(return_message) - strlen(return_message) - 1);
  } else strncat(return_message, "Missing Device Name!\n", sizeof(return_message) - strlen(return_message) - 1);

  /* Проверка StaSSID (макс 32 символа стандарта WiFi) */
  JSON* staSSIDJson = JSON_GetObjectItem(json, "StaSSID");
  if(JSON_IsType(staSSIDJson, JSON_CHECK_STRING) && staSSIDJson->value_str && staSSIDJson->value_str[0] != '\0') {
    if(strlen(staSSIDJson->value_str) <= 32) {
      strlcpy(mcfg.StaSSID, staSSIDJson->value_str, sizeof(mcfg.StaSSID));
    } else strncat(return_message, "WiFi SSID Too Long (max 32 chars)!\n", sizeof(return_message) - strlen(return_message) - 1);
  } else strncat(return_message, "Missing WiFi SSID!\n", sizeof(return_message) - strlen(return_message) - 1);

  /* Проверка StaPSK (пароль WiFi, минимум 8 символов) */
  JSON* staPSKJson = JSON_GetObjectItem(json, "StaPSK");
  if(JSON_IsType(staPSKJson, JSON_CHECK_STRING) && staPSKJson->value_str && staPSKJson->value_str[0] != '\0') {
    size_t pass_len = strlen(staPSKJson->value_str);
    if(pass_len >= 8 && pass_len < sizeof(mcfg.StaPSK)) {
      strlcpy(mcfg.StaPSK, staPSKJson->value_str, sizeof(mcfg.StaPSK));
    } else if(pass_len < 8) strncat(return_message, "Password Too Short (min 8 chars)!\n", sizeof(return_message) - strlen(return_message) - 1);
    else strncat(return_message, "Password Too Long!\n", sizeof(return_message) - strlen(return_message) - 1);
  } else strncat(return_message, "Missing Password!\n", sizeof(return_message) - strlen(return_message) - 1);

  /* Если есть ошибки - отправляем и выходим */
  if(strlen(return_message) > 0) {
    httpd_resp_send(req, return_message, strlen(return_message));
    JSON_Delete(json);
    return ESP_OK;
  }

  /* Все параметры валидны, сохраняем настройки, отключаем Captive Portal, переключаемся в режим APSTA */
  JSON_Delete(json);
  mcfg.CapPortal = 1;
  mcfg.WiFiMode  = WIFI_MODE_APSTA;
  httpd_resp_send(req, "Settings Saved!\nDevice Restarting...", strlen("Settings Saved!\nDevice Restarting..."));
  vTaskDelay(pdMS_TO_TICKS(100));
  Config_Save_NVS("CFG");
  WiFi_Callback_Mode_Changed();
  return ESP_OK;
}

/* ********************************************************** */
/* ********************************************************** */
typedef struct {
  const char*    uri;
  httpd_method_t method;
  esp_err_t (*handler)(httpd_req_t*);
  bool is_websocket;
} uri_handler_t;

/* Таблица обработчиков для Captive Portal: */
static const uri_handler_t captive_handlers[] = {
    {"/favicon.ico", HTTP_GET, favicon_ico, false},
    {"/saveConfig", HTTP_POST, save_config, false},
    {"/*", HTTP_GET, captive_portal, false},
};

/* Таблица обработчиков для нормального режима: */
static const uri_handler_t normal_handlers[] = {
    {"/login", HTTP_POST, login, false},
    {"/", HTTP_GET, index_html, false},
    {"/favicon.ico", HTTP_GET, favicon_ico, false},
    {"/index.css", HTTP_GET, index_css_gz, false},
    {"/index.js", HTTP_GET, index_js_gz, false},
    {"/web_ui.yaml", HTTP_GET, web_ui_yaml_gz, false},
    {"/upload_file/*", HTTP_POST, upload_file, false},
    {"/description.xml", HTTP_GET, description_xml, false},
    {"/ws", HTTP_GET, ws_server_handler, true},
};

/* Запуск Web сервера (передаем путь где хранятся статические файлы типа backup.json, scripts.json и подобные */
static httpd_handle_t start_http_server(const char* base_path) {
  /* Инициализация структуры контекста сервера server_context */
  memset(&server_context, 0, sizeof(struct server_context_t));
  strlcpy(server_context.base_path, base_path, sizeof(server_context.base_path));
  server_context.authenticated        = (strcmp(mcfg.WebPsw, "") == 0);

  httpd_config_t config_http_server   = HTTPD_DEFAULT_CONFIG();
  config_http_server.max_uri_handlers = 15;
  config_http_server.stack_size       = 8192;
  config_http_server.uri_match_fn     = httpd_uri_match_wildcard;
  config_http_server.lru_purge_enable = true;
  if(httpd_start(&http_server, &config_http_server) != ESP_OK) {
    SC_LOG_E("HTTP Server", "Failed Start");
    return NULL;
  }

  /* Регистрация обработчиков запросов */
  const uri_handler_t* handlers;
  size_t               handler_count;
  if(mcfg.CapPortal == 1) {
    handlers      = captive_handlers;
    handler_count = sizeof(captive_handlers) / sizeof(captive_handlers[0]);
  } else {
    handlers      = normal_handlers;
    handler_count = sizeof(normal_handlers) / sizeof(normal_handlers[0]);
  }
  for(size_t i = 0; i < handler_count; i++) {
    httpd_uri_t uri = {
        .uri                      = handlers[i].uri,
        .method                   = handlers[i].method,
        .handler                  = handlers[i].handler,
        .user_ctx                 = &server_context,
        .is_websocket             = handlers[i].is_websocket,
        .handle_ws_control_frames = handlers[i].is_websocket,
    };
    if(httpd_register_uri_handler(http_server, &uri) != ESP_OK) {
      SC_LOG_E("HTTP Server", "Failed Register URI: %s", handlers[i].uri);
      return NULL;
    }
  }

  /* Регистрация обработчика ошибки 404 */
  if(httpd_register_err_handler(http_server, HTTPD_404_NOT_FOUND, error_404_handler) != ESP_OK) {
    SC_LOG_E("HTTP Server", "Failed Register URI: HTTPD_404_NOT_FOUND");
    return NULL;
  }

  return http_server;
}

/* ********************************************************** */
/* Соединение с точной доступа прервано - останавливаем сервера и mDNS */
static void disconnect_http_server_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  stop_dns_server();
  mdns_free();
  SC_LOG_I("DeInit mDNS", "");
  httpd_handle_t server = http_server;
  if(server != NULL) {
    if(httpd_stop(server) == ESP_OK) {
      http_server = NULL;
      SC_LOG_I("DeInit HTTP Server", "");
    } else SC_LOG_E("HTTP Server", "Not Stopped");
  } else SC_LOG_I("DeInit HTTP Server", "");
}

/* Получили IP адрес, запускаем сервер и mDNS */
static void connect_http_server_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
  /* Инициализации HTTP сервера */
  if(http_server == NULL) {
    http_server = start_http_server("/storage");
    if(http_server == NULL) return SC_LOG_E("connect_http_server_handler", "HTTP Server Not Running");
    SC_LOG_I("Init HTTP Server", "");
  }

  /* Инициализация Captive Portal или mDNS */
  if(mcfg.CapPortal == 0) {
    if(mdns_init() != ESP_OK) return SC_LOG_E("Init mDNS", "");
    if(mdns_hostname_set(mcfg.HostName) != ESP_OK) return SC_LOG_E("Init mDNS", "Set HostName");
    if(mdns_instance_name_set(MODEL_DESCRIPTION) != ESP_OK) return SC_LOG_E("Init mDNS", "Set Instance");
    if(mdns_service_add("WiFi Module by PAS", "_http", "_tcp", 80, NULL, 0) != ESP_OK) return SC_LOG_E("Init mDNS", "Add Service");
    if(mdns_service_instance_name_set("_http", "_tcp", MODEL_DESCRIPTION) != ESP_OK) return SC_LOG_E("Init mDNS", "Set Instance Name");
    SC_LOG_I("Init mDNS", "");
  } else start_dns_server();
}

/* ********************************************************** */
/* Инициализация Web Сервера */
void Init_HTTP_Server(uint8_t priority, size_t task_size) {
  if(priority > configMAX_PRIORITIES - 1 || task_size < 2048) Fatal_Error("Init HTTP Server", "Invalid Input Data");

  if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, disconnect_http_server_handler, NULL) != ESP_OK) {
    Fatal_Error("Init HTTP Server", "Event Registration APSTA Disconnected");
  }
  if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, connect_http_server_handler, NULL) != ESP_OK) {
    Fatal_Error("Init HTTP Server", "Event Registration APSTA Connected");
  }

  if(mcfg.CapPortal == 0) {
    if(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, disconnect_http_server_handler, NULL) != ESP_OK) {
      Fatal_Error("Init HTTP Server", "Event Registration STA Disconnected");
    }
    if(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, connect_http_server_handler, NULL) != ESP_OK) {
      Fatal_Error("Init HTTP Server", "Event Registration STA Got IP Address");
    }
    if(xTaskCreate(autologout_task, "Task AutoLogout", task_size, NULL, priority, &xHandle_AutoLogout) != pdPASS) {
      Fatal_Error("Init HTTP Server", "Task Not Started");
    }
  }

  Init_WebSocket();

  SC_LOG_I("Init HTTP Server", "");
}
