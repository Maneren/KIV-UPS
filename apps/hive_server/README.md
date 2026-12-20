# Hive server

C++ TCP server for the Hive game.

## Runtime requirements

- A POSIX system with TCP sockets (the server will not build on, e.g., Windows)
- The standard C++ runtime libraries
- An available TCP port for listening

No extra services or data files are needed. See the
[root README](../../README.md) for build instructions.

## Arguments

```text
Usage: hive_server [--max-players N] [--max-lobbies N] [address]
```

- `address` — listen address (default: `[::]:8080`)
- `--max-players N` — maximum connected players (unlimited if omitted)
- `--max-lobbies N` — maximum lobbies (unlimited if omitted)

## Notes

- Each connected client gets two threads: a reader and a writer.
- Sessions are kept for 30 seconds after a disconnect so the player can reconnect.
- The server sends `PING` after 10 seconds without client input and rejects
  frames longer than 16 KiB.
