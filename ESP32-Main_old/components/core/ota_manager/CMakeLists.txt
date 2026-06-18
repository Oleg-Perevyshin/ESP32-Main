# components/ota_manager/CMakeLists.txt
idf_component_register(
  SRCS
    "ota_manager.c"
  
  INCLUDE_DIRS
    "."

  REQUIRES
    json
    
  EMBED_FILES
  
  EMBED_TXTFILES
)