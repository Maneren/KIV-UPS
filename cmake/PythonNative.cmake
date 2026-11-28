include_guard(GLOBAL)

# Resolves the interpreter of a uv-managed project into OUT_VAR.
function(_uv_python_interpreter PROJECT_DIR OUT_VAR)
    if(NOT UV)
        find_program(UV uv REQUIRED DOC "uv package manager")
    endif()

    get_filename_component(_project_dir "${PROJECT_DIR}" ABSOLUTE)

    execute_process(
        COMMAND "${UV}" python find
        WORKING_DIRECTORY "${_project_dir}"
        OUTPUT_VARIABLE _python
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _result
    )

    if(NOT _result EQUAL 0)
        message(
            FATAL_ERROR
            "Could not resolve the Python interpreter for ${_project_dir} with uv"
        )
    endif()

    set(${OUT_VAR} "${_python}" PARENT_SCOPE)
endfunction()

# Points CMake's FindPython at the interpreter of a uv-managed project and
# locates what native extension modules need.
#
# Usage:
#   use_uv_python([PROJECT_DIR <dir>] [COMPONENTS <components...>])
#
# PROJECT_DIR defaults to the current source directory. COMPONENTS defaults to
# "Interpreter;Development.Module".
#
# This is a macro so FindPython's result variables stay in the caller's
# directory scope, where FetchContent packages such as nanobind can read them.
macro(use_uv_python)
    cmake_parse_arguments(NATIVE "" "PROJECT_DIR" "COMPONENTS" ${ARGN})

    if(NOT NATIVE_PROJECT_DIR)
        set(NATIVE_PROJECT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    if(NOT NATIVE_COMPONENTS)
        set(NATIVE_COMPONENTS Interpreter Development.Module)
    endif()

    _uv_python_interpreter("${NATIVE_PROJECT_DIR}" _uv_python_executable)

    set(Python_EXECUTABLE
        "${_uv_python_executable}"
        CACHE FILEPATH
        "Python interpreter for ${NATIVE_PROJECT_DIR}"
        FORCE
    )
    find_package(Python REQUIRED COMPONENTS ${NATIVE_COMPONENTS})
endmacro()
