# main/CMakeLists.txt
# Компонент main служит точкой входа

# Подключаем конкретный продукт и собираем исходники
set(PRODUCT_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/${DEVICE_CODE}")
if(NOT EXISTS "${PRODUCT_SOURCE_DIR}")
  message(FATAL_ERROR "MAIN | Not Found: ${PRODUCT_SOURCE_DIR}")
endif()
file(GLOB PRODUCT_SRCS "${PRODUCT_SOURCE_DIR}/*.c")


# Проверяем наличие UI папки и добавляем если есть
set(UI_SOURCES "")
set(UI_INCLUDE_DIR "")
set(EXTRA_REQUIRES "")
if(EXISTS "${PRODUCT_SOURCE_DIR}/ui")
  file(GLOB_RECURSE UI_SOURCES "${PRODUCT_SOURCE_DIR}/ui/*.c" "${PRODUCT_SOURCE_DIR}/ui/*.cpp")
  set(UI_INCLUDE_DIR "${PRODUCT_SOURCE_DIR}/ui")
  set(EXTRA_REQUIRES esp_driver_i2c esp_lvgl_port lvgl)
endif()


# Регистрируем компонент
idf_component_register(
  SRCS
    ${PRODUCT_SRCS}
    ${UI_SOURCES}

  INCLUDE_DIRS
    ${PRODUCT_SOURCE_DIR}
    ${UI_INCLUDE_DIR}

  REQUIRES
    ${EXTRA_REQUIRES}

  PRIV_REQUIRES
    esp_driver_gpio
    "$ENV{CORE_MODULES}"
    "$ENV{DRIVERS_LIST}"
    "$ENV{UTILITIES_LIST}"
)
