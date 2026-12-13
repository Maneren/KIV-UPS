# Hive Protocol

```lpeg
digit     ::= [0-9]
-- Printable ASCII; interior names may contain a space.
name_char ::= [\x20-\x7E]
-- Printable ASCII excluding space for the first and last character.
edge_char ::= [\x21-\x7E]
sep       ::= " "

magic     ::= "HIVE" sep

nick_len  ::= digit digit -- 03-16
lobby_len ::= digit digit -- 03-32
count     ::= digit digit -- 00-99
queue_pos ::= uint      -- 1-based, variable width
uint      ::= digit+      -- variable-width unsigned, e.g. turn counts
nick      ::= SEQUENCE { nick_len, edge_char, name_char+, edge_char }
lobby     ::= SEQUENCE { lobby_len, edge_char, name_char+, edge_char }

coord     ::= SEQUENCE { ["-"], digit+ }   -- int32 range, variable width
-- tile position (p, q)
pos ::= SEQUENCE {
    coord,
    sep,
    coord
}
-- lobby entry: name + occupant count
lobby_entry ::= SEQUENCE {
    lobby,
    sep,
    count
}
piece ::= "Q" -- queen
        / "S" -- spider
        / "B" -- beetle
        / "G" -- grasshopper
        / "A" -- ant
color ::= "W" / "B" -- white / black
rej_code ::= "BAD_SYNTAX"    -- malformed message, including invalid names
           / "NOT_YOUR_TURN" -- not your turn
           / "ILLEGAL_MOVE"  -- illegal place/move per rules
           / "BAD_STATE"     -- message illegal in this state
end_reason ::= "SURROUND"   -- queen surrounded
             / "FORFEIT"    -- voluntary forfeit, both players present
             / "DISCONNECT" -- opponent left / reconnect grace expired
result ::= "ONGOING" -- game still running
         / "WHITE"   -- white wins
         / "BLACK"   -- black wins
lobby_state ::= "WAITING"       -- host waiting for guest
              / "QUEUED"        -- queued, must carry `queue_pos`
              / "PROMOTED"      -- promoted queue -> active seat
              / "REMATCH_WAIT"  -- REMATCH vote recorded, wait opp.
opponent_state ::= "AWAY"       -- opponent disconnected or idle
                 / "BACK"       -- opponent reconnected

-- create/join lobby
login ::= SEQUENCE {
    "LOGIN",
    sep,
    nick,
    sep,
    lobby
}
-- resume a session whose TCP connection was lost
reconnect ::= SEQUENCE {
    "RECONNECT",
    sep,
    nick,
    sep,
    lobby
}
-- place at (p,q)
place ::= SEQUENCE {
    "PLACE",
    sep,
    pos,
    sep,
    piece
}
-- move (fp,fq)->(tp,tq); piece disambiguates stacks
move ::= SEQUENCE {
    "MOVE",
    sep,
    pos,
    sep,
    pos,
    sep,
    piece
}
rematch ::= "REMATCH"  -- vote play-again
leave ::= "LEAVE"      -- leave lobby / cancel wait
forfeit ::= "FORFEIT"  -- voluntary in-game forfeit
list_req ::= "LIST"    -- lobby-listing request

ack ::= "ACK"   -- generic accept
ping ::= "PING" -- server heartbeat; client must answer with ACK
-- reject, sender only
reject ::= SEQUENCE {
    "REJECT",
    sep,
    rej_code
}
-- game start: your color + opp nick
start ::= SEQUENCE {
    "START",
    sep,
    color,
    sep,
    nick
}
-- game end, expect REMATCH/LEAVE
over ::= SEQUENCE {
    "OVER",
    sep,
    color,
    sep,
    end_reason
}
-- full game state sent after RECONNECT; stacks are bottom-to-top
resume ::= SEQUENCE {
    "RESUME",
    sep,
    color,              -- reconnecting player's colour
    sep,
    nick,               -- opponent
    sep,
    color,              -- player to move
    sep,
    result,
    sep,
    uint,               -- turns taken by white
    sep,
    uint,               -- turns taken by black
    sep,
    count,              -- number of stacks
    ( sep, pos, sep, count, ( sep, piece, sep, color )* )*
}
-- status: QUEUED must carry a position; other states must not.
lobby_status ::= SEQUENCE {
    "LOBBY",
    sep,
    (
        "QUEUED", sep, queue_pos
      / "WAITING"
      / "PROMOTED"
      / "REMATCH_WAIT"
    )
}
-- opponent availability during an active game
opponent ::= SEQUENCE {
    "OPPONENT",
    sep,
    opponent_state
}
-- entries: lobby-name + nplayers each;
-- outer count = number of entries;
list_resp ::= SEQUENCE {
    "LOBBIES",
    sep,
    count,
    ( sep, lobby_entry ) *
}

command ::= alternative {
  login, reconnect, place, move, rematch, leave, forfeit, list_req,
  ack, ping, reject, start, over, resume, lobby_status, opponent, list_resp
}

message ::= SEQUENCE { magic, command, "\n" }
```

