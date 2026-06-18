# components/wifi_manager/CMakeLists.txt
idf_component_register(
  SRCS
    "wifi_manager.c"
  
  INCLUDE_DIRS
    "."

  PRIV_INCLUDE_DIRS

  REQUIRES
    json
    esp_wifi
    esp_netif
    lwip
    common
    	
  PRIV_REQUIRES

)