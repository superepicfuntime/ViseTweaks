cmake_minimum_required(VERSION 3.24)
project(ViseTweaks LANGUAGES CXX)

set(VISE_SDK_INCLUDE_DIR "" CACHE PATH "Directory containing vise.h and vise.hpp")
if(NOT EXISTS "${VISE_SDK_INCLUDE_DIR}/vise.hpp")
    message(FATAL_ERROR "Set VISE_SDK_INCLUDE_DIR to the VISE SDK include directory.")
endif()
if(NOT WIN32)
    message(FATAL_ERROR "ViseTweaks currently supports Windows only.")
endif()

set(VISE_TWEAKS_COMMON
    src/shared.cpp
    src/status_notice.cpp
    src/pause_menu.cpp
    src/pause_compatibility.cpp
    src/pause_order.cpp
    src/save_and_quit.cpp
    src/save_natives.cpp
    src/save_progress.cpp
    src/save_files.cpp)

add_library(ViseTweaks MODULE
    src/plugin.cpp ${VISE_TWEAKS_COMMON}
    src/game_quit.cpp src/input_module.cpp src/game_window.cpp
    src/controller_cursor.cpp src/controller_state.cpp src/runner_gamepad.cpp
    src/pause_save_bridge.cpp)
target_include_directories(ViseTweaks PRIVATE "${VISE_SDK_INCLUDE_DIR}" src)
target_compile_features(ViseTweaks PRIVATE cxx_std_20)
target_compile_definitions(ViseTweaks PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(ViseTweaks PRIVATE user32 gdi32 xinput shell32)
set_target_properties(ViseTweaks PROPERTIES PREFIX "" SUFFIX ".asi"
    MSVC_RUNTIME_LIBRARY "MultiThreaded"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist")

enable_testing()
add_executable(vise-tweaks-tests tests/plugin_test.cpp src/plugin.cpp ${VISE_TWEAKS_COMMON})
target_include_directories(vise-tweaks-tests PRIVATE "${VISE_SDK_INCLUDE_DIR}" src)
target_compile_features(vise-tweaks-tests PRIVATE cxx_std_20)
target_compile_definitions(vise-tweaks-tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(vise-tweaks-tests PRIVATE shell32)
set_target_properties(vise-tweaks-tests PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_test(NAME vise-tweaks COMMAND vise-tweaks-tests)

add_executable(vise-native-save-probe-tests tests/native_save_probe_test.cpp src/pause_save_bridge.cpp src/shared.cpp)
target_include_directories(vise-native-save-probe-tests PRIVATE "${VISE_SDK_INCLUDE_DIR}" src)
target_compile_features(vise-native-save-probe-tests PRIVATE cxx_std_20)
target_compile_definitions(vise-native-save-probe-tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_target_properties(vise-native-save-probe-tests PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_test(NAME vise-native-save-probe COMMAND vise-native-save-probe-tests)

if(MSVC)
    target_compile_options(ViseTweaks PRIVATE /W4 /WX /permissive-)
    target_compile_options(vise-tweaks-tests PRIVATE /W4 /WX /permissive-)
    target_compile_options(vise-native-save-probe-tests PRIVATE /W4 /WX /permissive-)
endif()
