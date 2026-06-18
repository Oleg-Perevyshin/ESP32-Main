/* components/core/config_service/main_config.h */
#include <stdint.h>
#include <string.h>

#include "common.h"
#include "system_console.h"


/* ********************************************************** */
/* Системная структура настроек модуля и экземпляр конфигурации */
typedef struct {
  uint32_t RunCnt;                     /* Количество запусков */
  char     DevSN[41];                  /* Серийный номер */
  char     DevName[16];                /* Имя устройства */
  uint8_t  DevBusID;                   /* ID модуля на шинах (CAN, LoRa...) */

  log_level_t SCLogLevel;              /* Уровень логирования UART/USB */
  log_level_t WSLogLevel;              /* Уровень логирования веб-сокета*/
  uint8_t     DebColor[3];             /* Цвет (r, g, b) */

  char     CatModID[13];               /* Новый код модуля по каталогу при обновлении прошивки */
  char     ModSN[41];                  /* Новый серийный номер */
  uint32_t ModFW;                      /* Версия прошивки */
  char     PathFW[32];                 /* Путь к файлу прошивки */

  char HostName[19];                   /* Имя хоста (AC67B22B7428.local) */
  char SrvDomain[128];                 /* Адрес сервера */

  uint8_t    ModCnt;                   /* Количество подключенных модулей */
  mod_list_t ModList[MAX_EXT_MODULES]; /* Массив всех модулей на всех шинах */
  uint8_t    TrgBusID;                 /* ID модуля, которому назначен пакет */


  char WebUser[17];                    /* Имя пользователя для доступа к закрытым областям */
  char WebPsw[17];                     /* Пароль для доступа к закрытым областям */

  uint8_t WiFiMode;                    /* Режим работы WiFi */
  uint8_t CapPortal;                   /* Флаг запуска Captive Portal (Web интерфейс начальной настройки) */

  char    StaSSID[32];                 /* SSID точки доступа для подключения устройства */
  char    StaPSK[64];                  /* Пароль точки доступа */
  uint8_t IPMode;                      /* IP адрес устройства (динамический или статический) */
  char    StaIP[16];                   /* IP адрес устройства, если IPMode установлен как STATIC_IP */
  char    StaMS[16];                   /* Маска подсети, если IPMode установлен как STATIC_IP */
  char    StaGW[16];                   /* IP адрес шлюза, если IPMode установлен как STATIC_IP */

  char ApSSID[32];                     /* SSID точки доступа для подключения устройства */
  char ApPSK[64];                      /* Пароль от точки доступа */
  char ApIP[16];                       /* IP адрес устройства, если ipMode установлен как STATIC_IP */
  char ApMS[16];                       /* Маска подсети, если ipMode установлен как STATIC_IP */
  char ApGW[16];                       /* IP адрес шлюза, если ipMode установлен как STATIC_IP */

  uint8_t Mode;                        /* Режим работы модуля */
} main_cfg_t;
extern main_cfg_t mcfg;

/* ********************************************************** */
/* Функция регистрации конфигурации */
void Init_Main_Config();
