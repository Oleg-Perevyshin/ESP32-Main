# components/http_client/CMakeLists.txt
idf_component_register(
  SRCS
    "http_client.c"
    "ws_client.c"
  
  INCLUDE_DIRS
    "."

  REQUIRES
    esp_http_client
    esp_websocket_client
    lwip
    mbedtls
    esp_wifi
    common
    esp_http_server
    esp-tls
    interfaces

  EMBED_FILES

  EMBED_TXTFILES

)