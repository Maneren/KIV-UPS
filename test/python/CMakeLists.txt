if(NOT BUILD_PYTHON)
    return()
endif()

set(_client_dir "${CMAKE_SOURCE_DIR}/apps/hive_client")
set(_sep ":")
if(WIN32 AND NOT MSYS)
    set(_sep ";")
endif()
set(_pythonpath
    "${CMAKE_BINARY_DIR}/python/packages${_sep}${CMAKE_BINARY_DIR}/python/$<CONFIG>"
)
set(_run
    "${CMAKE_COMMAND}"
    -E
    env
    "PYTHONPATH=${_pythonpath}"
    "${Python_EXECUTABLE}"
)

add_test(NAME hive_client.import COMMAND ${_run} -c "import hive_client")
add_test(
    NAME hive_client.pytest
    COMMAND
        ${_run} -m pytest -o "cache_dir=${CMAKE_BINARY_DIR}/pytest-cache"
        "${CMAKE_CURRENT_SOURCE_DIR}/hive_client"
)
set_tests_properties(
    hive_client.import
    hive_client.pytest
    PROPERTIES
        LABELS "python"
        WORKING_DIRECTORY "${_client_dir}"
        ENVIRONMENT "PYTHONPYCACHEPREFIX=${CMAKE_BINARY_DIR}/pycache"
)

add_dependencies(all_tests hive_client)
