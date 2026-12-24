include(${CMAKE_CURRENT_LIST_DIR}/CompilerFlags.cmake)

function(auto_create_library TARGET)
    cmake_parse_arguments(
        LIB
        "INTERFACE;STATIC;SHARED;OBJECT"
        ""
        "DEPS"
        ${ARGN}
    )
    file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.cxx src/*.cc)
    file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS include/*.h include/*.hpp)
    if(LIB_INTERFACE)
        add_library(${TARGET} INTERFACE)
        target_link_libraries(${TARGET} INTERFACE "${LIB_DEPS}" project_options)
    else()
        if(LIB_SHARED)
            add_library(${TARGET} SHARED ${SOURCES})
        elseif(LIB_OBJECT)
            add_library(${TARGET} OBJECT ${SOURCES})
        elseif(LIB_STATIC)
            add_library(${TARGET} STATIC ${SOURCES})
        else()
            add_library(${TARGET} ${SOURCES})
        endif()
        target_link_libraries(${TARGET} PUBLIC "${LIB_DEPS}" project_options)
        if(THIN_ARCHIVE AND NOT MSVC AND NOT APPLE)
            set_property(
                TARGET ${TARGET}
                APPEND
                PROPERTY STATIC_LIBRARY_OPTIONS --thin
            )
        endif()
    endif()
    target_sources(
        ${TARGET}
        PUBLIC
            FILE_SET HEADERS
                BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/include
                FILES ${HEADERS}
    )
endfunction()

function(auto_create_executable TARGET)
    cmake_parse_arguments(EXE "CONSOLE;GUI" "VERSION" "DEPENDS" ${ARGN})
    file(
        GLOB_RECURSE SOURCES
        CONFIGURE_DEPENDS
        src/*.cpp
        src/*.c
        src/*.cxx
        src/*.cc
    )
    add_executable(${TARGET} ${SOURCES})
    target_link_libraries(${TARGET} PRIVATE "${EXE_DEPENDS}" project_options)
    if(EXE_VERSION)
        string(REGEX MATCH "^[0-9]+" SOVERSION "${EXE_VERSION}")
        set_target_properties(
            ${TARGET}
            PROPERTIES VERSION ${EXE_VERSION} SOVERSION ${SOVERSION}
        )
    endif()
    if(WIN32 AND (EXE_CONSOLE OR EXE_GUI))
        set_target_properties(${TARGET} PROPERTIES WIN32_EXECUTABLE ${EXE_GUI})
    endif()
endfunction()
