# components/drivers/MCP2518FD/CMakeLists.txt
idf_component_register(
  SRCS
    "CANFD_Driver.c"
    "MCP2518FD_Utils.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_gpio
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
