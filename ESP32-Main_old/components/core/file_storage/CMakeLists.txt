# components/file_storage/CMakeLists.txt
idf_component_register(
  SRCS
    "file_storage.c"
  INCLUDE_DIRS
    "."
  REQUIRES
    json
    littlefs
    common
)
