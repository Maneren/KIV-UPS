include_guard(GLOBAL)

include(${CMAKE_SOURCE_DIR}/cmake/CompilerFlags.cmake)

function(set_compiler_and_linker_flags TARGET)
    cmake_parse_arguments(ARGS "" "CXX_STD" "" ${ARGN})

    set_target_properties(${TARGET} PROPERTIES POSITION_INDEPENDENT_CODE ON)

    if(ARGS_CXX_STD)
        set_target_properties(${TARGET} PROPERTIES CXX_STANDARD ${ARGS_CXX_STD})
    endif()

    target_compile_options(${TARGET} PRIVATE ${CXX_WARNING_FLAGS})
    if(WERROR)
        target_compile_options(${TARGET} PRIVATE ${CXX_WERROR_FLAGS})
    endif()

    # Debug information for debug-ish configs.
    set(USE_DEBUG_INFO $<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>)

    target_compile_options(
        ${TARGET}
        PRIVATE
            $<$<CONFIG:Debug>:${CXX_DEBUG_OPT_FLAGS}>
            $<${USE_DEBUG_INFO}>:${CXX_DEBUG_INFO_FLAGS}>
            ${CXX_HARDENING_FLAGS}
            $<$<CONFIG:Release>:${CXX_SECTION_FLAGS}>
    )

    # _FORTIFY_SOURCE only works with optimisation and fights ASan.
    if(FORTIFY_FLAGS AND NOT SANITIZERS)
        target_compile_options(
            ${TARGET}
            PRIVATE $<$<NOT:$<CONFIG:Debug>>:${FORTIFY_FLAGS}>
        )
    endif()

    target_link_options(
        ${TARGET}
        PRIVATE
            ${CXX_LINK_HARDENING_FLAGS}
            $<$<CONFIG:Release>:${CXX_LINK_GC_FLAGS}>
            $<$<CONFIG:Release>:${CXX_LINK_ICF_FLAGS}>
    )

    if(USE_PCH)
        # Shared PCH: heavy + frequently included std headers
        target_precompile_headers(
            ${TARGET}
            PRIVATE
                <expected>
                <format>
                <functional>
                <optional>
                <print>
                <span>
                <string>
                <string_view>
                <unordered_map>
                <unordered_set>
                <utility>
                <variant>
                <vector>
        )
    endif()

    get_property(THIN_ARCHIVE GLOBAL PROPERTY THIN_ARCHIVE)
    # --thin is a GNU/LLVM ar extension
    if(THIN_ARCHIVE AND NOT MSVC AND NOT APPLE)
        set_property(
            TARGET ${TARGET}
            APPEND
            PROPERTY STATIC_LIBRARY_OPTIONS "--thin"
        )
    endif()
endfunction()

# Makes a shared library or module self-contained when built with sanitizers.
# Python extensions have no sanitized executable to provide the runtime, so
# Clang's runtime is embedded statically. GCC links its runtime dynamically, but
# loads it after the interpreter; allow that ordering for dlopen'ed modules.
function(link_sanitizer_runtime TARGET)
    if(NOT SANITIZERS OR MSVC)
        return()
    endif()

    if(CXX_SANITIZER_RUNTIME_LIBS)
        target_link_libraries(
            ${TARGET}
            PRIVATE
                "$<LINK_LIBRARY:WHOLE_ARCHIVE,${CXX_SANITIZER_RUNTIME_LIBS}>"
        )
        return()
    endif()

    set(_asan_options "${CMAKE_CURRENT_BINARY_DIR}/${TARGET}_asan_options.cpp")
    file(
        WRITE "${_asan_options}"
        [=[
extern "C" __attribute__((visibility("default")))
const char* __asan_default_options() {
    return "verify_asan_link_order=0";
}
]=]
    )
    target_sources(${TARGET} PRIVATE "${_asan_options}")
endfunction()

function(add_include_directories TARGET VISIBILITY DIRS)
    if(DIRS)
        target_include_directories(${TARGET} ${VISIBILITY} ${DIRS})
    endif()
endfunction()

function(set_output_directories TARGET TYPE)
    if(TYPE STREQUAL "LIBRARY")
        set_target_properties(
            ${TARGET}
            PROPERTIES
                ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
                LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
                RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )
    elseif(TYPE STREQUAL "EXECUTABLE")
        set_target_properties(
            ${TARGET}
            PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )
    elseif(TYPE STREQUAL "TEST")
        set_target_properties(
            ${TARGET}
            PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test/bin
                FOLDER "Tests"
        )
    endif()
endfunction()

function(set_version_properties TARGET VERSION)
    if(VERSION)
        # SOVERSION is the ABI major; VERSION is the full release string.
        string(REGEX MATCH "^[0-9]+" SOVERSION "${VERSION}")
        set_target_properties(
            ${TARGET}
            PROPERTIES VERSION ${VERSION} SOVERSION ${SOVERSION}
        )
    endif()
endfunction()
