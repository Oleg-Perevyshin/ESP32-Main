# File System

Работа с файловой системой LittleFS на ESP-IDF.

## Особенности

- **LittleFS** — энергонезависимая файловая система для микроконтроллеров
- **Авто-кэширование** — информация о файлах кешируется в статических переменных
- **JSON API** — получение информации о файловой системе в JSON формате
- **Полный CRUD** — чтение, запись, переименование, удаление файлов

## Быстрый старт

### Инициализация

```c
void app_main(void) {
  Init_File_System();
}
```

### Чтение файла

```c
char* data = Read_File("/storage/config.json");
if(data) {
  SC_LOG_I("Read", "%s", data);
  free(data);  // Обязательно освободить память!
}
```

### Запись файла

```c
JSON* write = Write_File("/storage/log.txt", "Hello!", 6);
if(write == NULL) SC_LOG_E("Write", "Failed");
JSON_Delete(write);
```

### Удаление файла

```c
JSON* delete = Delete_File("/storage/old.txt");
if(delete) JSON_Delete(delete);
```

### Переименование файла

```c
esp_err_t err = Rename_File("/storage/old.txt", "/storage/new.txt");
```

### Получение информации о файловой системе

```c
JSON* info = File_System_Info();
if(info) {
  char* json = JSON_Print(info);
  SC_LOG_I("FS Info", "%s", json);
  free(json);
  JSON_Delete(info);
}
```

## API

| Функция | Описание |
|---------|----------|
| `Init_File_System()` | Инициализация и монтирование FS |
| `Unmount_File_System()` | Размонтирование FS |
| `File_System_Info()` | Получить JSON с информацией о FS и файлах |
| `Read_File(path)` | Прочитать файл, вернуть NULL или указатель (освободить через free!) |
| `Write_File(path, data, size)` | Записать файл |
| `Delete_File(path)` | Удалить файл |
| `Rename_File(old, new)` | Переименовать файл |

## Формат File_System_Info()

```json
{
  "Total": 1048576,
  "Used": 8192,
  "Free": 1040384,
  "FSList": [
    {"Path": "/storage/config.json", "Size": 256},
    {"Path": "/storage/log.txt", "Size": 1024}
  ]
}
```

## Ограничения

| Параметр | Значение |
|----------|----------|
| MAX_FILE_SIZE | 4096 байт |
| MAX_FILES | 50 файлов |
| MAX_PATH_LENGTH | 32 символа |

## Структура проекта

```
components/file_system/
├── file_system.h    # Заголовочный файл
├── file_system.c    # Реализация
└── README.md        # Документация
```

## Примечание

Функция `Read_File()` возвращает указатель на выделенную память. Обязательно освобождайте её через `free()` после использования!
