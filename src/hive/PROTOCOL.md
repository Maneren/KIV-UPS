# Hive Protocol

```lpeg
digit     ::= [0-9]
alpha_num ::= [A-Za-z0-9_-]
sep       ::= " "

magic     ::= "HIVE" sep

nick_len  ::= digit digit -- 01-16
lobby_len ::= digit digit -- 01-32
count     ::= digit digit -- 00-99
uint      ::= digit+      -- variable-width unsigned, e.g. turn counts
nick      ::= SEQUENCE { nick_len, alpha_num* }
lobby     ::= SEQUENCE { lobby_len, alpha_num* }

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
rej_code ::= "BAD_SYNTAX"    -- malformed message (bad name lens,
           / "BAD_NAME"      -- bad nick/lobby charset or len,
           / "NOT_YOUR_TURN" -- not your turn,
           / "ILLEGAL_MOVE"  -- illegal place/move per rules,
           / "BAD_STATE"     -- message illegal in this state
end_reason ::= "SURROUND" -- queen surrounded
             / "FORFEIT"  -- opponent left / disconnected
result ::= "ONGOING" -- game still running
         / "WHITE"   -- white wins
         / "BLACK"   -- black wins
         / "DRAW"
lobby_state ::= "WAITING"       -- host waiting for guest
              / "QUEUED"        -- queued, `count` = 1-based pos
              / "PROMOTED"      -- promoted queue -> active seat
              / "REMATCH_WAIT"  -- REMATCH vote recorded, wait opp.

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
list_req ::= "LIST"    -- lobby-listing request

ack ::= "ACK" -- generic accept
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
-- status (`count` only with QUEUED)
lobby_status ::= SEQUENCE {
    "LOBBY",
    sep,
    lobby_state,
    [sep, count]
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
  login, reconnect, place, move, rematch, leave, list_req,
  ack, reject, start, over, resume, lobby_status, list_resp
}

message ::= SEQUENCE { magic, command, "\n" }
```

## Game flow

- A valid `PLACE` or `MOVE` is answered with `ACK` to the sender and relayed
  to the opponent as an echo.
- Messages with no other reply are answered with `ACK` (e.g. `LEAVE`). Login
  replies (`LOBBY`, `START`) are not acked. `REJECT` is sent only to the
  offending client.
- `START` is sent to each player with their own colour and the opponent's
  nick; White always moves first.
- Each `START`, relayed move and `OVER` must be answered with `ACK` within 10
  seconds. A client that misses the deadline is marked AFK until it sends an
  `ACK`.
- `OVER` carries the winning colour and the end reason.
- A session is identified by its nick, not by the TCP connection. When the
  connection closes, the server keeps the session for 30 seconds. Sending
  `RECONNECT` with the same nick and lobby within that window resumes the
  session and replies with `LOBBY` (still waiting) or `RESUME` (game started).
  After the grace period the player leaves or forfeits as usual.
- A reconnecting client must answer `RESUME` with `ACK`, like `START`.

## Session state machine

```mermaid
stateDiagram-v2
    CONNECTED: Connected
    IN_LOBBY: In lobby
    LOBBY_WAITING: Waiting in lobby
    LOBBY_QUEUED: Lobby queued
    IN_GAME: In game
    IN_GAME_PLAYER: Player 1's turn
    IN_GAME_OPPONENT: PLayer 2's turn
    GAME_OVER: Game over

    [*] --> CONNECTED : TCP connect

    CONNECTED --> CONNECTED : LOBBIES

    CONNECTED --> IN_LOBBY : LOGIN
    IN_LOBBY --> CONNECTED : LEAVE

    state JOIN_LOBBY <<fork>>
    state START_GAME <<join>>

    state IN_LOBBY {
        [*] --> JOIN_LOBBY

        JOIN_LOBBY --> LOBBY_WAITING : creates lobby
        JOIN_LOBBY --> START_GAME : joins open lobby
        JOIN_LOBBY --> LOBBY_QUEUED : joins full lobby

        LOBBY_WAITING --> START_GAME : opponent LOGIN
        LOBBY_QUEUED --> START_GAME : seat opens

        START_GAME --> [*]
    }

    IN_LOBBY --> IN_GAME : START

    state IN_GAME {
        [*] --> IN_GAME_PLAYER
        IN_GAME_OPPONENT --> IN_GAME_PLAYER : play turn
        IN_GAME_PLAYER --> IN_GAME_OPPONENT : play turn
    }

    IN_GAME --> GAME_OVER : game ended
    IN_GAME --> CONNECTED : LEAVE

    GAME_OVER --> CONNECTED : LEAVE
    GAME_OVER --> IN_GAME : rematch

    note right of CONNECTED
      TCP disconnect keeps the session alive for 30 seconds. RECONNECT from
      any state reattaches the new connection; expiry behaves like LEAVE.
    end note
```
