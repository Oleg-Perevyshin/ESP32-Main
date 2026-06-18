/* components/core/config_service/config_service.h */
#pragma once

#include <esp_err.h>
#include <nvs_flash.h>
#include <stddef.h>

#include "main_config.h"

/* ********************************************************** */
/* Структура данных об устройстве и глобальная константа с значениями по умолчанию */
typedef struct {
  const char* cat_dev_id;
  uint32_t    dev_fw;
  const char* model_description;
  const char* server_domain;
  const char* manufacturer;
  const char* manufacturer_url;
  const char* device_url;
  const char* system_user;
  const char* system_password;
  const char* server_certificate_path;
  const char* backup_config_path;
} config_params_t;

/* Дескриптор записи NVS */
typedef struct {
  const char* key;         /* Имя ключа (до 15 символов) */
  void*       value;       /* Указатель на поле в структуре */
  nvs_type_t  type;        /* Тип данных */
  size_t      size;        /* Размер данных */
  bool        in_nvs;      /* Флаг наличия переменной в NVS */
  void (*on_update)(void); /* Колбэк при обновлении */
} nvs_entry_t;

/* Группа конфигурации */
typedef struct {
  const char*  name;           /* Имя группы */
  nvs_entry_t* section_config; /* Массив записей */
  void (*on_load)(void);       /* Колбэк после загрузки из NVS */
  void (*on_save)(void);       /* Колбэк после сохранением в NVS */
  void (*on_missing)(void);    /* Колбэк при отстутствии ключа в NVS */
  JSON* (*config_getter)(void);
} nvs_group_t;

/* ********************************************************** */
/* API сервиса */
void Init_Config_Service(const config_params_t* params);

/* Полная очистка NVS */
void Config_ClearNVS(const char* partition);

/* ********************************************************** */
esp_err_t Config_Group_Registrar(const nvs_group_t* group);
esp_err_t Config_Reset_Default(const char* group_name);
esp_err_t Config_Load_NVS(const char* group_name);
esp_err_t Config_Save_NVS(const char* group_name);

/* Обновление конфигурации из JSON с опциональным сохранением в NVS и возвратом объекта изменений */
void Config_Set(JSON* root, JSON* changes, bool is_save_nvs);

/* ********************************************************** */
/* Получение указателя на значение по ключу */
void* GetConfigParam(const char* key);

/* ********************************************************** */
/**
 * @brief Прототип функции для получения конфигурации компонента
 * @return JSON объект с конфигурацией компонента или NULL
 */
typedef JSON* (*config_getter_t)(void);

/**
 * @brief Собрать полную конфигурацию всех зарегистрированных компонентов
 * @return JSON объект со всеми конфигами или NULL
 * @note Вызывающий отвечает за удаление JSON через JSON_Delete()
 */
JSON* Get_Dev_Config(const char* group_name);

/**
 * @brief Регистрация функции получения конфигурации компонента
 * @param group_name имя компонента
 * @param getter функция получения конфигурации
 * @return ESP_OK, ESP_ERR_INVALID_ARG, ESP_ERR_NO_MEM
 */
esp_err_t Config_Register_Getter(const char* group_name, config_getter_t getter);
