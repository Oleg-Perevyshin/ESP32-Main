# components/drivers/ICM42688/CMakeLists.txt
idf_component_register(
  SRCS
    "ICM42688.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_gpio
    esp_timer
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
