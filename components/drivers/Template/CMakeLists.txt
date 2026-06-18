# components/drivers/Template/CMakeLists.txt
idf_component_register(
  SRCS
   "Template.c"

  INCLUDE_DIRS
    "."

  REQUIRES

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
