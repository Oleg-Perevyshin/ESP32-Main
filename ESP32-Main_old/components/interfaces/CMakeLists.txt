# components/interfaces/CMakeLists.txt
idf_component_register(
  SRCS
    "_can_bus.c"
    "_i2c_bus.c"
    "_spi_bus.c"
  INCLUDE_DIRS
    "."

  PRIV_INCLUDE_DIRS

  REQUIRES
    common
    core
    driver
    drivers
    modules
)
