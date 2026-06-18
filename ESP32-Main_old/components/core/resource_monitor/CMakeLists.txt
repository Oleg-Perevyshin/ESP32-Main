idf_component_register(
  SRCS
    "resource_monitor.c"
  
  INCLUDE_DIRS
    "."

  REQUIRES
    esp_timer
    esp_system
    esp_wifi
    freertos
    common
    system_console
    
  EMBED_FILES
  
  EMBED_TXTFILES

)