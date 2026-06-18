# components/drivers/SCD41/CMakeLists.txt
idf_component_register(
  SRCS
   "SCD41.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
