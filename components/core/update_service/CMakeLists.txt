# components/core/update_service/CMakeLists.txt
idf_component_register(
  SRCS
    "update_service.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    app_update
    esp_event
    littlefs
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
