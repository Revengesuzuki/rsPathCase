add_executable(test_core test_core.cpp)
target_link_libraries(test_core PRIVATE core)
add_test(NAME core COMMAND test_core ${CMAKE_CURRENT_BINARY_DIR}/work_core)

add_executable(asker asker.cpp)
find_package(Threads REQUIRED)
target_link_libraries(asker PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(asker PRIVATE ws2_32)
endif()
add_executable(test_cli test_cli.cpp)
if(MINGW)
  target_link_options(test_core PRIVATE -static)
  target_link_options(asker PRIVATE -static)
  target_link_options(test_cli PRIVATE -static)
endif()
add_test(NAME cli COMMAND test_cli $<TARGET_FILE:rspathcase> $<TARGET_FILE:asker> ${CMAKE_CURRENT_BINARY_DIR}/work)
set_tests_properties(cli PROPERTIES TIMEOUT 300)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(asker_static asker.cpp)
  target_link_libraries(asker_static PRIVATE Threads::Threads)
  target_link_options(asker_static PRIVATE -static)
  add_test(NAME cli_static
    COMMAND test_cli $<TARGET_FILE:rspathcase> $<TARGET_FILE:asker_static> ${CMAKE_CURRENT_BINARY_DIR}/work_static)
  set_tests_properties(cli_static PROPERTIES TIMEOUT 300)
  # The slower way for kernels without notifications.
  add_test(NAME cli_ptrace
    COMMAND test_cli $<TARGET_FILE:rspathcase> $<TARGET_FILE:asker> ${CMAKE_CURRENT_BINARY_DIR}/work_ptrace old)
  set_tests_properties(cli_ptrace PROPERTIES TIMEOUT 300)
  # The bytes that go into Windows programs still match their source.
  add_test(NAME filter COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/filter.sh --check)
endif()
