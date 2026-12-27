cmake_minimum_required(VERSION 3.16)
project(gdalwhy VERSION 0.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(gdalwhy_core STATIC
    src/fix.cpp
    src/formats.cpp
    src/library.cpp
    src/platform.cpp
    src/projdb.cpp
    src/report.cpp
    src/scan.cpp)
target_include_directories(gdalwhy_core PUBLIC src)
target_link_libraries(gdalwhy_core PUBLIC ${CMAKE_DL_LIBS})
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
    target_link_libraries(gdalwhy_core PUBLIC stdc++fs)
endif()
if(MSVC)
    target_compile_options(gdalwhy_core PUBLIC /W4)
    target_compile_definitions(gdalwhy_core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
    target_compile_options(gdalwhy_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

add_executable(gdalwhy src/main.cpp)
target_link_libraries(gdalwhy PRIVATE gdalwhy_core)
target_compile_definitions(gdalwhy PRIVATE GDALWHY_VERSION="${PROJECT_VERSION}")

# Inside a Python wheel the program goes where pip puts commands.
if(SKBUILD)
    install(TARGETS gdalwhy RUNTIME DESTINATION "${SKBUILD_SCRIPTS_DIR}")
else()
    install(TARGETS gdalwhy RUNTIME DESTINATION bin)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(gdalwhy_tests tests/test_main.cpp)
    target_link_libraries(gdalwhy_tests PRIVATE gdalwhy_core)
    add_test(NAME fixtures
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/make_fixtures.py
                ${CMAKE_CURRENT_BINARY_DIR}/fixtures)
    set_tests_properties(fixtures PROPERTIES FIXTURES_SETUP proj_databases)
    add_test(NAME unit COMMAND gdalwhy_tests ${CMAKE_CURRENT_BINARY_DIR}/fixtures)
    set_tests_properties(unit PROPERTIES FIXTURES_REQUIRED proj_databases)
endif()
