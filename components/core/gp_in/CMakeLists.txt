# components/core/gp_in/CMakeLists.txt
idf_component_register(
  SRCS
   "gp_in.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_adc
    esp_driver_gpio
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
