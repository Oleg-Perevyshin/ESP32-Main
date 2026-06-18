# components/drivers/SGP41/CMakeLists.txt
idf_component_register(
  SRCS
    "SGP41.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
