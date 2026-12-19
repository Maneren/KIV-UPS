# Rewrites a uv-created venv to use paths relative to the build tree.
#
# The build directory may be mounted at a different path inside a container
# than on the host, so absolute interpreter paths would break outside it.

if(NOT DEFINED VENV_DIR)
    message(FATAL_ERROR "VENV_DIR is required")
endif()

set(_venv "${VENV_DIR}")
set(_cfg "${_venv}/pyvenv.cfg")
if(NOT EXISTS "${_cfg}")
    message(FATAL_ERROR "Missing ${_cfg}")
endif()

file(STRINGS "${_cfg}" _home_line REGEX "^home = ")
if(NOT _home_line)
    message(FATAL_ERROR "No home entry in ${_cfg}")
endif()
string(REGEX REPLACE "^home = " "" _home_entry "${_home_line}")

if(IS_ABSOLUTE "${_home_entry}")
    file(REAL_PATH "${_home_entry}" _real_home)
else()
    file(REAL_PATH "${_venv}/${_home_entry}" _real_home)
endif()
file(RELATIVE_PATH _rel_home "${_venv}" "${_real_home}")

file(READ "${_cfg}" _cfg_contents)
string(
    REPLACE "home = ${_home_entry}"
    "home = ${_rel_home}"
    _cfg_contents
    "${_cfg_contents}"
)
file(WRITE "${_cfg}" "${_cfg_contents}")

set(_python_link "${_venv}/bin/python")
if(IS_SYMLINK "${_python_link}")
    file(REAL_PATH "${_python_link}" _real_python)
    file(RELATIVE_PATH _rel_python "${_venv}/bin" "${_real_python}")
    file(READ_SYMLINK "${_python_link}" _python_target)
    if(NOT _python_target STREQUAL _rel_python)
        file(REMOVE "${_python_link}")
        file(CREATE_LINK "${_rel_python}" "${_python_link}" SYMBOLIC)
    endif()
endif()
