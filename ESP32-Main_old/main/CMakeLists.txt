# main/CMakeLists.txt

# 1. Определяем файлы приложения
set(MAIN_SOURCES "main.c")

# 2. Путь к корню проекта (на уровень выше от build/)
set(PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")

# 3. Добавляем application файлы
if(DEVICE_CODE STREQUAL "00.00.000-00")
    set(APP_SOURCE "${PROJECT_ROOT}/applications/dev_00_00_000_00/dev_00_00_000_00.c")
    set(APP_INCLUDE "${PROJECT_ROOT}/applications/dev_00_00_000_00")
    # ДОБАВЛЯЕМ АЛГОРИТМЫ ДЛЯ nav_core
    list(APPEND MAIN_SOURCES "${PROJECT_ROOT}/applications/dev_00_00_000_00/mahony_filter.c")
    # ДОБАВЛЯЕМ Датчики
    list(APPEND MAIN_SOURCES "${PROJECT_ROOT}/components/drivers/ICM42688/driver.c")
    list(APPEND APP_INCLUDE "${PROJECT_ROOT}/components/drivers/ICM42688")
    list(APPEND APP_INCLUDE "${PROJECT_ROOT}/applications")

elseif(DEVICE_CODE STREQUAL "01.00.000-00")
    set(APP_SOURCE "${PROJECT_ROOT}/applications/dev_01_00_000_00/driver_module.c")
    set(APP_INCLUDE "${PROJECT_ROOT}/applications/dev_01_00_000_00")
    
elseif(DEVICE_CODE STREQUAL "10.00.000-00")
    # set(APP_SOURCE "${PROJECT_ROOT}/applications/dev_10_00_000_00/gimbal_app.c")
    # set(APP_INCLUDE "${PROJECT_ROOT}/applications/dev_10_00_000_00")
endif()


# 4. Проверяем и добавляем файлы
if(EXISTS "${APP_SOURCE}")
    list(APPEND MAIN_SOURCES "${APP_SOURCE}")
    message(STATUS "Added application: ${APP_SOURCE}")
else()
    message(WARNING "Application not found: ${APP_SOURCE}")
    # Можно создать заглушку или просто оставить без application
endif()

# 5. Регистрируем компонент
idf_component_register(
    SRCS ${MAIN_SOURCES}
    INCLUDE_DIRS 
        "."
        "${APP_INCLUDE}"
    REQUIRES
        json
        driver
        nvs_flash
        core
        common
        modules
)
