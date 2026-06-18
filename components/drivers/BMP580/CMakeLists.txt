# components/drivers/BMP580/CMakeLists.txt
idf_component_register(
  SRCS
   "BMP580.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
