cmake_minimum_required(VERSION 4.0...4.4)

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(kiv-ups LANGUAGES CXX)

# No C++20 modules/import std; skip scanning so compile_commands has no module map args.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_INSTALL_PREFIX ${PROJECT_SOURCE_DIR})
set(CMAKE_INSTALL_MESSAGE LAZY)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OPTIMIZE_DEPENDENCIES ON)

option(SANITIZERS "Enable Address/UB/Leak sanitizers" ON)
option(WERROR "Treat compiler warnings as errors" OFF)
option(THIN_ARCHIVE "Create thin static archives" ON)
option(USE_IPO "Enable interprocedural optimisation for optimised configs" OFF)
option(USE_CCACHE "Use ccache/sccache as a compiler launcher" ON)
option(USE_PCH "Use precompiled headers to speed up compilation" ON)
option(BUILD_TESTS "Build test executables" ON)
option(BUILD_PYTHON "Build Python client and native bindings" OFF)

if(BUILD_PYTHON)
    find_package(Python 3.12 REQUIRED COMPONENTS Interpreter Development.Module)
endif()

# External dependencies must not inherit the project's warning/hardening flags.
add_subdirectory(src/external)
include(cmake/Targets.cmake)

add_subdirectory(src)
add_subdirectory(apps)

if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()
