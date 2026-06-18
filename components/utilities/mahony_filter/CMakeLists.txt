# components/utilities/mahony_filter/CMakeLists.txt
idf_component_register(
  SRCS
   "mahony_filter.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_gpio
    esp_timer
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
