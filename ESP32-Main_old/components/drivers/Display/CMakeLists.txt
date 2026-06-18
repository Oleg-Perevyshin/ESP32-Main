# components/ui/CMakeLists.txt
idf_component_register(
  SRCS
    "driver.c"
    "ui/display.c"
    "ui/images.c"
    "ui/screens.c"
    "ui/styles.c"
    "ui/ui.c"
   
  INCLUDE_DIRS
    "."

  PRIV_INCLUDE_DIRS

  REQUIRES
    lvgl
    
  PRIV_REQUIRES
)