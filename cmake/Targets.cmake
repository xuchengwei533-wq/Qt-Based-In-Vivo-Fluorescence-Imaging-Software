cmake_minimum_required(VERSION 3.19)
project(CameraControl VERSION 1.0.0 LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "CameraControl requires a 64-bit Windows kit")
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

find_package(Qt6 6.8 REQUIRED COMPONENTS SerialPort Multimedia Concurrent)
include(CTest)

add_library(studio_capture STATIC
    interfaces/capture.h
    camera/studio/preview_processor.cpp
    camera/studio/camera_serial.cpp
    camera/studio/capture_service.cpp
    camera/studio/video_source.cpp)
target_include_directories(studio_capture PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(studio_capture PUBLIC Qt6::Multimedia Qt6::SerialPort Qt6::Concurrent)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(test_latest_frame camera/tests/latest_frame_smoke.cpp)
    target_link_libraries(test_latest_frame PRIVATE Qt6::Gui)
    add_test(NAME latest_frame COMMAND test_latest_frame)
    add_executable(test_capture tests/test_capture.cpp)
    target_link_libraries(test_capture PRIVATE studio_capture Qt6::Test)
    add_test(NAME camera_acquisition COMMAND test_capture)
    set_tests_properties(camera_acquisition PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_MEDIA_BACKEND=ffmpeg" TIMEOUT 45)
endif()
