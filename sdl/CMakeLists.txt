cmake_minimum_required(VERSION 3.21)
if(NOT APP_VERSION) # a release tag passes its own
  file(STRINGS VERSION APP_VERSION LIMIT_COUNT 1)
endif()
project(PictoChat VERSION ${APP_VERSION} LANGUAGES C)

# Every library is built from source and linked statically, so macOS, Linux,
# Windows (MinGW-w64), iOS and Android all build the same way.
include(FetchContent)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
if(ANDROID)
  set(SDL_HIDAPI OFF CACHE BOOL "" FORCE) # its C++ part needs libc++; Android's own input still reads controllers
endif()
FetchContent_Declare(SDL2 URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.tar.gz)

set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE) # its own copy of zlib still reads WOFF
FetchContent_Declare(freetype URL https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz)

set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(mbedtls URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2)

foreach(opt ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO WEBPMUX EXTRAS LIBWEBPMUX)
  set(WEBP_BUILD_${opt} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(libwebp URL https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.4.0.tar.gz)

FetchContent_MakeAvailable(SDL2 freetype mbedtls libwebp)

# data/ linked in under bin2s's names (logo.png -> logo_png, logo_png_size)
set(EMBED_DIR ${CMAKE_BINARY_DIR}/embedded)
file(GLOB DATA_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/*)
set(EMBED_SOURCES)
foreach(f ${DATA_FILES})
  get_filename_component(name ${f} NAME)
  string(MAKE_C_IDENTIFIER ${name} sym)
  set(c ${EMBED_DIR}/${sym}.c)
  if(NOT EXISTS ${c} OR ${f} IS_NEWER_THAN ${c})
    file(READ ${f} hex HEX)
    string(LENGTH "${hex}" hexlen)
    math(EXPR size "${hexlen} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    file(WRITE ${EMBED_DIR}/${sym}.h "#pragma once\n#include <stddef.h>\n#include <stdint.h>\nextern const uint8_t ${sym}[];\nstatic const size_t ${sym}_size=${size};\n")
    file(WRITE ${c} "#include <stdint.h>\nconst uint8_t ${sym}[]={${bytes}0};\n")
  endif()
  list(APPEND EMBED_SOURCES ${c})
endforeach()

file(GLOB SOURCES CONFIGURE_DEPENDS source/*.c)
# the DS room needs raw 802.11 (monitor mode and injection), which only Linux gives an app
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
  set(DS_ROOM ON)
else()
  list(FILTER SOURCES EXCLUDE REGEX "/(ds_room|ds_awc|wd_linux)\\.c$")
endif()

if(ANDROID)
  add_library(main SHARED ${SOURCES} ${EMBED_SOURCES}) # SDLActivity loads libmain.so
  set(APP main)
else()
  add_executable(PictoChat WIN32 MACOSX_BUNDLE ${SOURCES} ${EMBED_SOURCES})
  set(APP PictoChat)
endif()

target_include_directories(${APP} PRIVATE source ${EMBED_DIR} ${sdl2_BINARY_DIR}/include) # <SDL2/SDL.h>, as on the consoles
target_compile_definitions(${APP} PRIVATE APP_VERSION="${APP_VERSION}" $<$<BOOL:${DS_ROOM}>:DS_ROOM>)
target_compile_options(${APP} PRIVATE -Wall -Wno-format-truncation -Wno-unknown-warning-option)
target_link_libraries(${APP} PRIVATE $<TARGET_NAME_IF_EXISTS:SDL2::SDL2main> SDL2::SDL2-static freetype mbedtls mbedx509 mbedcrypto webp)

if(WIN32)
  target_link_libraries(${APP} PRIVATE ws2_32 bcrypt -static)
elseif(ANDROID)
  target_link_libraries(${APP} PRIVATE log android)
elseif(NOT APPLE)
  target_link_libraries(${APP} PRIVATE m pthread)
endif()

if(APPLE)
  set_target_properties(${APP} PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME PictoChat
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.quatric.pictochat
    MACOSX_BUNDLE_BUNDLE_VERSION ${APP_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${APP_VERSION}
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/platform/Info.plist.in
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER io.github.quatric.pictochat
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
endif()

if(DS_ROOM)
  enable_testing()
  add_executable(wd_test tests/wd_test.c)
  target_include_directories(wd_test PRIVATE source ${sdl2_BINARY_DIR}/include)
  target_link_libraries(wd_test PRIVATE SDL2::SDL2-static m pthread)
  add_test(NAME wd_test COMMAND wd_test)
endif()
