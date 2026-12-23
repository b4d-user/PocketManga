cmake_minimum_required(VERSION 3.16)
project(PocketManga VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)

set(POCKETMANGA_PLATFORM "DESKTOP" CACHE STRING "Target platform: DESKTOP or PB618")
option(POCKETMANGA_BUILD_TESTS "Build unit and integration tests" OFF)

message(STATUS "PocketManga platform: ${POCKETMANGA_PLATFORM}")

# Fetch and configure static dependencies
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake)

# Find platform-specific FreeType & Zlib
find_package(ZLIB REQUIRED)
if(POCKETMANGA_PLATFORM STREQUAL "PB618")
    set(FREETYPE_INCLUDE_DIRS "${PB_FREETYPE_INCLUDE_DIR}")
    set(FREETYPE_LIBRARIES freetype)
else()
    find_package(Freetype REQUIRED)
    find_package(X11 REQUIRED)
endif()

find_package(Threads REQUIRED)

# --- Core library (platform-independent) ---
add_library(pocketmanga_core STATIC
    src/core/fs_util.cpp
    src/core/log.cpp
    src/core/config.cpp
    src/core/i18n.cpp
    src/core/database.cpp
    src/core/http_client.cpp
    src/core/cbz.cpp
    src/core/image.cpp
    src/core/downloader.cpp
    src/extensions/html_selector.cpp
    src/extensions/lua_host.cpp
    src/extensions/extension_manager.cpp
    src/ui/canvas.cpp
    src/ui/app.cpp
    src/ui/library_screen.cpp
    src/ui/browse_screen.cpp
    src/ui/manga_screen.cpp
    src/ui/reader_screen.cpp
    src/ui/bookmarks_screen.cpp
    src/ui/downloads_screen.cpp
    src/ui/settings_screen.cpp
)

target_include_directories(pocketmanga_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${FREETYPE_INCLUDE_DIRS}
    ${webp_src_SOURCE_DIR}/src
)

target_compile_definitions(pocketmanga_core PUBLIC
    PM_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
)

if(POCKETMANGA_PLATFORM STREQUAL "PB618")
    target_compile_definitions(pocketmanga_core PUBLIC PM_PLATFORM_PB618=1)
else()
    target_compile_definitions(pocketmanga_core PUBLIC PM_PLATFORM_DESKTOP=1)
endif()

target_link_libraries(pocketmanga_core PUBLIC
    lua_static
    yyjson
    sqlite3_static
    miniz_static
    stb_headers
    webpdecoder
    ${PM_CURL_TARGET}
    mbedtls
    mbedx509
    mbedcrypto
    ${FREETYPE_LIBRARIES}
    ZLIB::ZLIB
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

if(UNIX)
    target_link_libraries(pocketmanga_core PUBLIC m)
endif()

# --- Application executable ---
if(POCKETMANGA_PLATFORM STREQUAL "PB618")
    add_executable(PocketManga
        src/main.cpp
        src/platform/inkview_platform.cpp
    )
    target_include_directories(PocketManga PRIVATE ${INKVIEW_INCLUDE_DIR})
    target_link_directories(PocketManga PRIVATE ${INKVIEW_LIB_DIR})
    target_link_libraries(PocketManga PRIVATE pocketmanga_core inkview)
    set_target_properties(PocketManga PROPERTIES
        OUTPUT_NAME "PocketManga"
        SUFFIX ".app"
    )
else()
    add_executable(PocketManga
        src/main.cpp
        src/platform/x11_platform.cpp
    )
    target_include_directories(PocketManga PRIVATE ${X11_INCLUDE_DIR})
    target_link_libraries(PocketManga PRIVATE pocketmanga_core ${X11_LIBRARIES})
    set_target_properties(PocketManga PROPERTIES OUTPUT_NAME "pocketmanga")
endif()

# --- Tests ---
if(POCKETMANGA_BUILD_TESTS AND NOT POCKETMANGA_PLATFORM STREQUAL "PB618")
    enable_testing()
    add_executable(pocketmanga_tests tests/test_core.cpp)
    target_link_libraries(pocketmanga_tests PRIVATE pocketmanga_core)
    add_test(NAME pocketmanga_tests COMMAND pocketmanga_tests)
endif()
