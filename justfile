root := justfile_directory()
builddir := root / "build"
python := if os() == "windows" { "python" } else { "python3" }
pathsep := if os() == "windows" { ";" } else { ":" }
pythonpath := builddir / "python" / "packages" + pathsep + builddir / "python" / "Debug"
export CMAKE_EXPORT_COMPILE_COMMANDS := "1"
export CMAKE_COLOR_DIAGNOSTICS := "ON"

# Print stdout and stderr on failed tests

export CTEST_OUTPUT_ON_FAILURE := "1"

# Number of threads to use for running tests (0 is auto)

export CTEST_PARALLEL_LEVEL := "0"

# Use bash so the same recipes work on Linux and in MSYS/Git Bash on Windows.
set shell := ["bash", "-euo", "pipefail", "-c"]

# Python environment variables are loaded from python.env.
set dotenv-load
set dotenv-filename := "python.env"

export PYTHONPYCACHEPREFIX := if env_var("PYTHONPYCACHEPREFIX") =~ "^([A-Za-z]:|/)" { env_var("PYTHONPYCACHEPREFIX") } else { builddir / env_var("PYTHONPYCACHEPREFIX") }
export RUFF_CACHE_DIR := if env_var("RUFF_CACHE_DIR") =~ "^([A-Za-z]:|/)" { env_var("RUFF_CACHE_DIR") } else { builddir / env_var("RUFF_CACHE_DIR") }

[private]
default:
    @just --list

configure build_system="Ninja Multi-Config" +args="": clean
    cmake -B {{ builddir }} -G "{{ build_system }}" -Wno-experimental -DBUILD_PYTHON=ON {{ args }}

build config="Debug" target="all":
    cmake --build {{ builddir }} --config {{ config }} --target {{ target }}

run config executable +args="": (build config executable)
    "{{ builddir }}/bin/{{ config }}/{{ executable }}" {{ args }}

test config="Debug": (build config "all_tests")
    ctest --test-dir {{ builddir }} -C {{ config }} -j {{ CTEST_PARALLEL_LEVEL }}

lint: lint-cpp lint-py

cpp_files := shell('find src apps test -type f \( -name "*.cpp" -or -name "*.h" -or -name "*.hpp" \) -not -path "**/external/*" -not -path "**/.*/*" | tr "\n" " "')

lint-cpp:
    clang-tidy -p {{ builddir }} --quiet {{ cpp_files }}

lint-py: (build "Debug" "hive_client")
    PYTHONPATH="{{ pythonpath }}" {{ python }} -m ruff check apps test/python
    PYTHONPATH="{{ pythonpath }}" {{ python }} -m ty check --extra-search-path "{{ builddir }}/python/Debug" apps test/python

format: format-cpp format-py

format-cpp:
    clang-format -i {{ cpp_files }}
    gersemi -i . --definitions cmake --no-cache

format-py: (build "Debug" "hive_client")
    PYTHONPATH="{{ pythonpath }}" {{ python }} -m ruff format apps test/python
    PYTHONPATH="{{ pythonpath }}" {{ python }} -m ruff check --fix apps test/python

clean:
    cmake -E rm -rf "{{ builddir }}"
