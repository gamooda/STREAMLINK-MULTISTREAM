cmake_minimum_required(VERSION 3.24)
project(StreamlinkMultistream VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Widgets Network Svg)

set(VLC_ROOT "" CACHE PATH "Path to the extracted VLC Windows package")
find_path(VLC_INCLUDE_DIR vlc/vlc.h HINTS "${VLC_ROOT}/sdk/include" REQUIRED)
find_library(VLC_LIBRARY NAMES libvlc HINTS "${VLC_ROOT}/sdk/lib" REQUIRED)

qt_add_executable(StreamlinkMultistream WIN32
    src/main.cpp
)

target_include_directories(StreamlinkMultistream PRIVATE "${VLC_INCLUDE_DIR}")
target_link_libraries(StreamlinkMultistream PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::Network
    Qt6::Svg
    "${VLC_LIBRARY}"
    user32
)

target_compile_definitions(StreamlinkMultistream PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

if(MSVC)
    target_compile_options(StreamlinkMultistream PRIVATE /W4 /permissive- /utf-8)
endif()

install(TARGETS StreamlinkMultistream RUNTIME DESTINATION .)
