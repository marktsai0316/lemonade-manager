cmake_minimum_required(VERSION 3.20)
project(lemonade_manager VERSION 0.2.0 LANGUAGES C CXX)

option(BUILD_GUI "Build the LVGL window (downloads LVGL)" ON)

# Include the Visual C++ runtime, so the program runs without installing it
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW) # also in LVGL
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

function(use_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8 /wd5105) # 5105: Windows SDK headers
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

add_library(scanner STATIC src/scanner.c src/info.c src/json.c src/keystore.c src/net.c)
target_include_directories(scanner PUBLIC src)
use_warnings(scanner)
if(WIN32)
  target_link_libraries(scanner PUBLIC ws2_32 advapi32)
else()
  target_link_libraries(scanner PUBLIC ${CMAKE_DL_LIBS})
endif()

add_executable(scan_cli src/scan_cli.c)
target_link_libraries(scan_cli PRIVATE scanner)
use_warnings(scan_cli)

enable_testing()
foreach(name scanner info keystore)
  add_executable(test_${name} tests/test_${name}.c)
  target_link_libraries(test_${name} PRIVATE scanner)
  use_warnings(test_${name})
  add_test(NAME ${name} COMMAND test_${name})
endforeach()

if(BUILD_GUI)
  set(LV_BUILD_CONF_PATH ${CMAKE_CURRENT_SOURCE_DIR}/src/lv_conf.h CACHE PATH "" FORCE)
  set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
  set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "" FORCE)
  set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)

  set(LVGL_VERSION 9.6.1)
  set(LVGL_PURL "pkg:github/lvgl/lvgl@v${LVGL_VERSION}")
  set(LVGL_URL https://github.com/lvgl/lvgl/archive/refs/tags/v${LVGL_VERSION}.tar.gz)
  set(LVGL_SHA256 5ceff62b9d773b9c7b6e4f5ff062433c38283a5cc902ebff31dcc8ff19d9d7b8)

  include(FetchContent)
  FetchContent_Declare(lvgl
    URL ${LVGL_URL}
    URL_HASH SHA256=${LVGL_SHA256})
  FetchContent_MakeAvailable(lvgl)

  add_executable(lemonade_manager src/main.c src/platform.c src/ui.c)
  target_link_libraries(lemonade_manager PRIVATE scanner lvgl::lvgl)
  use_warnings(lemonade_manager)
  if(WIN32)
    # a window program without a console
    target_link_options(lemonade_manager PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
    set(SBOM_APP_REF ", \"vcruntime\"")
    set(SBOM_SYSTEM_COMPONENT ",
    {
      \"type\": \"library\",
      \"bom-ref\": \"vcruntime\",
      \"name\": \"Microsoft Visual C++ Runtime\",
      \"description\": \"Statically linked; version of the compiler in build:compiler\",
      \"licenses\": [{ \"license\": { \"name\": \"Microsoft Software License Terms\" } }]
    }")
  else()
    find_package(SDL2 REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(lvgl PUBLIC SDL2::SDL2 Threads::Threads m)
    set(SBOM_LVGL_REF ", \"sdl2\"")
    set(SBOM_APP_REF ", \"libsecret\"")
    set(SBOM_SYSTEM_COMPONENT ",
    {
      \"type\": \"library\",
      \"bom-ref\": \"sdl2\",
      \"name\": \"SDL2\",
      \"version\": \"${SDL2_VERSION}\",
      \"description\": \"System library, dynamically linked\",
      \"licenses\": [{ \"license\": { \"id\": \"Zlib\" } }],
      \"purl\": \"pkg:github/libsdl-org/SDL@release-${SDL2_VERSION}\"
    },
    {
      \"type\": \"library\",
      \"bom-ref\": \"libsecret\",
      \"name\": \"libsecret\",
      \"description\": \"System library, loaded at run time if installed, to save API keys\",
      \"scope\": \"optional\",
      \"licenses\": [{ \"license\": { \"id\": \"LGPL-2.1-or-later\" } }]
    }")
  endif()

  # Lists what this build really used
  string(TIMESTAMP SBOM_TIMESTAMP "%Y-%m-%dT%H:%M:%SZ" UTC)
  configure_file(sbom.cdx.json.in sbom.cdx.json @ONLY)
endif()
