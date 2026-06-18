# components/core/http_service/CMakeLists.txt
idf_component_register(
  SRCS
    "client_http.c"
    "server_dns.c"
    "server_http.c"
    "service_ws.c"
    "udp.c"

  INCLUDE_DIRS
    "."

  REQUIRES
    esp_http_server
    esp_wifi
    lwip
    mdns
  
  PRIV_REQUIRES
    esp_event
    esp_http_client
    esp_websocket_client
    mbedtls
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"

  EMBED_FILES
    "web/index.css.gz"
    "web/index.js.gz"
    "data/favicon.ico"
    "$ENV{WEB_UI_YAML_GZ_PATH}"

  EMBED_TXTFILES
    "web/index.html"
    "$ENV{CERTIFICATE_PATH}"
)
