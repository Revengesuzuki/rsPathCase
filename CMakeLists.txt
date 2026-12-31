cmake_minimum_required(VERSION 3.20)
project(rsPathCase VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "rsPathCase has to be built as a 64-bit program.")
elseif(WIN32 AND NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "ARM")   # what Visual Studio builds for
  set(WATCHER src/watch_windows.cpp src/outside_windows.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|aarch64|arm64)$")
  set(WATCHER src/watch_linux.cpp src/outside_linux.cpp)
else()
  message(FATAL_ERROR "rsPathCase runs on Linux (64-bit x86 and ARM) and Windows (64-bit x86) only.")
endif()

add_library(core STATIC src/disk.cpp src/recorder.cpp src/report.cpp src/options.cpp src/outside.cpp src/read.cpp src/git_rules.cpp src/rename.cpp ${WATCHER})
target_include_directories(core PUBLIC src)
if(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(core PUBLIC Threads::Threads)
endif()
if(WIN32)
  target_link_libraries(core PUBLIC iphlpapi)
endif()
target_compile_definitions(core PUBLIC RSPATHCASE_VERSION="${PROJECT_VERSION}")

add_executable(rspathcase src/main.cpp)
target_link_libraries(rspathcase PRIVATE core)

if(MINGW)
  target_link_options(rspathcase PRIVATE -static -municode)
elseif(MSVC)
  target_link_options(rspathcase PRIVATE /DEPENDENTLOADFLAG:0x800)   # libraries come from Windows' own folder only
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
