# AGENTS.md

Guidelines for AI coding agents working on **PocketManga** — a Mihon-inspired manga reader for the **PocketBook PB618 (Basic Lux 4)** E-Ink e-reader, with a Linux X11 desktop emulator for fast local development and testing.

## Target Device Profile

- **Model:** PocketBook PB618 (Basic Lux 4)
- **SoC / ABI:** Allwinner B288, dual-core ARM Cortex-A7 @ 1 GHz (`armv7-a`, `VFPv3`, `NEONv1`, **`softfp`**, `arm-obreey-linux-gnueabi`)
- **RAM:** 512 MB (assume ~150–250 MB usable for the app)
- **Display:** 6" E-Ink Carta, **758 × 1024**, 16 grayscale levels (212 DPI), capacitive touch + physical buttons (`IV_KEY_PREV/NEXT`, `OK`, `BACK`, D-pad)
- **Storage:** 8 GB internal (`/mnt/ext1`, FAT32) + optional microSD (`/mnt/ext2`, FAT32)
- **OS / Firmware:** Linux 3.10+, PocketBook Firmware 6.x (`libinkview.so`, `libstdc++.so.6.0.22`)
- **On-device paths:**
  - Binary: `/mnt/ext1/applications/PocketManga.app`
  - Data / config / DB / log / assets: `/mnt/ext1/PocketManga/` (`pocketmanga.db`, `config.json`, `pocketmanga.log`, `cacert.pem`, `fonts/`, `locales/`, `extensions/`, `covers/`, `downloads/`)

## Repository Structure

```
src/
  core/        Platform-independent services (POSIX fs, log, config, i18n, SQLite DB,
               libcurl+mbedTLS HTTP client, CBZ STORE writer/reader, image pipeline, downloader)
  extensions/  HTML/CSS selector parser, sandboxed Lua 5.4 host, ExtensionManager
  platform/    Platform interface + InkView (PB618) and X11 (desktop emulator) backends
  ui/          8-bit grayscale Canvas (FreeType2 + glyph cache), App loop, theme, screens:
               library, browse, manga, reader, bookmarks, downloads, settings
  main.cpp     Entry point
assets/
  cacert.pem   Bundled TLS root CAs for mbedTLS
  fonts/       LiberationSans-Regular/Bold.ttf (Cyrillic + Latin)
  locales/     ru.json (default/fallback), en.json (plus user-supplied *.json on device)
  extensions/  mangadex.lua, mangalib.lua
cmake/
  pocketbook_b288.cmake  Cross-compilation toolchain file (SDK-B288)
  dependencies.cmake     FetchContent static deps (Lua, yyjson, SQLite3, miniz, stb, libwebp, mbedTLS, curl)
scripts/
  fetch_sdk.sh       Shallow-clones pocketbook/SDK_6.3.0 (branch 6.5) into sdk/SDK_6.3.0
  pb_gcc_wrap.sh     Isolates LD_LIBRARY_PATH to SDK-B288/usr/lib for cross-gcc only
  pb_gxx_wrap.sh     Isolates LD_LIBRARY_PATH to SDK-B288/usr/lib for cross-g++ only
  build_desktop.sh   Builds build_desktop/pocketmanga and runs pocketmanga_tests
  build_pb618.sh     Cross-compiles, strips, verifies ELF/NEEDED, and packages dist/pb618/
tests/
  test_core.cpp      Unit + live integration tests (DB, i18n, CBZ/image, HTML selector, Lua sources)
```

## Build, Test, and Verification Commands

1. **Fetch SDK (once):**
   ```bash
   ./scripts/fetch_sdk.sh
   ```
   Clones `pocketbook/SDK_6.3.0` (branch `6.5`, shallow) into `sdk/SDK_6.3.0` (gitignored).

2. **Desktop build & tests (always run after changes):**
   ```bash
   ./scripts/build_desktop.sh
   ./build_desktop/pocketmanga   # Optional manual X11 emulator run
   ```
   Runs `ctest --test-dir build_desktop --output-on-failure`, which includes **live** HTTPS requests to MangaDex and MangaLib via the bundled `libcurl + mbedTLS + cacert.pem`.

3. **PB618 cross-compile, strip, and package:**
   ```bash
   ./scripts/build_pb618.sh
   ```
   Outputs ready-to-deploy tree to `dist/pb618/`. Always verify the printed diagnostics:
   - `file dist/pb618/applications/PocketManga.app`: `ELF 32-bit LSB executable, ARM, EABI5 ... stripped`
   - `readelf -A`: `Tag_CPU_arch: v7`, `VFPv3`, `NEONv1`, and **no** `Tag_ABI_VFP_args: VFP registers` (must remain **`softfp`**)
   - `readelf -d | grep NEEDED`: **only** firmware system libraries: `libinkview.so`, `libpthread.so.0`, `libz.so.1`, `libfreetype.so.6`, `libdl.so.2`, `libstdc++.so.6`, `libm.so.6`, `libgcc_s.so.1`, `libc.so.6`, `ld-linux.so.3` (never `libcurl.so`, `libssl.so*`, `libwebp.so`).

## Critical Constraints & Known Pitfalls

