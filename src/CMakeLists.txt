# Add external dependencies
add_subdirectory(external)

# Auto-discover and build all library subdirectories
file(GLOB LIB_DIRS LIST_DIRECTORIES TRUE ./*)
foreach(DIR ${LIB_DIRS})
    get_filename_component(DIR_NAME ${DIR} NAME)
    set(POSIX_ONLY_DIRS net proto server cli)
    if(
        IS_DIRECTORY ${DIR}
        AND EXISTS ${DIR}/CMakeLists.txt
        AND NOT DIR_NAME STREQUAL "external"
        AND NOT ((WIN32 OR MSYS) AND DIR_NAME IN_LIST POSIX_ONLY_DIRS)
    )
        add_subdirectory(${DIR})
    endif()
endforeach()

# Install headers
file(GLOB INCLUDE_DIRS CONFIGURE_DEPENDS LIST_DIRECTORIES TRUE include/*)
if(INCLUDE_DIRS)
    install(DIRECTORY ${INCLUDE_DIRS} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()
