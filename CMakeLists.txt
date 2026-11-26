cmake_minimum_required(VERSION 3.16)
project(siudi_artnet C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(WIN32)
  find_package(libusb CONFIG REQUIRED)
  set(LIBUSB_TARGET libusb::libusb)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
  set(LIBUSB_TARGET PkgConfig::LIBUSB)
endif()

find_package(Threads REQUIRED)

add_executable(siudi-artnet src/main.c)
target_link_libraries(siudi-artnet PRIVATE ${LIBUSB_TARGET} Threads::Threads)

if(WIN32)
  target_link_libraries(siudi-artnet PRIVATE ws2_32)
endif()

if(MSVC)
  target_compile_options(siudi-artnet PRIVATE /W4)
else()
  target_compile_options(siudi-artnet PRIVATE -Wall -Wextra -Wpedantic)
endif()
