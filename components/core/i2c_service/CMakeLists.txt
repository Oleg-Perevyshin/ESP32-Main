# components/core/i2c_service/CMakeLists.txt
idf_component_register(
  SRCS
    "i2c_service.c"

  INCLUDE_DIRS
    "."

  REQUIRES
    esp_driver_i2c

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
