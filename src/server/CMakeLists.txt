get_filename_component(LIB_NAME ${CMAKE_CURRENT_SOURCE_DIR} NAME)
auto_create_library(${LIB_NAME} DEPS proto net utils spdlog::spdlog_header_only)
target_compile_definitions(${LIB_NAME} PUBLIC SPDLOG_USE_STD_FORMAT)
