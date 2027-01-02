# New Super Mario Bros. 2 - Nintendo Switch Port (Thin Per-Game Repo)
#
# Generic 3DS HLE, PICA200/deko3d/Vulkan/GL rendering, audio, plugin loader,
# and updater live in `deps/starboard-ctr`. ARM32 -> AArch64 AOT compilation
# and setup tooling live in `deps/starboard-recomp`.

cmake_minimum_required(VERSION 3.26.0 FATAL_ERROR)

project(Nsmb2Switch VERSION 0.1.4 LANGUAGES C CXX)

# Auto-stamp `<VERSION>-dev.<5sha>` (<= 15 chars for Switch NACP, valid SemVer)
# unless a release build explicitly passes -DSM3DL_SWITCH_NRO_VERSION=<ver>.
include("${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/CMake/StarboardSwitchVersion.cmake")

set(STARBOARD_TITLE_NAME "New Super Mario Bros. 2" CACHE STRING "" FORCE)
set(STARBOARD_TITLE_SLUG "nsmb2" CACHE STRING "" FORCE)
set(STARBOARD_SWITCH_ROOT_DIR "sdmc:/switch/nsmb2" CACHE STRING "" FORCE)
set(STARBOARD_SWITCH_NRO_AUTHOR "Starboard" CACHE STRING "" FORCE)
set(STARBOARD_SWITCH_NRO_ICON "${CMAKE_CURRENT_SOURCE_DIR}/res/switch/icon.jpg" CACHE FILEPATH "")
set(STARBOARD_SWITCH_UPDATE_MANIFEST_URL
    "https://github.com/starboard-nx/nsmb2-switch/releases/latest/download/nsmb2-switch-release.json"
    CACHE STRING "")
set(STARBOARD_RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-recomp" CACHE PATH "")

if(CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch")
    option(SM3DL_DIRECT_AOT_PLUGIN "Build dump-free NRO that loads nsmb2_title_aot.so from SD" ON)
    option(SM3DL_ENABLE_SWITCH_UPDATER "Enable opt-in Settings -> Update game" OFF)
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/CMakeLists.txt")
    message(FATAL_ERROR
        "deps/starboard-ctr is missing. Initialise submodules or local checkout first.")
endif()

add_subdirectory(deps/starboard-ctr "${CMAKE_BINARY_DIR}/starboard-ctr")

starboard_ctr_add_title_sources(
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_hooks_runtime.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_nsmbud_overlay.cpp"
    INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src"
    HOOKS_HEADER "nsmb2_title_hooks.h"
    HOOKS_REGISTER "StarboardTitle::RegisterTitleHooks"
)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch")
    find_package(Threads REQUIRED)

    add_executable(nsmb2_hooks_tests EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/nsmb2_hooks_tests.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_hooks_runtime.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_nsmbud_overlay.cpp")
    target_include_directories(nsmb2_hooks_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/tools/sm3dl/native_game_runtime"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/tools/three_ds/input"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/runtime/three_ds_recomp/include")
    target_compile_features(nsmb2_hooks_tests PRIVATE cxx_std_20)
    target_link_libraries(nsmb2_hooks_tests PRIVATE Threads::Threads)
    add_test(NAME nsmb2_hooks_tests COMMAND nsmb2_hooks_tests)

    add_executable(nsmb2_coop_tests EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/nsmb2_coop_tests.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_hooks_runtime.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_nsmbud_overlay.cpp")
    target_include_directories(nsmb2_coop_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/tools/sm3dl/native_game_runtime"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/tools/three_ds/input"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/runtime/three_ds_recomp/include")
    target_compile_features(nsmb2_coop_tests PRIVATE cxx_std_20)
    target_link_libraries(nsmb2_coop_tests PRIVATE Threads::Threads)
    add_test(NAME nsmb2_coop_tests COMMAND nsmb2_coop_tests)

    add_executable(nsmb2_nsmbud_ui_tests EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/nsmb2_nsmbud_ui_tests.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_hooks_runtime.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/nsmb2_nsmbud_overlay.cpp")
    target_include_directories(nsmb2_nsmbud_ui_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/tools/sm3dl/native_game_runtime"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/tools/three_ds/input"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/starboard-ctr/runtime/three_ds_recomp/include")
    target_compile_features(nsmb2_nsmbud_ui_tests PRIVATE cxx_std_20)
    target_link_libraries(nsmb2_nsmbud_ui_tests PRIVATE Threads::Threads)
    add_test(NAME nsmb2_nsmbud_ui_tests COMMAND nsmb2_nsmbud_ui_tests)
endif()
