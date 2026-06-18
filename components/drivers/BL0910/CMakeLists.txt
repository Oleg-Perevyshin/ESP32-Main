# components/drivers/BL0910/CMakeLists.txt
idf_component_register(
  SRCS
   "BL0910.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
