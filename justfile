root := justfile_directory()
builddir := root / "build"
export CMAKE_EXPORT_COMPILE_COMMANDS := "1"
export CMAKE_COLOR_DIAGNOSTICS := "ON"

# Print stdout and stderr on failed tests

export CTEST_OUTPUT_ON_FAILURE := "1"

# Number of threads to use for running tests (0 is auto)

export CTEST_PARALLEL_LEVEL := "0"

# Python environment variables are loaded from python.env.
set dotenv-load
set dotenv-filename := "python.env"

export UV_PROJECT_ENVIRONMENT := if env_var("UV_PROJECT_ENVIRONMENT") =~ "^/" { env_var("UV_PROJECT_ENVIRONMENT") } else { builddir / env_var("UV_PROJECT_ENVIRONMENT") }
export UV_PYTHON_INSTALL_DIR := if env_var("UV_PYTHON_INSTALL_DIR") =~ "^/" { env_var("UV_PYTHON_INSTALL_DIR") } else { builddir / env_var("UV_PYTHON_INSTALL_DIR") }
export PYTHONPYCACHEPREFIX := if env_var("PYTHONPYCACHEPREFIX") =~ "^/" { env_var("PYTHONPYCACHEPREFIX") } else { builddir / env_var("PYTHONPYCACHEPREFIX") }
export RUFF_CACHE_DIR := if env_var("RUFF_CACHE_DIR") =~ "^/" { env_var("RUFF_CACHE_DIR") } else { builddir / env_var("RUFF_CACHE_DIR") }

[private]
default:
    @just --list

configure build_system="Ninja Multi-Config" +args="": clean
    cmake -B {{ builddir }} -G "{{ build_system }}" -Wno-experimental -DBUILD_PYTHON=ON {{ args }}

build config="Debug" target="all":
    cmake --build {{ builddir }} --config {{ config }} --target {{ target }}

run config executable +args="": (build config executable)
    '{{ builddir }}/bin/{{ config }}/{{ executable }}' {{ args }}

test config="Debug": (build config "all_tests")
    ctest --test-dir {{ builddir }} -C {{ config }} -j {{ CTEST_PARALLEL_LEVEL }}

lint: lint-cpp lint-py

cpp_files := shell('find src apps test -type f \( -name "*.cpp" -or -name "*.h" -or -name "*.hpp" \) -not -path "**/external/*" -not -path "**/.*/*" | tr "\n" " "')

lint-cpp:
    clang-tidy -p {{ builddir }} --quiet {{ cpp_files }}

lint-py: (build "Debug" "hive_native_stub")
    uv run --project apps/hive_client --group dev ruff check apps test/python
    uv run --project apps/hive_client --group dev ty check --extra-search-path {{ builddir }}/python/Debug apps test/python

format: format-cpp format-py

format-cpp:
    clang-format -i {{ cpp_files }}
    gersemi -i . --definitions cmake --no-cache

format-py:
    uv run --project apps/hive_client --group dev ruff format apps test/python
    uv run --project apps/hive_client --group dev ruff check --fix apps test/python

clean:
    rm -rf build
