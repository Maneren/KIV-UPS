include(${CMAKE_SOURCE_DIR}/cmake/TestTemplate.cmake)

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

# Auto-discover and add all test subdirectories
file(GLOB TEST_DIRS CONFIGURE_DEPENDS LIST_DIRECTORIES TRUE ./*)
foreach(DIR ${TEST_DIRS})
    if(IS_DIRECTORY ${DIR} AND EXISTS ${DIR}/CMakeLists.txt)
        add_subdirectory(${DIR})
    endif()
endforeach()
