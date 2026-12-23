include(FetchContent)

set(FETCHCONTENT_QUIET OFF)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)

# --- 1. Lua 5.4.7 ---
FetchContent_Declare(
    lua_src
    URL https://www.lua.org/ftp/lua-5.4.7.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(lua_src)

add_library(lua_static STATIC
    ${lua_src_SOURCE_DIR}/src/lapi.c
    ${lua_src_SOURCE_DIR}/src/lauxlib.c
    ${lua_src_SOURCE_DIR}/src/lbaselib.c
    ${lua_src_SOURCE_DIR}/src/lcode.c
    ${lua_src_SOURCE_DIR}/src/lcorolib.c
    ${lua_src_SOURCE_DIR}/src/lctype.c
    ${lua_src_SOURCE_DIR}/src/ldblib.c
    ${lua_src_SOURCE_DIR}/src/ldebug.c
    ${lua_src_SOURCE_DIR}/src/ldo.c
    ${lua_src_SOURCE_DIR}/src/ldump.c
    ${lua_src_SOURCE_DIR}/src/lfunc.c
    ${lua_src_SOURCE_DIR}/src/lgc.c
    ${lua_src_SOURCE_DIR}/src/linit.c
    ${lua_src_SOURCE_DIR}/src/liolib.c
    ${lua_src_SOURCE_DIR}/src/llex.c
    ${lua_src_SOURCE_DIR}/src/lmathlib.c
    ${lua_src_SOURCE_DIR}/src/lmem.c
    ${lua_src_SOURCE_DIR}/src/loadlib.c
    ${lua_src_SOURCE_DIR}/src/lobject.c
    ${lua_src_SOURCE_DIR}/src/lopcodes.c
    ${lua_src_SOURCE_DIR}/src/loslib.c
    ${lua_src_SOURCE_DIR}/src/lparser.c
    ${lua_src_SOURCE_DIR}/src/lstate.c
    ${lua_src_SOURCE_DIR}/src/lstring.c
    ${lua_src_SOURCE_DIR}/src/lstrlib.c
    ${lua_src_SOURCE_DIR}/src/ltable.c
    ${lua_src_SOURCE_DIR}/src/ltablib.c
    ${lua_src_SOURCE_DIR}/src/ltm.c
    ${lua_src_SOURCE_DIR}/src/lundump.c
    ${lua_src_SOURCE_DIR}/src/lutf8lib.c
    ${lua_src_SOURCE_DIR}/src/lvm.c
    ${lua_src_SOURCE_DIR}/src/lzio.c
)
target_include_directories(lua_static PUBLIC ${lua_src_SOURCE_DIR}/src)
target_compile_definitions(lua_static PUBLIC LUA_USE_POSIX)
if(UNIX)
    target_link_libraries(lua_static PUBLIC m)
endif()

# --- 2. yyjson 0.10.0 ---
set(YYJSON_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_DOCS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    yyjson
    URL https://github.com/ibireme/yyjson/archive/refs/tags/0.10.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(yyjson)

# --- 3. SQLite3 Amalgamation (3.47.2) ---
FetchContent_Declare(
    sqlite3_src
    URL https://www.sqlite.org/2024/sqlite-amalgamation-3470200.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(sqlite3_src)

add_library(sqlite3_static STATIC ${sqlite3_src_SOURCE_DIR}/sqlite3.c)
target_include_directories(sqlite3_static PUBLIC ${sqlite3_src_SOURCE_DIR})
target_compile_definitions(sqlite3_static PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION=1
    SQLITE_ENABLE_FTS5=0
    HAVE_FDATASYNC=0
)
if(UNIX)
    target_link_libraries(sqlite3_static PUBLIC pthread dl m)
endif()

# --- 4. miniz 3.0.2 (CBZ STORE / ZIP) ---
FetchContent_Declare(
    miniz_src
    URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(miniz_src)

add_library(miniz_static STATIC
    ${miniz_src_SOURCE_DIR}/miniz.c
)
target_include_directories(miniz_static PUBLIC ${miniz_src_SOURCE_DIR})
if(TARGET miniz_static)
    set_target_properties(miniz_static PROPERTIES C_STANDARD 99)
endif()

# --- 5. stb (image & image_resize2) ---
FetchContent_Declare(
    stb_src
    URL https://github.com/nothings/stb/archive/f54acd4e13430c5122cab4ca657705c84aa61b08.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(stb_src)

add_library(stb_headers INTERFACE)
target_include_directories(stb_headers INTERFACE ${stb_src_SOURCE_DIR})

# --- 6. libwebp 1.4.0 (decoder only) ---
set(WEBP_BUILD_ANIM_UTILS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_CWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_DWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_GIF2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_IMG2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_VWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPINFO OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_LIBWEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(WEBP_ENABLE_SIMD ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    webp_src
    URL https://github.com/webmproject/libwebp/archive/refs/tags/v1.4.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(webp_src)

# --- 7. mbedTLS 3.6.2 (static TLS backend for libcurl) ---
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    mbedtls_src
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(mbedtls_src)

# --- 8. libcurl 8.11.1 (HTTP/HTTPS only with mbedTLS + zlib) ---
set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CURL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(CURL_ENABLE_EXPORT_TARGET OFF CACHE BOOL "" FORCE)
set(CURL_DISABLE_WEBSOCKETS ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(HTTP_ONLY ON CACHE BOOL "" FORCE)
set(CURL_USE_MBEDTLS ON CACHE BOOL "" FORCE)
set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
set(CURL_USE_LIBPSL OFF CACHE BOOL "" FORCE)
set(CURL_USE_LIBSSH2 OFF CACHE BOOL "" FORCE)
set(CURL_USE_LIBIDN2 OFF CACHE BOOL "" FORCE)
set(CURL_USE_NGHTTP2 OFF CACHE BOOL "" FORCE)
set(CURL_ZLIB ON CACHE BOOL "" FORCE)
set(CURL_BROTLI OFF CACHE BOOL "" FORCE)
set(CURL_ZSTD OFF CACHE BOOL "" FORCE)
set(CURL_DISABLE_LDAP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_LDAPS ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_FTP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_FILE ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_TELNET ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_TFTP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_RTSP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_DICT ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_GOPHER ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_IMAP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_POP3 ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_SMTP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_MQTT ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_MANUAL ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_CA_SEARCH ON CACHE BOOL "" FORCE)
set(CURL_CA_BUNDLE "none" CACHE STRING "" FORCE)
set(CURL_CA_PATH "none" CACHE STRING "" FORCE)
set(CURL_DISABLE_TESTS ON CACHE BOOL "" FORCE)
set(ENABLE_CURL_MANUAL OFF CACHE BOOL "" FORCE)
set(USE_LIBIDN2 OFF CACHE BOOL "" FORCE)

# Tell curl's FindMbedTLS where our FetchContent mbedTLS lives
set(MBEDTLS_INCLUDE_DIR "${mbedtls_src_SOURCE_DIR}/include" CACHE PATH "" FORCE)
set(MBEDTLS_LIBRARY "mbedtls" CACHE STRING "" FORCE)
set(MBEDX509_LIBRARY "mbedx509" CACHE STRING "" FORCE)
set(MBEDCRYPTO_LIBRARY "mbedcrypto" CACHE STRING "" FORCE)

FetchContent_Declare(
    curl_src
    URL https://curl.se/download/curl-8.11.1.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(curl_src)

# Ensure libcurl finds mbedtls headers even when building as a subproject
if(TARGET libcurl_static)
    set(PM_CURL_TARGET libcurl_static)
elseif(TARGET libcurl)
    set(PM_CURL_TARGET libcurl)
else()
    set(PM_CURL_TARGET CURL::libcurl)
endif()
