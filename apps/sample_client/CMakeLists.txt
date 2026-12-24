get_filename_component(APP_NAME ${CMAKE_CURRENT_SOURCE_DIR} NAME)
auto_create_executable(${APP_NAME} DEPENDS CLI11::CLI11 net utils VERSION 1.0.0)
