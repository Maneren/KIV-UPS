# KIV/UPS

Implementation of the board game **Hive**: a C++ game engine and networked
server (`src/`) with a Python/raylib client (`apps/hive_client`).

## Rules of Hive

Hive is a two-player abstract strategy game played with hexagonal tiles
representing various insects. There is no board: tiles are placed adjacent to
one another, forming a shared hive. The goal is to completely surround your
opponent's Queen Bee.

- Each player starts with the same set of tiles: one Queen Bee, two Ants, two
  Spiders, two Beetles, and three Grasshoppers.
- On your turn you either place a new tile from your hand into the hive, or
  move a tile already in play.
- The Queen Bee must be placed within your first four turns.
- Each insect moves differently:
  - Queen Bees move one space at a time
  - Ants move anywhere around the hive
  - Spiders move around the hive, but only exactly three spaces
  - Beetles move one space at a time, and can climb on top of other insects
  - Grasshoppers jump in a straight line to the first empty space
- An insect may only be moved if:
  - it does not break the hive into two separate pieces,
  - it is the top-most insect at its tile, and
  - it physically fits through the gaps between adjacent tiles
    (except for Beetles and Grasshoppers which physically move over
    other insects).
- You win by surrounding the enemy Queen Bee with tiles (of either color).

See the [Wikipedia article](<https://en.wikipedia.org/wiki/Hive_(game)>) for the
full rules.

> [!NOTE]
> Only the basic set of pieces is implemented. There have been a few more
> "expansion" pieces added to the official game rules, but they are not
> implemented here.

## How to run

### Prerequisites

- A C++23 compiler (GCC or Clang; MSVC or MinGW for the Windows client)
- CMake 4.0+
- Make/Ninja or other CMake generator
- [just](https://github.com/casey/just) (optional, requires bash including MSYS/Git Bash)
- Python >= 3.12 with development headers and `pip` (for the Python client)

### Build

```bash
just configure  # configure the build in ./build (with Python enabled)
just build [Debug|Release] [target] # compile target or all when omitted
```

Without `just`:

```bash
# other generators also work but need different flags
cmake -B build [-G "Ninja Multi-Config"] [-DBUILD_PYTHON=ON]
cmake --build build --config [Debug|Release] [--target target]
```

The Python client and native bindings are built only when `BUILD_PYTHON=ON`
(`just configure` enables it). They use the Python interpreter found by CMake;
dependencies are installed into the build tree, so running the client needs
only a system Python matching the build interpreter's version/ABI (plus the
generated launcher).

### Run

```bash
just run Debug hive_server  # C++ server
just run Debug hive_client  # Python client (WIP)
```

Without `just`:

```bash
./build/bin/Debug/hive_server  # C++ server
./build/bin/Debug/hive_client  # Python client (WIP)
```

### Test

```bash
just test
```

Without `just`:

```bash
cmake --build build --config [Debug|Release] --target all_tests # build tests
ctest --test-dir build -C [Debug|Release]                       # run tests
```

### Windows client

Only the Python client is cross-platform; the C++ server, POSIX network modules
and C++ tests are skipped automatically on Windows/MSYS. From an MSYS2/MinGW
(or Git Bash) shell with CMake, Ninja, a C++ compiler and a matching Python 3
(development headers and `pip` included) on `PATH`:

```bash
just configure
just build Debug hive_client
./build/bin/Debug/hive_client
```

Windows Python must match the ABI used to build `hive_native` and the `raylib`
wheel (for example CPython 3.14 x64). In `cmd`/PowerShell use the generated
`build\bin\Debug\hive_client.cmd` (or `build\bin\hive_client.cmd` for
single-config generators). Pass `-DSANITIZERS=OFF` when configuring if the
sanitizer runtime is unavailable in the MSYS/MinGW environment. The client is
built natively on Windows; Linux Docker artifacts cannot be loaded by Windows
Python.
