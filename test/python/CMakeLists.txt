if(NOT BUILD_PYTHON)
    return()
endif()

set(_client_dir "${CMAKE_SOURCE_DIR}/apps/hive_client")
if(WIN32 AND NOT MSYS)
    set(_pathsep ";")
else()
    set(_pathsep ":")
endif()
set(_pythonpath
    "${CMAKE_BINARY_DIR}/python/packages${_pathsep}${CMAKE_BINARY_DIR}/python/$<CONFIG>"
)

set(_env
    "\
PYTHONPYCACHEPREFIX=${HIVE_CLIENT_ENV_PYTHONPYCACHEPREFIX}"
)

add_test(
    NAME hive_client.import
    COMMAND
        "${CMAKE_COMMAND}" -E env "PYTHONPATH=${_pythonpath}"
        "${Python_EXECUTABLE}" -c "import hive_client"
    WORKING_DIRECTORY "${_client_dir}"
)
add_test(
    NAME hive_client.pytest
    COMMAND
        "${CMAKE_COMMAND}" -E env "PYTHONPATH=${_pythonpath}"
        "${Python_EXECUTABLE}" -m pytest -o
        "cache_dir=${CMAKE_BINARY_DIR}/pytest-cache"
        "${CMAKE_CURRENT_SOURCE_DIR}/hive_client"
    WORKING_DIRECTORY "${_client_dir}"
)
set_tests_properties(
    hive_client.import
    hive_client.pytest
    PROPERTIES LABELS "python" ENVIRONMENT "${_env}"
)

add_dependencies(all_tests hive_client)
