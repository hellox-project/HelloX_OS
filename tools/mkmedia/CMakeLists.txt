cmake_minimum_required(VERSION 3.16)
project(mkmedia CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(mkmedia
  src/main.cpp
  src/log.cpp
  src/crc_sha.cpp
  src/block_device.cpp
  src/boot.cpp
  src/fat32.cpp
  src/vhd.cpp
  src/verifier.cpp)

target_include_directories(mkmedia PRIVATE include)

if(WIN32)
  target_sources(mkmedia PRIVATE src/platform_win.cpp)
else()
  target_sources(mkmedia PRIVATE src/platform_linux.cpp)
endif()

if(MSVC)
  target_compile_options(mkmedia PRIVATE /W3)
  target_compile_definitions(mkmedia PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
else()
  target_compile_options(mkmedia PRIVATE -Wall -Wextra)
endif()
