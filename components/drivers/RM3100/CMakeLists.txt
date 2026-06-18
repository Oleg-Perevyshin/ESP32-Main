# components/drivers/RM3100/CMakeLists.txt
idf_component_register(
  SRCS
    "RM3100.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_gpio
    esp_timer
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
