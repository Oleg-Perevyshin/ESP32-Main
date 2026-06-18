# components/core/api_service/CMakeLists.txt
idf_component_register(
  SRCS
    "api_ok_err.c"
    "api_get.c"
    "api_set.c"
    "api_service.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    mbedtls
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
