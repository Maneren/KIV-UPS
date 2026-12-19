cmake_minimum_required(VERSION 4.0...4.4)

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(PROJECT "kiv-ups")
project(${PROJECT} LANGUAGES CXX)

set(CMAKE_INSTALL_PREFIX ${PROJECT_SOURCE_DIR})
set(CMAKE_INSTALL_MESSAGE LAZY)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OPTIMIZE_DEPENDENCIES ON)

# Feature toggles
option(SANITIZERS "Enable Address/UB/Leak sanitizers" ON)
option(WERROR "Treat compiler warnings as errors" OFF)
option(THIN_ARCHIVE "Create thin static archives" ON)
option(USE_IPO "Enable interprocedural optimisation for optimised configs" OFF)
option(USE_CCACHE "Use ccache/sccache as a compiler launcher" ON)
option(USE_PCH "Use precompiled headers to speed up compilation" ON)
option(BUILD_TESTS "Build test executables" ON)
option(BUILD_PYTHON "Build Python client and native bindings" OFF)

if(BUILD_PYTHON)
    # Load the Python client environment. Relative paths in python.env are
    # resolved against the build directory.
    set(_python_env_paths
        UV_PROJECT_ENVIRONMENT
        UV_PYTHON_INSTALL_DIR
        PYTHONPYCACHEPREFIX
        RUFF_CACHE_DIR
    )
    file(STRINGS "${CMAKE_SOURCE_DIR}/python.env" _python_env_lines)
    foreach(_line IN LISTS _python_env_lines)
        if(_line MATCHES "^([A-Za-z_][A-Za-z0-9_]*)=(.*)$")
            set(_python_env_name "${CMAKE_MATCH_1}")
            set(_python_env_value "${CMAKE_MATCH_2}")
            if(
                _python_env_name IN_LIST _python_env_paths
                AND NOT IS_ABSOLUTE "${_python_env_value}"
            )
                set(_python_env_value
                    "${CMAKE_BINARY_DIR}/${_python_env_value}"
                )
            endif()
            set(HIVE_CLIENT_ENV_${_python_env_name} "${_python_env_value}")
        endif()
    endforeach()
endif()

# Toolchain helpers
include(cmake/CommonUtils.cmake)

# Target templates
include(cmake/ExecutableTemplate.cmake)
include(cmake/LibraryTemplate.cmake)

# Libraries
add_subdirectory(src)
# Apps
add_subdirectory(apps)

if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()
