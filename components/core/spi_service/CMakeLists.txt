# components/core/spi_service/CMakeLists.txt
idf_component_register(
  SRCS
    "spi_service.c"

  INCLUDE_DIRS
    "."

  REQUIRES
    esp_driver_spi

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
