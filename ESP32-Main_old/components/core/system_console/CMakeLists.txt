# components/core/system_console/CMakeLists.txt
idf_component_register(
  SRCS
    "system_console.c"   
  INCLUDE_DIRS
    "."
  REQUIRES
    driver
    api_manager
    common
    esp_driver_usb_serial_jtag
)