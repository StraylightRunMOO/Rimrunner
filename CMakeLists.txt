cmake_minimum_required(VERSION 3.24)

project(rimrunner
    VERSION 0.1.0
    DESCRIPTION "Canyon-running chase shooter: stay below the rim or the SAMs get you"
    LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)          # Dear ImGui / cimgui only
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(RR_BUILD_TESTS  "Build greatest.h test suite"                    ON)
option(RR_WERROR       "Treat warnings as errors for project code"      ON)
option(RR_LTO          "Enable link-time optimization in Release"       OFF)
option(RR_NATIVE       "Tune for the build machine (-march=native)"     OFF)
set(RR_SANITIZE "" CACHE STRING
    "Comma-separated sanitizers for project code: address,undefined,thread (needs compiler support)")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(cmake/CompilerFlags.cmake)
include(cmake/Dependencies.cmake)

add_subdirectory(src)

if(RR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
