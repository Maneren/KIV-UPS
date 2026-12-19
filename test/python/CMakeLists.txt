if(NOT BUILD_PYTHON)
    return()
endif()

if(NOT UV)
    find_program(UV uv REQUIRED DOC "uv package manager")
endif()

set(_client_dir "${CMAKE_SOURCE_DIR}/apps/hive_client")
set(_pythonpath "${CMAKE_BINARY_DIR}/python/$<CONFIG>")

set(_env
    "\
UV_PROJECT_ENVIRONMENT=${HIVE_CLIENT_ENV_UV_PROJECT_ENVIRONMENT};\
UV_PYTHON_INSTALL_DIR=${HIVE_CLIENT_ENV_UV_PYTHON_INSTALL_DIR};\
UV_PYTHON_PREFERENCE=${HIVE_CLIENT_ENV_UV_PYTHON_PREFERENCE};\
PYTHONPYCACHEPREFIX=${HIVE_CLIENT_ENV_PYTHONPYCACHEPREFIX}"
)

add_test(
    NAME hive_client.import
    COMMAND
        "${CMAKE_COMMAND}" -E env "PYTHONPATH=${_pythonpath}" "${UV}" run
        --project "${_client_dir}" --no-sync python -c "import hive_client"
    WORKING_DIRECTORY "${_client_dir}"
)
add_test(
    NAME hive_client.pytest
    COMMAND
        "${CMAKE_COMMAND}" -E env "PYTHONPATH=${_pythonpath}" "${UV}" run
        --project "${_client_dir}" --no-sync --group dev pytest -o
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
