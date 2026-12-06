create_test_executable(
    proto_tests
    SOURCES proto/message_tests.cpp
    DEPENDS proto utils
    CXX_STD 23
)

create_test_executable(
    net_tests
    SOURCES net/address_tests.cpp net/stream_tests.cpp
    DEPENDS net
    CXX_STD 23
)

create_test_executable(
    threadpool_tests
    SOURCES threadpool/threadpool_tests.cpp
    DEPENDS threadpool utils
    CXX_STD 23
)

create_test_executable(
    utils_tests
    SOURCES utils/serde_tests.cpp
    DEPENDS utils
    CXX_STD 23
)

create_test_executable(
    cli_tests
    SOURCES cli/cli_tests.cpp
    DEPENDS cli
    CXX_STD 23
)

create_test_executable(
    hive_tests
    SOURCES hive/board_tests.cpp hive/game_tests.cpp
    DEPENDS hive utils
    CXX_STD 23
)

create_test_executable(
    server_tests
    SOURCES
        server/lobby_tests.cpp
        server/delivery_tests.cpp
        server/ack_tracker_tests.cpp
        server/error_tracker_tests.cpp
        server/heartbeat_tests.cpp
    DEPENDS server proto utils
    CXX_STD 23
)

add_dependencies(
    all_tests
    proto_tests
    net_tests
    threadpool_tests
    utils_tests
    cli_tests
    hive_tests
    server_tests
)
