include(FetchContent)

if(WIN32)
    # Prevent overriding the parent project's compiler/linker settings.
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
endif()
FetchContent_Declare(
    GTest
    GIT_REPOSITORY https://github.com/google/googletest
    GIT_TAG v1.18.0
    GIT_SHALLOW ON
    FIND_PACKAGE_ARGS GLOBAL
)
set(SPDLOG_USE_STD_FORMAT ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog
    GIT_TAG v1.17.0
    GIT_SHALLOW ON
    FIND_PACKAGE_ARGS GLOBAL
)
FetchContent_Declare(
    CLI11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11
    GIT_TAG v2.7.2
    GIT_SHALLOW ON
    FIND_PACKAGE_ARGS GLOBAL
)
FetchContent_Declare(
    nanobind
    GIT_REPOSITORY https://github.com/wjakob/nanobind
    GIT_TAG v3.1.0
    GIT_SHALLOW ON
    FIND_PACKAGE_ARGS GLOBAL
)
FetchContent_MakeAvailable(GTest spdlog CLI11)
if(BUILD_PYTHON)
    FetchContent_MakeAvailable(nanobind)
endif()
