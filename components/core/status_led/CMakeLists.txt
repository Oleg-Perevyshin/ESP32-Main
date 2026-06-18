# components/core/status_led/CMakeLists.txt
idf_component_register(
  SRCS
    "status_led.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_gpio
    esp_driver_rmt
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
