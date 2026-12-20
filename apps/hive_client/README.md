# Hive client

Python GUI client for the Hive game, using the
[raylib](https://github.com/raysan5/raylib) and
[raygui](https://github.com/raysan5/raygui) libraries through their
[Python bindings](https://pypi.org/project/raylib/).

## Runtime requirements

- Python 3.12 or newer, matching the Python version and ABI used by the build
- `raylib~=6.2`
- The built `hive_native` extension and generated launcher
- A display with OpenGL support for the GUI

Use the generated `./build/bin/<BUILD_TYPE>/hive_client` script. See the [root
README](../../README.md) for build instructions.

## Arguments

```text
usage: hive_client [-h] [--host HOST] [--port PORT] [--nick NICK]
                   [--lobby LOBBY] [--log-level LEVEL]

options:
  -h, --help            show this help message and exit
  --host HOST           server host (default: 127.0.0.1)
  --port PORT           server port (default: 8080)
  --nick NICK           player nick (default: $USER)
  --lobby LOBBY         lobby name to prefill (default: choose from list)
  --log-level LEVEL     DEBUG, INFO, WARNING, ERROR or CRITICAL (default: INFO)
```

Nick and lobby names must be valid printable ASCII names without leading or
trailing spaces.
