if(UNIX)
    add_test(
        NAME "e2e.play_game"
        COMMAND
            "${CMAKE_COMMAND}" -E env "${CMAKE_CURRENT_SOURCE_DIR}/play_game.sh"
            "$<TARGET_FILE:hive_server>"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    set_tests_properties("e2e.play_game" PROPERTIES LABELS "e2e" TIMEOUT 60)

    if(EXISTS "/proc/self/status")
        add_test(
            NAME "e2e.oversized_line"
            COMMAND
                "${CMAKE_COMMAND}" -E env
                "${CMAKE_CURRENT_SOURCE_DIR}/oversized_line.sh"
                "$<TARGET_FILE:hive_server>"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        )
        set_tests_properties(
            "e2e.oversized_line"
            PROPERTIES LABELS "e2e" TIMEOUT 60
        )
    endif()

    add_dependencies(all_tests hive_server)
endif()
