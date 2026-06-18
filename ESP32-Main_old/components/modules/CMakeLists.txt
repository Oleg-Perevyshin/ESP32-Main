# components/gnss/CMakeLists.txt
idf_component_register(
  SRCS   
    "display.c"
    "ext_storage.c"
    "gnss.c"
    "imu.c"
    "lora.c"
    "magnetometer.c"
    "relay.c"
  INCLUDE_DIRS
    "."

  PRIV_INCLUDE_DIRS

  REQUIRES
    common
    core
    drivers
    driver
  PRIV_REQUIRES
    interfaces
)