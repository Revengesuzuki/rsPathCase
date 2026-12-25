cmake_minimum_required(VERSION 3.20)
project(rsPathCase VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(WIN32)
  set(WATCHER src/watch_windows.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
  set(WATCHER src/watch_linux.cpp)
else()
  message(FATAL_ERROR "rsPathCase runs on 64-bit x86 Linux only.")
endif()

add_library(core STATIC src/disk.cpp src/recorder.cpp src/report.cpp src/options.cpp ${WATCHER})
target_include_directories(core PUBLIC src)
target_compile_definitions(core PUBLIC RSPATHCASE_VERSION="${PROJECT_VERSION}")

add_executable(rspathcase src/main.cpp)
target_link_libraries(rspathcase PRIVATE core)

if(MINGW)
  target_link_options(rspathcase PRIVATE -static -municode)
endif()

foreach(t core rspathcase)
  if(MSVC)
    target_compile_options(${t} PRIVATE /W4 /utf-8)
  else()
    target_compile_options(${t} PRIVATE -Wall -Wextra)
  endif()
endforeach()

install(TARGETS rspathcase)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
