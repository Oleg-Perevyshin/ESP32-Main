# components/core/system_console/CMakeLists.txt
idf_component_register(
  SRCS
    "system_console_rx.c"
    "system_console_tx.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_driver_uart
    esp_driver_usb_serial_jtag
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
