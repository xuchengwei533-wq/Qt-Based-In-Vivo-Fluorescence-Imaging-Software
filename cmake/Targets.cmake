cmake_minimum_required(VERSION 3.19)
project(MotorControl VERSION 1.0.0 LANGUAGES CXX)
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

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network)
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

add_subdirectory(motion)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(test_motion tests/test_motion.cpp)
    target_link_libraries(test_motion PRIVATE studio_motion Qt6::Test)
    add_test(NAME motion_sequence COMMAND test_motion)
    add_executable(test_zmotion tests/test_zmotion.cpp)
    target_link_libraries(test_zmotion PRIVATE studio_motion)
    foreach(dll zauxdll.dll zmotion.dll)
        add_custom_command(TARGET test_zmotion POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/motion/${dll}" "$<TARGET_FILE_DIR:test_zmotion>"
            VERBATIM)
    endforeach()
    add_test(NAME zmotion_library_load COMMAND test_zmotion)
    set_tests_properties(motion_sequence zmotion_library_load PROPERTIES TIMEOUT 30)
endif()
