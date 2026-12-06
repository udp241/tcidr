cmake_minimum_required(VERSION 3.10)
project(tcidr C)

if(NOT WIN32)
  message(FATAL_ERROR "tcidr uses the Windows console/Winsock and only builds on Windows")
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(tcidr tcidr.c tcidr.rc)
target_link_libraries(tcidr PRIVATE ws2_32)

if(MINGW)
  target_link_options(tcidr PRIVATE -static)
endif()
