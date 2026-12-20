# Each source subdirectory becomes <name>_tests and links the library with the
# same name.
file(GLOB TEST_DIRS CONFIGURE_DEPENDS LIST_DIRECTORIES TRUE ./*)
set(TEST_TARGETS)
foreach(DIR ${TEST_DIRS})
    get_filename_component(DIR_NAME ${DIR} NAME)
    file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS "${DIR}/*.cpp")
    if(NOT TEST_SOURCES)
        continue()
    endif()
    set(_target ${DIR_NAME}_tests)
    add_executable(${_target} EXCLUDE_FROM_ALL ${TEST_SOURCES})
    target_link_libraries(
        ${_target}
        PRIVATE
            ${DIR_NAME}
            GTest::gtest
            GTest::gtest_main
            $<TARGET_NAME_IF_EXISTS:GTest::gmock>
    )
    if(USE_PCH)
        target_precompile_headers(${_target} PRIVATE <gtest/gtest.h>)
    endif()
    gtest_discover_tests(${_target} PROPERTIES LABELS "gtest")
    list(APPEND TEST_TARGETS ${_target})
endforeach()

if(TEST_TARGETS)
    add_dependencies(all_tests ${TEST_TARGETS})
endif()
