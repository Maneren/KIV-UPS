# Hive client

Python GUI client for the Hive game. Uses the
[raylib](https://github.com/raysan5/raylib) and [raygui](https://github.com/raysan5/raygui)
libraries via [their Python bindings](https://pypi.org/project/raylib/).

```bash
just build Debug hive_client
just run Debug hive_client [args...]
```

On Windows use the generated `build\bin\Debug\hive_client.cmd`. The client is
built with CMake and runs with the system Python matching the build Python; see
[root README](../../README.md) for commands without `just` and Windows/MSYS
notes.

```txt
usage: hive_client [-h] [--host HOST] [--port PORT] [--nick NICK] [--lobby LOBBY]

Hive game client (Python)

options:
  -h, --help     show this help message and exit
  --host HOST    Server host (default: 127.0.0.1)
  --port PORT    Server port (default: 8080)
  --nick NICK    Player nick (default: $USER)
  --lobby LOBBY  Lobby name to prefill (default: choose from a list)
```
