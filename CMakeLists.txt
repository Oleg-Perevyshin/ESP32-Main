# CMakeList.txt
# Главный файл предсборщика CMake

# 1. Задаем минимальную версию CMake
cmake_minimum_required(VERSION 3.22)


# 2. Проверяем путь к ESP-IDF
message(STATUS "PROJECT |")
if(NOT DEFINED ENV{IDF_PATH})
  message(FATAL_ERROR "PROJECT | Not Set IDF_PATH")
endif()


# 3. Удаляем сгенерированные файлы и папки перед сборкой
if(EXISTS "${CMAKE_SOURCE_DIR}/.cache")
  file(REMOVE_RECURSE "${CMAKE_SOURCE_DIR}/.cache")
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/sdkconfig")
  file(REMOVE "${CMAKE_SOURCE_DIR}/sdkconfig")
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/sdkconfig.old")
  file(REMOVE "${CMAKE_SOURCE_DIR}/sdkconfig.old")
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/main/idf_component.yml")
  file(REMOVE "${CMAKE_SOURCE_DIR}/main/idf_component.yml")
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/dependencies.lock")
  file(REMOVE "${CMAKE_SOURCE_DIR}/dependencies.lock")
endif()
# if(EXISTS "${CMAKE_SOURCE_DIR}/managed_components")
#   file(REMOVE_RECURSE "${CMAKE_SOURCE_DIR}/managed_components")
# endif()


# 4. Устанавливаем код продукта и создаем переменную окружения DEVICE_CODE
if(NOT DEFINED DEVICE_CODE)
  if(DEFINED ENV{DEVICE_CODE})
    set(DEVICE_CODE "$ENV{DEVICE_CODE}")
    message(STATUS "PROJECT | Building from Project Configurator")
  else()
    set(DEVICE_CODE "01.00.000-00")
    message(STATUS "PROJECT | Building from Built-in Default")
  endif()
else()
  message(STATUS "PROJECT | Building from CMake -D Argument")
endif()
set(ENV{DEVICE_CODE} "${DEVICE_CODE}")


# 5. Добавляем главный компонент main
message(STATUS "PROJECT | Target Project ${DEVICE_CODE}")
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/main")


# 6. Добавляем все остальные компоненты из core, drivers, utilities
message(STATUS "PROJECT | Append Components")
file(GLOB CORE_MODULES_DIRS "${CMAKE_SOURCE_DIR}/components/core/*")
foreach(DIR ${CORE_MODULES_DIRS})
  if(IS_DIRECTORY "${DIR}")
    list(APPEND EXTRA_COMPONENT_DIRS "${DIR}")
    message(STATUS "PROJECT | Core Component: ${DIR}")
  endif()
endforeach()
file(GLOB DRIVERS_DIRS "${CMAKE_SOURCE_DIR}/components/drivers/*")
foreach(DIR ${DRIVERS_DIRS})
  if(IS_DIRECTORY "${DIR}")
    list(APPEND EXTRA_COMPONENT_DIRS "${DIR}")
    message(STATUS "PROJECT | Driver Component: ${DIR}")
  endif()
endforeach()
file(GLOB UTILITIES_DIRS "${CMAKE_SOURCE_DIR}/components/utilities/*")
foreach(DIR ${UTILITIES_DIRS})
  if(IS_DIRECTORY "${DIR}")
    list(APPEND EXTRA_COMPONENT_DIRS "${DIR}")
    message(STATUS "PROJECT | Utilitie Component: ${DIR}")
  endif()
endforeach()


# 7. Парсим config.yaml полностью
set(CONFIG_FILE "${CMAKE_SOURCE_DIR}/main/${DEVICE_CODE}/config.yaml")
message(STATUS "PROJECT | Config Parsing: ${CONFIG_FILE}")
if(NOT EXISTS "${CONFIG_FILE}")
  message(FATAL_ERROR "PROJECT | Not Found File: ${CONFIG_FILE}")
endif()

file(STRINGS "${CONFIG_FILE}" YAML_LINES)
set(DEPS "")
set(CORE_MODULES "")
set(DRIVERS_LIST "")
set(UTILITIES_LIST "")

