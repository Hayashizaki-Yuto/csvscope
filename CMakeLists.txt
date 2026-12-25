cmake_minimum_required(VERSION 3.16)

project(
  csvscope
  VERSION 1.0.0
  DESCRIPTION "A small, dependency-free command-line CSV profiler"
  LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

function(csvscope_enable_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
  endif()
endfunction()

add_library(csvscope_lib STATIC
  src/csv.cpp
  src/profiler.cpp
  src/report.cpp
)
target_include_directories(csvscope_lib PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_compile_features(csvscope_lib PUBLIC cxx_std_17)
csvscope_enable_warnings(csvscope_lib)

add_executable(csvscope src/main.cpp)
target_link_libraries(csvscope PRIVATE csvscope_lib)
csvscope_enable_warnings(csvscope)

include(GNUInstallDirs)
install(TARGETS csvscope RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

include(CTest)
if(BUILD_TESTING)
  add_executable(csvscope_tests tests/test_csvscope.cpp)
  target_link_libraries(csvscope_tests PRIVATE csvscope_lib)
  csvscope_enable_warnings(csvscope_tests)

  add_test(NAME csvscope.unit COMMAND csvscope_tests)
  add_test(
    NAME csvscope.cli_table
    COMMAND csvscope --format table "${CMAKE_CURRENT_SOURCE_DIR}/samples/sales.csv"
  )
  add_test(
    NAME csvscope.cli_json
    COMMAND csvscope --format json "${CMAKE_CURRENT_SOURCE_DIR}/samples/sales.csv"
  )
  add_test(
    NAME csvscope.cli_markdown
    COMMAND csvscope --format markdown "${CMAKE_CURRENT_SOURCE_DIR}/samples/sales.csv"
  )
endif()
