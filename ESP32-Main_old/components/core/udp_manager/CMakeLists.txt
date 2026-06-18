# components/udp_manager/CMakeLists.txt
idf_component_register(
  SRCS
    "udp_manager.c"
  
  INCLUDE_DIRS
    "."

  REQUIRES
    esp_wifi
    common
    json
)
