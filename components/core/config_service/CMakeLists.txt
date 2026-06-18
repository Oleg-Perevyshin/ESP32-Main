# components/core/config_service/CMakeLists.txt
idf_component_register(
  SRCS
    "config_service.c"
    "main_config.c"

  INCLUDE_DIRS
    "."

  REQUIRES
    nvs_flash

  PRIV_REQUIRES
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
