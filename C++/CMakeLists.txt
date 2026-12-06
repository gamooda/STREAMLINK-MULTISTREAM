cmake_minimum_required(VERSION 3.24)
project(StreamlinkMultistream VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Widgets Network Svg)

if(NOT DEFINED WEBVIEW2_SDK_DIR)
    message(FATAL_ERROR "WEBVIEW2_SDK_DIR must point to the extracted Microsoft.Web.WebView2 NuGet package")
endif()

set(WEBVIEW2_INCLUDE_DIR "${WEBVIEW2_SDK_DIR}/build/native/include")
if(NOT EXISTS "${WEBVIEW2_INCLUDE_DIR}/WebView2.h")
    message(FATAL_ERROR "WebView2.h was not found in WEBVIEW2_SDK_DIR")
endif()

qt_add_executable(StreamlinkMultistream WIN32
    src/main.cpp
)

target_link_libraries(StreamlinkMultistream PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::Network
    Qt6::Svg
    user32
    ole32
)

target_include_directories(StreamlinkMultistream PRIVATE "${WEBVIEW2_INCLUDE_DIR}")

target_compile_definitions(StreamlinkMultistream PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

if(MSVC)
    target_compile_options(StreamlinkMultistream PRIVATE /W4 /permissive- /utf-8)
endif()

install(TARGETS StreamlinkMultistream RUNTIME DESTINATION .)