- **C++14 only, no `<filesystem>`:** Must stay compatible with GCC 6.3.0 and firmware `libstdc++.so.6.0.22`. Do not use C++17/20 features (`std::filesystem`, `std::optional`, `std::string_view`, structured bindings). Use `src/core/fs_util.hpp` (POSIX) instead.
- **Cross-compiler wrappers:** `SDK-B288`'s `arm-obreey-linux-gnueabi-clang++` needs `libtinfo.so.5` (absent on modern hosts), while `gcc`/`g++` 6.3.0 work using `libmpfr.so.4`, `libmpc.so.3`, and `libgmp.so.10` inside `SDK-B288/usr/lib/`. Never export `SDK-B288/usr/lib` globally into `LD_LIBRARY_PATH` (it contains outdated `libexpat`/`libffi`/`libglib` that break host tools); keep it isolated inside `scripts/pb_gcc_wrap.sh` and `scripts/pb_gxx_wrap.sh`.
- **Static third-party dependencies:** `libcurl 8.11.1`, `mbedTLS 3.6.2`, `Lua 5.4.7`, `yyjson 0.10.0`, `SQLite3`, `miniz 3.0.2`, `libwebp 1.4.0` (decoder only), and `stb` are all statically linked to avoid conflicts with outdated firmware libraries. Keep `CURL_ENABLE_EXPORT_TARGET=OFF` and `CURL_DISABLE_WEBSOCKETS=ON` in `cmake/dependencies.cmake`.
- **stb header version:** The pinned `stb` commit provides `stb_image_resize.h` (`stbir_resize_uint8`), **not** `stb_image_resize2.h`. `libwebp` headers live under `${webp_src_SOURCE_DIR}/src`.
- **InkView panel offset quirk (FW 6.x):** If the system status panel is not disabled, InkView wraps the framebuffer vertically by `PanelHeightFBOffset()` (+75 px at 212 DPI), pushing bottom controls to the top edge of the screen. Always call `SetPanelType(PANEL_DISABLED)` and `SetClip(0, 0, w_, h_)` in `EVT_INIT` (before `init_framebuffer()`), `EVT_SHOW`, after `OpenKeyboard`, and before every `flush_*()` in `src/platform/inkview_platform.cpp`.
- **E-Ink & memory discipline:**
  - Strictly event-driven rendering (no continuous repaint loops or animations).
  - Paginated lists/grids instead of heavy scrolling (`LibraryScreen` uses a **3×2** portrait grid, 6 cards per page).
  - `ReaderScreen` keeps at most a 3-page RAM cache (`prev`/`current`/`next`) and triggers `FullUpdate()` every `config.full_update_every` pages to clear ghosting.
  - Downloaded chapters use **CBZ `STORE`** (`MZ_NO_COMPRESSION`) to avoid CPU decompression overhead during reading.
  - SQLite uses `PRAGMA journal_mode=TRUNCATE` (WAL is unsafe on FAT32/microSD).
  - Download worker uses a single background thread to preserve CPU/Wi-Fi/battery.
- **Cover thumbnails:** Always render covers with `Canvas::blit_gray_cover()` (aspect-fill with centered crop) — never `blit_gray_scaled()` for covers, or portrait manga covers get distorted. `App::get_cover()` caches all covers at a fixed portrait size (`230 × 328`, suffix `_v2.pmgr`). If you change the cached cover size/format, bump the cache suffix so devices regenerate cleanly.
- **X11 macro collisions:** `X11/Xlib.h` defines `None` and `KeyPress` as macros that clash with `pm::Key::None` and `pm::InputType::KeyPress`. Keep the `#undef None` / `#undef KeyPress` block in `src/platform/x11_platform.cpp`.
- **Debugging on device:** Ask the user for `/mnt/ext1/PocketManga/pocketmanga.log` and screenshots when troubleshooting PB618 issues. `init_framebuffer()` logs screen dimensions, `PanelHeight()`, `PanelHeightFBOffset()`, `GetPanelType()`, and `GetCanvas()` info on startup.

## Localization (`i18n`)

- All user-visible UI strings must go through `app_.i18n().tr(...)` / `tr1` / `tr2` / `tr3` with `{0}`, `{1}` placeholders.
- Add new keys to **both** `assets/locales/ru.json` (default & fallback) and `assets/locales/en.json`.
- Any user-supplied `*.json` file placed in `<data_dir>/locales/` with optional `"_meta": {"code": "...", "name": "..."}` is automatically detected by `I18n::scan()` and selectable in Settings.

## Lua Extension Contract (`assets/extensions/*.lua`)

Each extension runs in a sandboxed Lua 5.4 state (no `os`/`io`/`debug`) and must return a table:
- Metadata: `id`, `name`, `version`, `lang`, `base_url`
- Functions:
  - `M.search(query, page, opts)` → `{ items = { { id, title, alt_title, author, description, status, cover_url } }, has_more = bool }`
  - `M.get_manga(id)` → manga detail table (optional)
  - `M.get_chapters(manga_id, opts)` → array of `{ id, volume, number, title, scanlator, lang, sort_order }`
  - `M.get_pages(chapter_id, opts)` → array of `{ url, referer, user_agent }` (or plain URL strings)
- Host bindings exposed in C++: `http.get/post`, `json.decode/encode` (`yyjson`), `html.parse` (`:select(css)`, `:text()`, `:attr(name)`), `url.encode`, `log.info/warn/error`.
- Remember: `assets/extensions/mangalib.lua` requires `Referer: https://mangalib.me/`, `Site-Id: 1`, and a `User-Agent` header on `api.cdnlibs.org` requests.

## Workflow Expectations

- Keep `src/core/`, `src/extensions/`, and `src/ui/` platform-independent; put device-only code behind `Platform` in `src/platform/`.
- After any code change, run `./scripts/build_desktop.sh` and (for changes touching platform/CMake/C++/assets) `./scripts/build_pb618.sh`.
- Never commit `sdk/`, `build*/`, `dist/`, `_deps/`, `Problems/`, `*.app`, or `*.log`.
