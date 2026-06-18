# components/utilities/poe_canfd/CMakeLists.txt
idf_component_register(
  SRCS
   "poe_canfd.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_gpio
    mbedtls
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
