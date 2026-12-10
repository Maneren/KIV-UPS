# Each source subdirectory becomes <name>_tests and links the library with the
# same name.
file(GLOB TEST_DIRS CONFIGURE_DEPENDS LIST_DIRECTORIES TRUE ./*)
set(TEST_TARGETS)
foreach(DIR ${TEST_DIRS})
    get_filename_component(DIR_NAME ${DIR} NAME)
    file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS "${DIR}/*.cpp")
    if(TEST_SOURCES)
        create_test_executable(
            ${DIR_NAME}_tests
            SOURCES ${TEST_SOURCES}
            DEPENDS ${DIR_NAME}
            COMPILE_DEFS TEST_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/test/fixtures"
            INCLUDE_DIRS ${CMAKE_SOURCE_DIR}/test/support
            CXX_STD 23
        )
        list(APPEND TEST_TARGETS ${DIR_NAME}_tests)
    endif()
endforeach()

if(TEST_TARGETS)
    add_dependencies(all_tests ${TEST_TARGETS})
endif()
