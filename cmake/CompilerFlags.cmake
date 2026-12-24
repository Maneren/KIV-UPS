include_guard(GLOBAL)
include(CheckCXXSourceCompiles)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# PROBE includes linking so both compile and link flags can be filtered.
function(cxx_flags OUT PROBE)
    set(supported "")
    foreach(flag IN LISTS ARGN)
        string(MAKE_C_IDENTIFIER "CXX_${PROBE}_SUPPORTS${flag}" cache_var)
        if(NOT DEFINED ${cache_var})
            set(CMAKE_REQUIRED_FLAGS "${flag}")
            set(CMAKE_REQUIRED_LINK_OPTIONS "${flag}")
            check_cxx_source_compiles("int main() { return 0; }" ${cache_var})
            unset(CMAKE_REQUIRED_FLAGS)
            unset(CMAKE_REQUIRED_LINK_OPTIONS)
        endif()
        if(${cache_var})
            list(APPEND supported "${flag}")
        endif()
    endforeach()
    set(${OUT} "${supported}" PARENT_SCOPE)
endfunction()

if(MSVC)
    # `cl.exe` silently ignores unknown options.
    set(CXX_WARNING_FLAGS /W4)
    set(CXX_WERROR_FLAGS /WX)
    set(CXX_DEBUG_INFO_FLAGS /Zi)
    set(CXX_DEBUG_OPT_FLAGS /Od)
else()
    cxx_flags(
        CXX_WARNING_FLAGS
        WARN
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Wcast-align
        -Wcast-qual
        -Wunused
        -Woverloaded-virtual
        -Wdouble-promotion
        -Wimplicit-fallthrough
        -Wundef
        -Wnull-dereference
    )
    # GCC-only diagnostics; Clang warns that it does not know these.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        list(
            APPEND CXX_WARNING_FLAGS
            -Wduplicated-cond
            -Wlogical-op
            -Wuseless-cast
        )
    endif()
    cxx_flags(CXX_WERROR_FLAGS WARN -Werror)
    cxx_flags(CXX_DEBUG_INFO_FLAGS INFO -g3 -gdwarf-5 -fno-omit-frame-pointer)
    cxx_flags(CXX_DEBUG_OPT_FLAGS OPT -Og)
    cxx_flags(CXX_SECTION_FLAGS SECTION -ffunction-sections -fdata-sections)
    cxx_flags(CXX_LINK_GC_FLAGS GC -Wl,--gc-sections)
    cxx_flags(
        CXX_HARDENING_FLAGS
        HARDENING
        -fstack-protector-strong
        -fcf-protection=full
        -ffile-prefix-map=${CMAKE_SOURCE_DIR}=.
    )
    cxx_flags(CXX_LINK_HARDENING_FLAGS RELRO -Wl,-z,relro -Wl,-z,now)
    cxx_flags(CXX_LINK_ICF_FLAGS ICF -Wl,--icf=all)
    cxx_flags(FORTIFY_FLAGS FORTIFY -D_FORTIFY_SOURCE=3)
endif()

add_library(project_options INTERFACE)
target_compile_options(
    project_options
    INTERFACE
        ${CXX_WARNING_FLAGS}
        $<$<BOOL:${WERROR}>:${CXX_WERROR_FLAGS}>
        "$<$<CONFIG:Debug>:${CXX_DEBUG_OPT_FLAGS}>"
        "$<$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>:${CXX_DEBUG_INFO_FLAGS}>"
        ${CXX_HARDENING_FLAGS}
        "$<$<CONFIG:Release>:${CXX_SECTION_FLAGS}>"
)
# _FORTIFY_SOURCE only works with optimisation and fights ASan.
if(FORTIFY_FLAGS AND NOT SANITIZERS)
    target_compile_options(
        project_options
        INTERFACE "$<$<NOT:$<CONFIG:Debug>>:${FORTIFY_FLAGS}>"
    )
endif()
target_link_options(
    project_options
    INTERFACE
        ${CXX_LINK_HARDENING_FLAGS}
        "$<$<CONFIG:Release>:${CXX_LINK_GC_FLAGS}>"
        "$<$<CONFIG:Release>:${CXX_LINK_ICF_FLAGS}>"
)
if(NOT MSVC)
    target_link_options(
        project_options
        INTERFACE -static-libstdc++ -static-libgcc
    )
endif()

if(SANITIZERS)
    if(MSVC)
        target_compile_options(project_options INTERFACE /fsanitize=address)
        target_link_options(project_options INTERFACE /fsanitize=address)
    else()
        cxx_flags(
            SANITIZER_FLAGS
            SANITIZE
            -fsanitize=address
            -fsanitize=undefined
            -fsanitize=leak
            -fno-sanitize-recover=all
            -fno-omit-frame-pointer
        )
        if(SANITIZER_FLAGS)
            target_compile_options(project_options INTERFACE ${SANITIZER_FLAGS})
            target_link_options(project_options INTERFACE ${SANITIZER_FLAGS})
            # Clang does not link the sanitizer runtime into shared modules.
            if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
                foreach(runtime asan asan_cxx)
                    execute_process(
                        COMMAND
                            "${CMAKE_CXX_COMPILER}"
                            -print-file-name=libclang_rt.${runtime}.a
                        OUTPUT_VARIABLE _runtime
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                    )
                    if(EXISTS "${_runtime}")
                        list(APPEND CXX_SANITIZER_RUNTIME_LIBS "${_runtime}")
                    endif()
                endforeach()
            endif()
        else()
            message(WARNING "SANITIZERS not supported by ${CMAKE_CXX_COMPILER}")
        endif()
    endif()
endif()

if(USE_PCH)
    set(_pch
        <expected>
        <format>
        <functional>
        <optional>
        <span>
        <string>
        <string_view>
        <utility>
        <variant>
        <vector>
    )
    add_library(project_pch INTERFACE)
    target_precompile_headers(project_pch INTERFACE ${_pch})
    target_link_libraries(project_options INTERFACE project_pch)
endif()

if(USE_IPO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT _ipo_ok OUTPUT _ipo_err LANGUAGES CXX)
    if(_ipo_ok)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
    else()
        message(WARNING "IPO is not supported, disabling: ${_ipo_err}")
    endif()
endif()

if(USE_CCACHE)
    find_program(_ccache NAMES ccache sccache)
    if(_ccache)
        set(CMAKE_CXX_COMPILER_LAUNCHER "${_ccache}")
    else()
        message(WARNING "ccache not found")
    endif()
endif()
