cmake_minimum_required(VERSION 3.10)
project(tcidr C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(tcidr tcidr.c)

if(WIN32)
  target_sources(tcidr PRIVATE tcidr.rc)
  target_link_libraries(tcidr PRIVATE ws2_32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(tcidr PRIVATE Threads::Threads)
endif()

if(MINGW)
  target_link_options(tcidr PRIVATE -static)
endif()
