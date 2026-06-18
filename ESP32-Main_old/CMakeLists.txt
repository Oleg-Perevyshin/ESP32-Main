cmake_minimum_required(VERSION 3.16)

# 1. Устанавливаем device code
set(DEVICE_CODE "10.00.000-00")

# 2. Определяем APP_TYPE здесь
if(DEVICE_CODE STREQUAL "00.00.000-00")
    set(APP_TYPE "dev_00_00_000_00")
elseif(DEVICE_CODE STREQUAL "01.00.000-00")
    set(APP_TYPE "dev_01_00_000_00")
elseif(DEVICE_CODE STREQUAL "10.00.000-00")
    set(APP_TYPE "dev_10_00_000_00")
endif()

# 3. Генерация в верхнем регистре
string(TOUPPER "${APP_TYPE}" APP_TYPE_UPPER)

# 4. Глобальные defines для ВСЕХ компонентов
add_compile_definitions(
    DEVICE_CODE="${DEVICE_CODE}"
    ${APP_TYPE_UPPER}=1
)
message(STATUS ">>> Building for device: ${DEVICE_CODE}")
message(STATUS ">>> App type: ${APP_TYPE}")
message(STATUS ">>> App define: ${APP_TYPE_UPPER}=1")

# ==== ГЕНЕРАЦИЯ idf_component.yml НА ОСНОВЕ APP_TYPE ====
set(COMPONENT_YML "${CMAKE_SOURCE_DIR}/main/idf_component.yml")
file(WRITE "${COMPONENT_YML}"
    "# Auto Generated for ${APP_TYPE}\n"
    "dependencies:\n"
    "  idf: ^5.5.0\n"
    "  espressif/esp_websocket_client: ^1.6.0\n"
    "  espressif/mdns: ^1.9.1\n"
    "  joltwallet/littlefs: ^1.20.3\n"
    "  espressif/spi_nand_flash: ^0.15.0\n"
    "  espressif/dhara: ^0.1.0\n"
)
# Условные зависимости
if(DEVICE_CODE STREQUAL "00.00.000-00")
file(APPEND "${COMPONENT_YML}" "# No LVGL for NavCore\n")
elseif(DEVICE_CODE STREQUAL "01.00.000-00")
file(APPEND "${COMPONENT_YML}" "# Motor controller specific\n")
elseif(DEVICE_CODE STREQUAL "11.00.000-00")
file(APPEND "${COMPONENT_YML}" "  lvgl/lvgl: ^9.4.0\n")
endif()
message(STATUS "Generated: ${COMPONENT_YML}")

# Настраиваем sdkconfig.defaults
set(SDKCONFIG_DEFAULTS
    "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults"
    "${CMAKE_CURRENT_LIST_DIR}/products/${DEVICE_CODE}.sdkconfig.defaults"
    CACHE STRING "sdkconfig.defaults files" FORCE
)

if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/products/${DEVICE_CODE}.sdkconfig.defaults")
    message(FATAL_ERROR "Device configuration not found: ${DEVICE_CODE}.sdkconfig.defaults")
endif()

# ==== ESP-IDF ====
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp-basic)

