# components/core/CMakeLists.txt
idf_component_register(
  SRCS
    "file_storage/file_storage.c"
    "http_client/http_client.c"
    "http_client/ws_client.c"
    "http_server/http_server.c"
    "http_server/ws_server.c"
    "http_server/dns_server.c"
    "led_status/led_status.c"
    "nvs_storage/nvs_storage.c"
    "ota_manager/ota_manager.c"
    "resource_monitor/resource_monitor.c"
    "system_console/system_console.c"
    "udp_manager/udp_manager.c"
    "wifi_manager/wifi_manager.c"
    
  INCLUDE_DIRS
    "file_storage"
    "http_client"
    "http_server"
    "led_status"
    "nvs_storage"
    "ota_manager"
    "resource_monitor"
    "system_console"
    "udp_manager"
    "wifi_manager"

  REQUIRES
    driver
    esp_system
    esp_timer
    json
    nvs_flash
    esp_wifi
    drivers
    littlefs
    common
    esp_http_server
    app_update
    mdns
    esp-tls
    esp_http_client
    esp_websocket_client
    interfaces

  EMBED_FILES
    "http_server/web/index.css.gz"
    "http_server/web/index.js.gz"
    "http_server/data/icon48.png"
    "http_server/data/icon120.png"
    "http_server/data/favicon.ico"

  EMBED_TXTFILES
    "http_server/web/index.html"

)
