cmake_minimum_required(VERSION 3.20)
project(cartwheel C)

option(CARTWHEEL_DESKTOP "Build the desktop player (downloads raylib)" ON)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# ---- Lua 5.4.7, without its command-line programs ----
file(GLOB lua_sources CONFIGURE_DEPENDS third_party/lua/src/*.c)
list(FILTER lua_sources EXCLUDE REGEX "/luac?\\.c$")
add_library(lua STATIC ${lua_sources})
target_include_directories(lua PUBLIC third_party/lua/src)
target_compile_definitions(lua PRIVATE $<$<C_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)
if(UNIX)
  target_link_libraries(lua PUBLIC m)
endif()

# Compiler settings for our own code (not third-party code).
add_library(cartwheel_options INTERFACE)
if(MSVC)
  target_compile_options(cartwheel_options INTERFACE /W4)
  target_compile_definitions(cartwheel_options INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(cartwheel_options INTERFACE -Wall -Wextra)
endif()

# ---- Engine: everything except the platform ----
# The core is its own library with no dependencies, so including a Lua or
# raylib header from it fails to compile.
add_library(cartwheel_core STATIC core/core.c)
target_link_libraries(cartwheel_core PRIVATE cartwheel_options)
if(UNIX)
  target_link_libraries(cartwheel_core PUBLIC m)
endif()

# Embed Lua source as bytes so the player needs no engine files at runtime.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS script/lua/object.lua)
file(READ script/lua/object.lua object_source HEX)
string(REGEX REPLACE "(..)" "0x\\1," object_bytes "${object_source}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/object.inc" "${object_bytes}\n")
add_library(cartwheel_script STATIC script/lua/lua_script.c)
target_include_directories(cartwheel_script PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(cartwheel_script PRIVATE cartwheel_options lua PUBLIC cartwheel_core)

# player.c calls platform_*() functions, which each executable supplies.
add_library(cartwheel_player STATIC player/player.c)
target_link_libraries(cartwheel_player PRIVATE cartwheel_options PUBLIC cartwheel_script)

if(NINTENDO_WII)
  # Leave room on the 128 KiB main stack for recursive string.gsub calls.
  target_compile_definitions(lua PRIVATE LUAI_MAXCCALLS=64)
  set(CARTWHEEL_WII_GAME "${CMAKE_CURRENT_SOURCE_DIR}/games/starter" CACHE PATH
      "Game directory to embed, or empty to read from SD")
  add_library(wii_decoders STATIC third_party/stb/png.c third_party/stb/stb_vorbis.c
    third_party/dr_libs/wav.c)
  target_include_directories(wii_decoders PUBLIC third_party/stb third_party/dr_libs)
  target_compile_definitions(wii_decoders PUBLIC STB_VORBIS_NO_PUSHDATA_API DR_WAV_NO_WCHAR)
  add_executable(cartwheel_wii platform/wii/main.c platform/wii/video.c
    platform/wii/game_fs.c platform/wii/audio.c)
  set_target_properties(cartwheel_wii PROPERTIES C_EXTENSIONS ON)
  target_link_libraries(cartwheel_wii PRIVATE cartwheel_options cartwheel_player wii_decoders
    fat aesnd)

  if(CARTWHEEL_WII_GAME)
    enable_language(ASM)
    file(GLOB_RECURSE game_files CONFIGURE_DEPENDS "${CARTWHEEL_WII_GAME}/*")
    # Repack on removals too, even when all remaining files are older.
    set(manifest "${CMAKE_CURRENT_BINARY_DIR}/game-files.txt")
    file(GENERATE OUTPUT "${manifest}" CONTENT "${game_files}")
    set(archive "${CMAKE_CURRENT_BINARY_DIR}/game.tar")
    # cmake -E tar lacks ustar support in the devkitPPC image.
    find_program(TAR_EXECUTABLE tar REQUIRED)
    add_custom_command(OUTPUT "${archive}"
      COMMAND "${TAR_EXECUTABLE}" cf "${archive}" --format=ustar .
      WORKING_DIRECTORY "${CARTWHEEL_WII_GAME}"
      DEPENDS "${manifest}" ${game_files} VERBATIM)
    add_custom_target(game_archive DEPENDS "${archive}")
    dkp_set_target_file(game_archive "${archive}")
    dkp_add_embedded_binary_library(game_data game_archive)
    target_link_libraries(cartwheel_wii PRIVATE game_data)
    target_compile_definitions(cartwheel_wii PRIVATE EMBED_GAME)
  endif()
  ogc_create_dol(cartwheel_wii)
  return()
endif()

# ---- Desktop player ----
if(CARTWHEEL_DESKTOP)
  include(FetchContent)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5) # raylib 5.5 predates CMake 4
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
    GIT_SHALLOW ON)
  FetchContent_MakeAvailable(raylib)

  add_executable(cartwheel platform/desktop/main.c platform/desktop/file_watch.c)
  target_link_libraries(cartwheel PRIVATE cartwheel_options cartwheel_player raylib)
endif()

# ---- Headless tests (no raylib, no window) ----
enable_testing()
add_executable(cartwheel_tests tests/test_core_and_lua.c platform/desktop/file_watch.c)
target_link_libraries(cartwheel_tests PRIVATE cartwheel_options cartwheel_player)
set(test_game_dir ${CMAKE_CURRENT_BINARY_DIR}/test_game)
file(MAKE_DIRECTORY ${test_game_dir}/sub ${test_game_dir}/.cartwheel/sub)
add_test(NAME core_and_lua
  COMMAND cartwheel_tests ${CMAKE_CURRENT_SOURCE_DIR}/games/starter ${test_game_dir}
          ${CMAKE_CURRENT_SOURCE_DIR}/tests/wii_suite)
set_tests_properties(core_and_lua PROPERTIES TIMEOUT 60)
