# components/core/wifi_service/CMakeLists.txt
idf_component_register(
  SRCS
    "wifi_service.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_netif
    esp_wifi
    lwip
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
