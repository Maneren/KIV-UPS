if(UNIX)
    file(GLOB E2E_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.sh")
    foreach(SCRIPT ${E2E_SCRIPTS})
        get_filename_component(TEST_NAME ${SCRIPT} NAME_WE)
        add_test(
            NAME "e2e.${TEST_NAME}"
            COMMAND
                "${CMAKE_COMMAND}" -E env "${SCRIPT}"
                "$<TARGET_FILE:hive_server>"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        )
        set_tests_properties(
            "e2e.${TEST_NAME}"
            PROPERTIES LABELS "e2e" TIMEOUT 60 SKIP_RETURN_CODE 77
        )
    endforeach()

    add_dependencies(all_tests hive_server)
endif()