set(CURRENT_SECTION "")
foreach(LINE IN LISTS YAML_LINES)
  string(STRIP "${LINE}" STRIPPED_LINE)
  if("${STRIPPED_LINE}" MATCHES "^#")
    continue()
  endif()
  
  if("${STRIPPED_LINE}" MATCHES "^dependencies:$")
    set(CURRENT_SECTION "dependencies")
  elseif("${STRIPPED_LINE}" MATCHES "^core:$")
    set(CURRENT_SECTION "core")
  elseif("${STRIPPED_LINE}" MATCHES "^drivers:$")
    set(CURRENT_SECTION "drivers")
  elseif("${STRIPPED_LINE}" MATCHES "^utilities:$")
    set(CURRENT_SECTION "utilities")
  elseif("${STRIPPED_LINE}" MATCHES "^[a-zA-Z_]+:$")
    set(CURRENT_SECTION "")
  elseif("${STRIPPED_LINE}" MATCHES "^- ")
    string(REGEX REPLACE "^- " "" ITEM "${STRIPPED_LINE}")
    if("${CURRENT_SECTION}" STREQUAL "dependencies")
      list(APPEND DEPS "${ITEM}")
    elseif("${CURRENT_SECTION}" STREQUAL "core")
      list(APPEND CORE_MODULES "${ITEM}")
    elseif("${CURRENT_SECTION}" STREQUAL "drivers")
      list(APPEND DRIVERS_LIST "${ITEM}")
    elseif("${CURRENT_SECTION}" STREQUAL "utilities")
      list(APPEND UTILITIES_LIST "${ITEM}")
    endif()
  endif()
endforeach()


# 8. Устанавливаем переменные окружения
set(ENV{CORE_MODULES} "${CORE_MODULES}")
set(ENV{DRIVERS_LIST} "${DRIVERS_LIST}")
set(ENV{UTILITIES_LIST} "${UTILITIES_LIST}")
set(ENV{WEB_UI_YAML_GZ_PATH} "${CMAKE_SOURCE_DIR}/main/${DEVICE_CODE}/web_ui.yaml.gz")
set(ENV{CERTIFICATE_PATH} "${CMAKE_SOURCE_DIR}/main/isrg_root_x1.pem")


# 9. Генерируем idf_component.yml со всеми зависимостями из ESP Component Registry
if(DEPS)
  set(IDF_COMPONENT_CONTENT "# main/idf_component.yml\n")
  string(APPEND IDF_COMPONENT_CONTENT "# Dependencies For ${DEVICE_CODE}\n")
  string(APPEND IDF_COMPONENT_CONTENT "dependencies:\n")
  foreach(DEP IN LISTS DEPS)
    string(APPEND IDF_COMPONENT_CONTENT "  ${DEP}\n")
  endforeach()
  file(WRITE "${CMAKE_SOURCE_DIR}/main/idf_component.yml" "${IDF_COMPONENT_CONTENT}")
endif()


# 10. Устанавливаем целевой чип в переменную окружения IDF_TARGET
if(NOT DEFINED IDF_TARGET)
  if(DEFINED ENV{IDF_TARGET})
    set(IDF_TARGET "$ENV{IDF_TARGET}")
  else()
    set(IDF_TARGET "esp32")
  endif()
endif()
set(ENV{IDF_TARGET} "${IDF_TARGET}")


# 11. Устанавливаем настройки по умолчанию для SDK
set(SDKCONFIG_DEFAULTS_LIST "")
if(EXISTS "${CMAKE_SOURCE_DIR}/sdkconfig.defaults")
    list(APPEND SDKCONFIG_DEFAULTS_LIST "${CMAKE_SOURCE_DIR}/sdkconfig.defaults")
endif()
set(DEVICE_SDKCONFIG "${CMAKE_SOURCE_DIR}/main/${DEVICE_CODE}/sdkconfig.defaults")
if(EXISTS "${DEVICE_SDKCONFIG}")
    list(APPEND SDKCONFIG_DEFAULTS_LIST "${DEVICE_SDKCONFIG}")
endif()
set(SDKCONFIG_DEFAULTS "${SDKCONFIG_DEFAULTS_LIST}" CACHE STRING "sdkconfig.defaults files")


# 12. Добавляет как define для C/C++ и -D флаг для компилятора
add_compile_definitions(DEVICE_CODE="${DEVICE_CODE}")


# 13. Выводим значения для тестирования
message(STATUS "PROJECT | ESP-IDF       : $ENV{IDF_PATH}")
message(STATUS "PROJECT | Product Code  : ${DEVICE_CODE}")
message(STATUS "PROJECT | Target Chip   : ${IDF_TARGET}")
message(STATUS "PROJECT | SDK Config    : ${SDKCONFIG_DEFAULTS}")
message(STATUS "PROJECT | Dependencies  : ${DEPS}")
message(STATUS "PROJECT | Core          : ${CORE_MODULES}")
message(STATUS "PROJECT | Drivers       : ${DRIVERS_LIST}")
message(STATUS "PROJECT | Utilities     : ${UTILITIES_LIST}")
message(STATUS "PROJECT |")


# 14. Подключаем ESP-IDF
include($ENV{IDF_PATH}/tools/cmake/project.cmake)


# 15. Активирем сборку с минимальным набором компонентов
idf_build_set_property(MINIMAL_BUILD ON)


# 16. Задаем имя проекта
project(ESP32_Main)
