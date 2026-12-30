cmake_minimum_required(VERSION 3.22)
project(InstalledDockCheck LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.11.1 EXACT REQUIRED COMPONENTS Widgets Test)
add_library(DockCheck MODULE check.cpp)
target_compile_definitions(DockCheck PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(DockCheck PRIVATE /utf-8 /permissive-)
target_link_libraries(DockCheck PRIVATE Qt6::Widgets Qt6::Test)
set_target_properties(DockCheck PROPERTIES RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/plugins/generic"
                                        LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/plugins/generic")

# Independent, explicitly loaded WGC observer for an empty settings profile.
add_library(DockCapture MODULE capture.cpp ../composition-check/window-stream.cpp)
target_compile_definitions(DockCapture PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(DockCapture PRIVATE /utf-8 /permissive-)
target_link_libraries(DockCapture PRIVATE Qt6::Widgets Qt6::Test windowsapp d3d11 dwmapi)
set_target_properties(DockCapture PROPERTIES RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/capture/generic"
                                          LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/capture/generic")
