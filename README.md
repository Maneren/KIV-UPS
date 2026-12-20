# KIV/UPS

Implementation of the [board game **Hive**](<https://en.wikipedia.org/wiki/Hive_(game)>):
a C++ game engine and networked server in `src/`, with a Python/raylib client in
`apps/hive_client`.

## Rules of Hive

Hive is a two-player game played with hexagonal bug tiles. There is no board;
tiles form a shared hive. The goal is to surround the opponent's Queen Bee.

- Each player has one Queen Bee, two Ants, two Spiders, two Beetles and three
  Grasshoppers.
- On a turn you either place a new tile or move one already in play.
- The Queen Bee must be placed within your first four turns.
- Queens and Beetles move one space; Ants can move anywhere around the hive;
  Spiders move exactly three spaces; Grasshoppers jump in a straight line to
  the first empty space. Beetles can also climb on other pieces.
- A moved piece must be on top, must not split the hive, and must fit through
  gaps (except Beetles and Grasshoppers).
- You win by surrounding the enemy Queen Bee.

See the [Wikipedia article](<https://en.wikipedia.org/wiki/Hive_(game)>) for the
full rules.

> [!NOTE]
> Only the basic set of pieces is implemented; expansion pieces are not.

## How to run

### Prerequisites

- A C++23 compiler (GCC or Clang; MSVC or MinGW for Windows)
- CMake 4.0+
- A suitable CMake generator (Ninja is recommended, but other work too)
- [just](https://github.com/casey/just) (optional)
- Python >= 3.12 with development headers and `pip` (for the client)

### Build

```bash
just configure
just build [Debug|Release] [target]
```

Without `just`:

```bash
cmake -B build [-G "Ninja Multi-Config"] [-DBUILD_PYTHON=ON]
cmake --build build --config [Debug|Release] [--target target]
```

`just configure` enables `BUILD_PYTHON=ON`, which builds the Python client and
native bindings. Python dependencies are installed into the build tree.

### Run

```bash
just run Debug hive_server
just run Debug hive_client
```

Without `just`:

```bash
./build/bin/Debug/hive_server
./build/bin/Debug/hive_client
```

See the [server README](apps/hive_server/README.md) and
[client README](apps/hive_client/README.md) for their runtime dependencies and
command-line arguments.

### Test

```bash
just test
```

Without `just`:

```bash
cmake --build build --config [Debug|Release] --target tests
```

### Platform notes

The server is POSIX dependent, while the client is cross-platform – only
requirement is the C++ toolchain. However, the `hive_native` extension and
`raylib` wheel build against both the target platform and the Python ABI (for
example CPython 3.14 x64), so build artifacts cannot be moved between Linux and
Windows nor between different version of Python.
