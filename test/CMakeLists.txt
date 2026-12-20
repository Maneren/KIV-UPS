include(GoogleTest)

add_custom_target(
    tests
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure --parallel -C $<CONFIG>
    DEPENDS all_tests
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Running all tests"
)
add_custom_target(all_tests)

if(WIN32 OR MSYS)
    if(BUILD_PYTHON)
        add_subdirectory(python)
    endif()
    return()
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test/bin)
set(CMAKE_FOLDER Tests)
include_directories(${CMAKE_SOURCE_DIR}/test/support)
add_compile_definitions(
    TESTING_ENABLED=1
    $<$<CONFIG:Debug>:DEBUG_TESTS=1>
    TEST_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/test/fixtures"
)
foreach(_dir e2e python unit)
    add_subdirectory(${_dir})
endforeach()
