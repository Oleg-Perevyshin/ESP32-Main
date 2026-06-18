# components/http_server/CMakeLists.txt
idf_component_register(
  SRCS
    "http_server.c"
    "ws_server.c"
    "dns_server.c"
  
  INCLUDE_DIRS
    "."

  REQUIRES
    driver
    json
    esp_wifi
    esp_http_server
    app_update
    mdns
    lwip
    common
    

  EMBED_FILES
    "web/index.css.gz"
    "web/index.js.gz"
    "data/icon48.png"
    "data/icon120.png"
    "data/favicon.ico"
  
  EMBED_TXTFILES
    "web/index.html"

)