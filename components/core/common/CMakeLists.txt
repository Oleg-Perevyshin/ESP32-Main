# components/core/common/CMakeLists.txt
idf_component_register(
  SRCS
    "cbor_decoder.c"
    "cbor_encoder.c"
    "common.c"
    "json_mini.c"

  INCLUDE_DIRS
    "."

  PRIV_REQUIRES
    esp_http_server
    mbedtls
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
