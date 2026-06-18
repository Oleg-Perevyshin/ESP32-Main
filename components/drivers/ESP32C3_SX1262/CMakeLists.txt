# components/drivers/ESP32C3_SX1262/CMakeLists.txt
idf_component_register(
  SRCS
   "ESP32C3_SX1262.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_gpio
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
