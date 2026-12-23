# PocketManga

Mihon-подобное приложение для чтения манги на электронной книге **PocketBook PB618 (Basic Lux 4)** с E-Ink экраном 758×1024 (16 градаций серого) и прошивкой Firmware 6.x.

Также включает эмулятор для Linux (X11) для быстрой разработки и тестирования.

## Возможности

- **Поиск манги** по подключённым Lua-расширениям (в комплекте: **MangaDex** и **MangaLib**).
- **Загрузка глав** на устройство или microSD в формате **CBZ** (ZIP без сжатия `STORE` для быстрого чтения на слабом CPU, с опцией автоматического сжатия и перевода страниц в оттенки серого под экран PB618).
- **Библиотека** (сетка 3×3 с пагинацией, фильтр «Все / Скачанные», кэширование миниатюр обложек).
- **Просмотр манги** с 3-страничным кэшем в ОЗУ, автообрезкой белых полей, дизерингом под 16 градаций серого, режимами *В экран / По ширине / Разворот / Вебтун*, RTL/LTR, управлением тачем/свайпами и **физическими кнопками**.
- **Отслеживание прогресса** по главам и страницам в SQLite (`PRAGMA journal_mode=TRUNCATE` для надёжности на FAT32/microSD).
- **Закладки** на конкретные страницы с быстрым переходом и удалением.
- **E-Ink оптимизации**: частичные обновления (`PartialUpdate` / `SoftUpdate`), автоматический `FullUpdate` каждые *N* страниц для снятия гостинга, отсутствие анимаций и холостых перерисовок.
- **Загружаемые переводы интерфейса**: по умолчанию русский (`locales/ru.json`), английский (`locales/en.json`), можно добавлять любые свои `.json` файлы.

## Установка на PocketBook PB618

1. Скопируйте содержимое папки `dist/pb618/` в корень внутренней памяти книги (`/mnt/ext1/`):
   - `/mnt/ext1/applications/PocketManga.app`
   - `/mnt/ext1/PocketManga/cacert.pem`
   - `/mnt/ext1/PocketManga/fonts/`
   - `/mnt/ext1/PocketManga/locales/`
   - `/mnt/ext1/PocketManga/extensions/`
2. Запустите **PocketManga** из меню «Приложения» на книге.

> Скачанные главы сохраняются в `/mnt/ext1/PocketManga/downloads/` (или `/mnt/ext2/PocketManga/downloads/` при выборе microSD в настройках).

## Пользовательские переводы (`locales/*.json`)

Положите свой JSON-файл в папку `PocketManga/locales/` (например `PocketManga/locales/uk.json`):

```json
{
  "_meta": {
    "code": "uk",
    "name": "Українська"
  },
  "nav.library": "Бібліотека",
  "common.page_of": "Стор. {0} з {1}"
}
```

Перевод автоматически появится в разделе **Настройки → Язык интерфейса**. Отсутствующие ключи берутся из `ru.json`.

## Написание своих расширений (`extensions/*.lua`)

Расширение — это скрипт на **Lua 5.4** в папке `PocketManga/extensions/`, возвращающий таблицу с метаданными и 4 функциями:

```lua
local M = {
    id = "my_source",
    name = "My Source",
    version = "1.0",
    lang = "ru",
    base_url = "https://example.com"
}

function M.search(query, page, opts)
    -- returns { items = { { id, title, alt_title, author, description, status, cover_url } }, has_more = bool }
end

function M.get_manga(id)
    -- returns { id, title, alt_title, author, description, status, cover_url }
end

function M.get_chapters(manga_id, opts)
    -- returns array of { id, volume, number, title, scanlator, lang, sort_order }
end

function M.get_pages(chapter_id, opts)
    -- returns array of { url, referer, user_agent } (or plain URL strings)
end

return M
```

Доступные встроенные модули хоста (на C/C++):
- `http.get(url, headers)` / `http.post(url, body, headers)` → `{ status, body, error, ok }`
- `json.decode(str)` / `json.encode(tbl)` (на базе `yyjson`)
- `html.parse(str)` → узел с методами `:select(css)`, `:text()`, `:attr(name)`
- `url.encode(str)`
- `log.info(msg)` / `log.warn(msg)` / `log.error(msg)`

После добавления нового файла нажмите **Настройки → Перезагрузить расширения**.

## Сборка из исходников

### Десктоп (Linux X11 эмулятор + тесты)
```bash
./scripts/build_desktop.sh
./build_desktop/pocketmanga
```

### Кросс-компиляция под PocketBook PB618 (SDK-B288)
```bash
./scripts/fetch_sdk.sh
./scripts/build_pb618.sh
```
Готовый комплект появится в `dist/pb618/`.
