cmake_minimum_required(VERSION 3.19)
project(InGaAsStudio VERSION 1.0.0 LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "ZMC404 requires a 64-bit Windows kit")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
add_compile_definitions(NOMINMAX)
if(MSVC)
    add_compile_options(/utf-8 /W4)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network SerialPort Multimedia Concurrent)
include(CTest)

add_library(studio_motion STATIC
    interfaces/instrument.h
    motion/motion_driver.h
    motion/zmotion_native.cpp
    motion/motion_card.cpp
    motion/handwheel_controller.cpp
    motion/simulated_driver.cpp
    motion/motion_service.cpp
    workflow/program.cpp
    workflow/sequence.cpp)
target_include_directories(studio_motion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(studio_motion PUBLIC Qt6::Core Qt6::Network)

add_library(studio_capture STATIC
    interfaces/capture.h
    camera/studio/preview_processor.cpp
    camera/studio/camera_serial.cpp
    camera/studio/capture_service.cpp
    camera/studio/video_source.cpp)
target_include_directories(studio_capture PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(studio_capture PUBLIC Qt6::Multimedia Qt6::SerialPort Qt6::Concurrent)

add_library(studio_ui STATIC
    ui/camera_pane.cpp
    ui/capture_panel.cpp
    ui/studio_window.cpp
    ui/controls.cpp
    ui/motion_settings.cpp
    ui/motion_panel.cpp
    ui/program_editor.cpp
    camera/InGaAs_Cam/previewmarker.cpp)
target_include_directories(studio_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(studio_ui PUBLIC studio_motion studio_capture Qt6::Widgets)

enable_language(RC)
configure_file(app/studio.rc.in studio.rc @ONLY)
add_executable(InGaAsStudio WIN32 app/main.cpp app/studio.qrc "${CMAKE_CURRENT_BINARY_DIR}/studio.rc")
target_compile_definitions(InGaAsStudio PRIVATE STUDIO_VERSION="${PROJECT_VERSION}")
target_link_libraries(InGaAsStudio PRIVATE studio_ui)
foreach(dll zauxdll.dll zmotion.dll)
    add_custom_command(TARGET InGaAsStudio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/motion/${dll}" "$<TARGET_FILE_DIR:InGaAsStudio>"
        VERBATIM)
endforeach()

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(test_motion tests/test_motion.cpp)
    target_link_libraries(test_motion PRIVATE studio_motion Qt6::Test)
    add_test(NAME motion_sequence COMMAND test_motion)
    add_executable(test_zmotion tests/test_zmotion.cpp)
    target_link_libraries(test_zmotion PRIVATE studio_motion)
    add_dependencies(test_zmotion InGaAsStudio)
    add_test(NAME zmotion_library_load COMMAND test_zmotion)
    set_tests_properties(motion_sequence zmotion_library_load PROPERTIES TIMEOUT 30)
    add_executable(test_latest_frame camera/tests/latest_frame_smoke.cpp)
    target_link_libraries(test_latest_frame PRIVATE Qt6::Gui)
    add_test(NAME latest_frame COMMAND test_latest_frame)
    add_executable(test_capture tests/test_capture.cpp)
    target_link_libraries(test_capture PRIVATE studio_capture Qt6::Test)
    add_test(NAME camera_acquisition COMMAND test_capture)
    add_test(NAME app_startup COMMAND InGaAsStudio --smoke-test)
    add_executable(test_studio tests/test_studio.cpp app/studio.qrc)
    target_link_libraries(test_studio PRIVATE studio_ui Qt6::Test)
    add_test(NAME studio_ui COMMAND test_studio)
    set_tests_properties(camera_acquisition app_startup studio_ui PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_MEDIA_BACKEND=ffmpeg" TIMEOUT 45)
endif()
