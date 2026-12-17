cmake_minimum_required(VERSION 3.19)
project(Zmc404HandwheelQt LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The controller SDK requires 64-bit Windows")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
qt_add_executable(Zmc404HandwheelQt WIN32
    main.cpp main_form.cpp main_form.h main_form.ui
    handwheel_controller.cpp handwheel_controller.h
    motion_card.cpp motion_card.h zmotion_native.cpp zmotion_native.h)
target_link_libraries(Zmc404HandwheelQt PRIVATE Qt6::Widgets)
target_compile_definitions(Zmc404HandwheelQt PRIVATE NOMINMAX)
if(MSVC)
    target_compile_options(Zmc404HandwheelQt PRIVATE /utf-8)
endif()
add_custom_command(TARGET Zmc404HandwheelQt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/zauxdll.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/zmotion.dll"
        "$<TARGET_FILE_DIR:Zmc404HandwheelQt>" VERBATIM)
