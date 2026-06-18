# components/drivers/CMakeLists.txt
idf_component_register(
  SRCS
    "TAU951M-P2/driver.c"
    "RM3100/driver.c"
    "MCP28xxFD/driver.c"
    "MCP28xxFD/data_handler.c"
    "W25N01/driver.c"
    "ESP32C3-SX1262/driver.c"
    "E32-433T33D/driver.c"
    "Display/driver.c"

  INCLUDE_DIRS 
    "TAU951M-P2"
    "RM3100"
    "MCP28xxFD"
    "W25N01"
    "ESP32C3-SX1262"
    "E32-433T33D"
    "Display"

  REQUIRES
    driver
    spi_nand_flash
    json
    nvs_flash
    core
    interfaces
    mbedtls
)