`MAX_MESSAGE_SIZE` is 16384 bytes (16 KiB). The limit applies to one complete
message frame, excluding the trailing newline. A longer frame is rejected as a
bad frame. A message of exactly the limit is accepted.

## Game flow

- A valid `PLACE` or `MOVE` is answered with `ACK` to the sender and relayed
  to the opponent as an echo.
- Messages with no other reply are answered with `ACK` (e.g. `LEAVE`). Login
  replies (`LOBBY`, `START`) are not acked. `REJECT` is sent only to the
  offending client.
- `START` is sent to each player with their own colour and the opponent's
  nick; White always moves first.
- The server sends `PING` after 30 seconds without receiving a message from a
  client.
- `START`, `RESUME`, relayed moves, `OVER`, and `PING` must be answered with
  `ACK` within 5 seconds. When the deadline is missed, the server marks the
  client AFK and closes the connection. The session stays available for
  `RECONNECT` during the 30-second grace period; if it expires, the player
  leaves or forfeits as usual.
- `OVER` carries the winning colour and the end reason. `SURROUND` is a queen
  surround. `FORFEIT` is a voluntary forfeit with both players present.
  `DISCONNECT` means the opponent left or their reconnect grace expired.
- A voluntary `FORFEIT` is valid only in an active game. Both players stay in
  the lobby and receive `OVER FORFEIT`; both may vote `REMATCH`.
- Joining a full or in-progress lobby queues the player. Each queued player
  receives `LOBBY QUEUED` with a 1-based position; positions are variable-width
  and bounded only by the number of connected players. When a seat opens, the
  first queued player receives `LOBBY PROMOTED` followed by `START`; the other
  queued players receive updated `LOBBY QUEUED` positions. Leaving or
  expiring out of the queue also renumbers the players behind.
- When an opponent disconnects for good or leaves an active game, the survivor
  receives `OVER DISCONNECT` and stays on the end-game screen. A survivor's
  `REMATCH` moves them to the waiting state and reopens the lobby, promoting
  the first queued player if there is one.
- A session is identified by its nick, not by the TCP connection. When the
  connection closes, the server keeps the session for 30 seconds. Sending
  `RECONNECT` with the same nick and lobby within that window resumes the
  session and replies with `LOBBY` (still waiting) or `RESUME` (game started).
  After the grace period the player leaves or forfeits as usual.
- While an active game is being held for a disconnected player, the opponent
  receives `OPPONENT AWAY`. If the player reconnects within the grace period,
  the opponent receives `OPPONENT BACK` before the game continues. These
  notifications require no ACK.
- A reconnecting client must answer `RESUME` with `ACK`, like `START`.
- `LIST` may be sent before or after `LOGIN`, while waiting, queued, in game,
  and after a game ends. The reply is always `LOBBIES`.

## Session state machine

```mermaid
stateDiagram-v2
    CONNECTED: Connected
    IN_LOBBY: In lobby
    LOBBY_WAITING: Waiting for opponent
    LOBBY_QUEUED: Lobby queued
    IN_GAME: In game
    GAME_OVER: Game over

    [*] --> CONNECTED : TCP connect
    CONNECTED --> CONNECTED : LIST / LOBBIES
    CONNECTED --> IN_LOBBY : LOGIN
    IN_LOBBY --> CONNECTED : LEAVE
    IN_LOBBY --> LOBBY_WAITING : creates lobby
    IN_LOBBY --> IN_GAME : joins open lobby
    IN_LOBBY --> LOBBY_QUEUED : joins full lobby

    LOBBY_WAITING --> IN_GAME : opponent joins
    LOBBY_QUEUED --> IN_GAME : seat opens
    LOBBY_WAITING --> CONNECTED : LEAVE
    LOBBY_QUEUED --> CONNECTED : LEAVE

    IN_GAME --> GAME_OVER : SURROUND
    IN_GAME --> GAME_OVER : FORFEIT
    IN_GAME --> GAME_OVER : DISCONNECT
    IN_GAME --> CONNECTED : LEAVE

    GAME_OVER --> IN_GAME : both REMATCH
    GAME_OVER --> LOBBY_WAITING : leave / forced rematch
    GAME_OVER --> CONNECTED : LEAVE as last player

    note right of GAME_OVER
      Manual FORFEIT keeps both players so both can rematch in this lobby.
      DISCONNECT leaves only the survivor; REMATCH moves the survivor to
      LOBBY_WAITING and promotes the first queued player, if any.
    end note
```

TCP disconnect keeps the session alive for 30 seconds. `RECONNECT` from any
state reattaches the new connection; expiry behaves like `LEAVE`.
