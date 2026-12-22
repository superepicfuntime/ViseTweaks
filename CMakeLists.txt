cmake_minimum_required(VERSION 3.24)
project(ViseTweaks VERSION 0.1.3
    DESCRIPTION "Native pause-menu and controller tweaks for GTA VI"
    HOMEPAGE_URL "https://github.com/superepicfuntime/ViseTweaks"
    LANGUAGES CXX)
set(VISE_TWEAKS_AUTHOR "SuperEpicFuntime")

set(VISE_SDK_INCLUDE_DIR "" CACHE PATH "Directory containing vise.h and vise.hpp")
if(NOT EXISTS "${VISE_SDK_INCLUDE_DIR}/vise.hpp")
    message(FATAL_ERROR "Set VISE_SDK_INCLUDE_DIR to the VISE SDK include directory.")
endif()
if(NOT WIN32)
    message(FATAL_ERROR "ViseTweaks currently supports Windows only.")
endif()
enable_language(RC)

set(VISE_TWEAKS_RELEASE_DIR "${CMAKE_BINARY_DIR}/dist/ViseTweaks-${PROJECT_VERSION}")
set(VISE_TWEAKS_RELEASE_ARCHIVE "${CMAKE_BINARY_DIR}/dist/ViseTweaks-${PROJECT_VERSION}.zip")
configure_file(src/version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/version.hpp" @ONLY)
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" VISE_TWEAKS_LICENSE_PATH)
configure_file(src/license.rc.in "${CMAKE_CURRENT_BINARY_DIR}/generated/license.rc" @ONLY)
set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/license.rc" APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")

set(VISE_TWEAKS_COMMON
    src/config.cpp
    src/shared.cpp
    src/status_notice.cpp
    src/pause_menu.cpp
    src/save_and_quit.cpp
    src/save_natives.cpp
    src/save_progress.cpp
    src/save_files.cpp)

add_library(ViseTweaks MODULE
    src/plugin.cpp ${VISE_TWEAKS_COMMON}
    src/game_quit.cpp src/input_module.cpp src/game_window.cpp src/notice_window.cpp src/background.cpp
    src/controller_cursor.cpp src/controller_state.cpp src/runner_gamepad.cpp
    src/pause_save_bridge.cpp src/config_path.cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/license.rc")
target_include_directories(ViseTweaks PRIVATE "${VISE_SDK_INCLUDE_DIR}" src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(ViseTweaks PRIVATE cxx_std_20)
target_compile_definitions(ViseTweaks PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(ViseTweaks PRIVATE user32 gdi32 xinput shell32)
set_target_properties(ViseTweaks PROPERTIES PREFIX "" SUFFIX ".asi"
    MSVC_RUNTIME_LIBRARY "MultiThreaded"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/dist")
configure_file(ViseTweaks.ini "${CMAKE_BINARY_DIR}/dist/ViseTweaks.ini" COPYONLY)
add_custom_command(OUTPUT "${VISE_TWEAKS_RELEASE_ARCHIVE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${VISE_TWEAKS_RELEASE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:ViseTweaks> "${VISE_TWEAKS_RELEASE_DIR}/ViseTweaks.asi"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/ViseTweaks.ini" "${VISE_TWEAKS_RELEASE_DIR}/ViseTweaks.ini"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${VISE_TWEAKS_RELEASE_DIR}/LICENSE" "${VISE_TWEAKS_RELEASE_DIR}/README.md"
            "${VISE_TWEAKS_RELEASE_DIR}/DEVELOPMENT.md" "${VISE_TWEAKS_RELEASE_DIR}/CHANGELOG.md"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${VISE_TWEAKS_RELEASE_ARCHIVE}"
    COMMAND ${CMAKE_COMMAND} -E tar cf "${VISE_TWEAKS_RELEASE_ARCHIVE}" --format=zip "ViseTweaks-${PROJECT_VERSION}"
    DEPENDS ViseTweaks "${CMAKE_CURRENT_SOURCE_DIR}/ViseTweaks.ini" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
    VERBATIM)
add_custom_target(vise-tweaks-release ALL DEPENDS "${VISE_TWEAKS_RELEASE_ARCHIVE}")

enable_testing()
add_executable(vise-tweaks-tests tests/plugin_test.cpp src/plugin.cpp ${VISE_TWEAKS_COMMON})
target_include_directories(vise-tweaks-tests PRIVATE "${VISE_SDK_INCLUDE_DIR}" src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_features(vise-tweaks-tests PRIVATE cxx_std_20)
target_compile_definitions(vise-tweaks-tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(vise-tweaks-tests PRIVATE shell32)
set_target_properties(vise-tweaks-tests PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_test(NAME vise-tweaks COMMAND vise-tweaks-tests)
add_executable(vise-tweaks-notice-tests tests/notice_window_test.cpp src/notice_window.cpp
    src/game_window.cpp src/status_notice.cpp src/config.cpp src/config_path.cpp src/shared.cpp)
target_include_directories(vise-tweaks-notice-tests PRIVATE "${VISE_SDK_INCLUDE_DIR}" src)
target_compile_features(vise-tweaks-notice-tests PRIVATE cxx_std_20)
target_compile_definitions(vise-tweaks-notice-tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(vise-tweaks-notice-tests PRIVATE user32 gdi32 shell32)
set_target_properties(vise-tweaks-notice-tests PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_test(NAME vise-tweaks-notice-window COMMAND vise-tweaks-notice-tests)
add_executable(vise-tweaks-background-tests tests/background_test.cpp src/background.cpp)
target_include_directories(vise-tweaks-background-tests PRIVATE "${VISE_SDK_INCLUDE_DIR}" src)
target_compile_features(vise-tweaks-background-tests PRIVATE cxx_std_20)
target_compile_definitions(vise-tweaks-background-tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_target_properties(vise-tweaks-background-tests PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_test(NAME vise-tweaks-background COMMAND vise-tweaks-background-tests)
add_test(NAME vise-tweaks-release COMMAND ${CMAKE_COMMAND}
    "-DARCHIVE=${VISE_TWEAKS_RELEASE_ARCHIVE}"
    "-DPLUGIN=$<TARGET_FILE:ViseTweaks>"
    "-DLICENSE=${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    "-DVERSION=${PROJECT_VERSION}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_release.cmake")

if(MSVC)
    target_compile_options(ViseTweaks PRIVATE /W4 /WX /permissive-)
    target_compile_options(vise-tweaks-tests PRIVATE /W4 /WX /permissive-)
    target_compile_options(vise-tweaks-notice-tests PRIVATE /W4 /WX /permissive-)
    target_compile_options(vise-tweaks-background-tests PRIVATE /W4 /WX /permissive-)
endif()
