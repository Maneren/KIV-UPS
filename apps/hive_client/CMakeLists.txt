if(NOT BUILD_PYTHON)
    return()
endif()

set(_client_dir "${CMAKE_CURRENT_SOURCE_DIR}")
set(_packages_dir "${CMAKE_BINARY_DIR}/python/packages")
set(_native_dir "${CMAKE_BINARY_DIR}/python/$<CONFIG>")

nanobind_add_module(hive_native NB_SUPPRESS_WARNINGS
    "${_client_dir}/native/bindings.cpp"
)
target_link_libraries(hive_native PRIVATE hive)
if(SANITIZERS AND NOT MSVC)
    if(CXX_SANITIZER_RUNTIME_LIBS)
        target_link_libraries(
            hive_native
            PRIVATE
                "$<LINK_LIBRARY:WHOLE_ARCHIVE,${CXX_SANITIZER_RUNTIME_LIBS}>"
        )
    else()
        # Python extensions have no sanitized executable to provide the runtime.
        set(_asan "${CMAKE_BINARY_DIR}/hive_native_asan.cpp")
        file(
            WRITE "${_asan}"
            "extern \"C\" __attribute__((visibility(\"default\")))\n"
            "const char* __asan_default_options() {\n"
            "    return \"verify_asan_link_order=0\";\n"
            "}\n"
        )
        target_sources(hive_native PRIVATE "${_asan}")
    endif()
endif()
if(NOT MSVC)
    # nanobind expands casts and Python macros in this translation unit.
    target_compile_options(
        hive_native
        PRIVATE -Wno-old-style-cast -Wno-macro-redefined -Wno-cast-qual
    )
endif()
set_target_properties(
    hive_native
    PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${_native_dir}"
        RUNTIME_OUTPUT_DIRECTORY "${_native_dir}"
)

file(
    GENERATE OUTPUT "${_native_dir}/hive_native.pyi"
    INPUT "${_client_dir}/native/hive_native.pyi"
)

file(GLOB_RECURSE _python_sources CONFIGURE_DEPENDS "${_client_dir}/src/*.py")
list(
    APPEND _python_sources
    "${_client_dir}/pyproject.toml"
    "${_client_dir}/README.md"
)
set(_stage_dir "${CMAKE_BINARY_DIR}/python/src")
set(_packages_stamp "${_packages_dir}/.installed")
add_custom_command(
    OUTPUT "${_packages_stamp}"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${_stage_dir}"
    COMMAND
        "${CMAKE_COMMAND}" -E copy_directory "${_client_dir}/src"
        "${_stage_dir}/src"
    COMMAND
        "${CMAKE_COMMAND}" -E copy "${_client_dir}/pyproject.toml"
        "${_client_dir}/README.md" "${_stage_dir}/"
    COMMAND
        "${Python_EXECUTABLE}" -m pip install --disable-pip-version-check
        --no-input --upgrade --target "${_packages_dir}" "${_stage_dir}[dev]"
    COMMAND "${CMAKE_COMMAND}" -E touch "${_packages_stamp}"
    DEPENDS ${_python_sources}
    WORKING_DIRECTORY "${_client_dir}"
    COMMENT "Installing hive_client Python packages"
    VERBATIM
)
add_custom_target(hive_client_packages DEPENDS "${_packages_stamp}")

add_custom_target(hive_client ALL DEPENDS hive_client_packages hive_native)

get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
set(_launcher_dir
    "${CMAKE_BINARY_DIR}/bin/$<$<BOOL:${_multi_config}>:$<CONFIG>>"
)
set(_build_dir_rel
    "$<$<BOOL:${_multi_config}>:../..>$<$<NOT:$<BOOL:${_multi_config}>>:..>"
)

get_filename_component(_python_dir "${Python_EXECUTABLE}" DIRECTORY)
get_filename_component(_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
file(TO_NATIVE_PATH "${Python_EXECUTABLE}" _python_exe_native)

set(_launchers hive_client_launcher.py hive_client)
if(WIN32)
    list(APPEND _launchers hive_client.cmd)
endif()
set(_configured "${CMAKE_BINARY_DIR}/launcher")
file(MAKE_DIRECTORY "${_configured}")
foreach(_name IN LISTS _launchers)
    configure_file(
        "${_client_dir}/launcher/${_name}.in"
        "${_configured}/${_name}"
        @ONLY
    )
    file(
        GENERATE OUTPUT "${_launcher_dir}/${_name}"
        INPUT "${_configured}/${_name}"
        FILE_PERMISSIONS
            OWNER_READ
            OWNER_WRITE
            OWNER_EXECUTE
            GROUP_READ
            GROUP_EXECUTE
            WORLD_READ
            WORLD_EXECUTE
    )
endforeach()

install(PROGRAMS "${_launcher_dir}/hive_client" DESTINATION bin)
install(FILES "${_launcher_dir}/hive_client_launcher.py" DESTINATION bin)
if(WIN32)
    install(PROGRAMS "${_launcher_dir}/hive_client.cmd" DESTINATION bin)
endif()
install(
    DIRECTORY "${_client_dir}/"
    DESTINATION "python/hive_client"
    PATTERN ".venv" EXCLUDE
    PATTERN "launcher" EXCLUDE
    PATTERN "__pycache__" EXCLUDE
    PATTERN "*.pyc" EXCLUDE
)
