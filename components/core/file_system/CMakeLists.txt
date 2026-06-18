# components/core/file_system/CMakeLists.txt
idf_component_register(
  SRCS
    "file_system.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    littlefs
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
