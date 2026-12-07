"""Tests for Hive value objects and the wire protocol."""

import socket

import pytest
from hive_client.domain import (
    GameResult,
    Piece,
    PieceKind,
    Player,
    TilePointer,
)
from hive_client.domain import (
    Move as DomainMove,
)
from hive_client.wire.codec import (
    parse_command,
    serialize,
    to_domain_move,
    to_wire_command,
)
from hive_client.wire.messages import (
    Ack,
    Forfeit,
    Leave,
    ListRequest,
    Login,
    MoveCommand,
    Over,
    PlaceCommand,
    Reconnect,
    Reject,
    Rematch,
    Resume,
    Stack,
    Start,
)
from hive_client.wire.transport import HiveClient


def test_parse_login() -> None:
    cmd = parse_command(["LOGIN", "05Alice", "05lobby"])
    assert isinstance(cmd, Login)
    assert cmd.nick == "Alice"
    assert cmd.lobby == "lobby"


def test_parse_place() -> None:
    cmd = parse_command(["PLACE", "1", "-2", "Q"])
    assert isinstance(cmd, PlaceCommand)
    assert cmd.p == 1
    assert cmd.q == -2
    assert cmd.piece == PieceKind.Queen


def test_parse_move() -> None:
    cmd = parse_command(["MOVE", "0", "0", "1", "0", "Q"])

    assert isinstance(cmd, MoveCommand)
    assert cmd.from_p == 0
    assert cmd.from_q == 0
    assert cmd.to_p == 1
    assert cmd.to_q == 0
    assert cmd.piece == PieceKind.Queen


def test_parse_reject() -> None:
    cmd = parse_command(["REJECT", "BAD_SYNTAX"])
    assert isinstance(cmd, Reject)
    assert cmd.code == "BAD_SYNTAX"


def test_parse_start() -> None:
    cmd = parse_command(["START", "W", "03Bob"])
    assert isinstance(cmd, Start)
    assert cmd.color == "W"
    assert cmd.nick == "Bob"


def test_parse_over() -> None:
    cmd = parse_command(["OVER", "B", "SURROUND"])
    assert isinstance(cmd, Over)
    assert cmd.color == "B"
    assert cmd.reason == "SURROUND"


def test_serialize_place() -> None:
    wire = serialize(PlaceCommand(p=1, q=-2, piece=PieceKind.Queen))
    assert wire == "HIVE PLACE 1 -2 Q"


def test_serialize_login() -> None:
    wire = serialize(Login(nick="Alice", lobby="lobby"))
    assert wire == "HIVE LOGIN 05Alice 05lobby"


def test_parse_reconnect() -> None:
    cmd = parse_command(["RECONNECT", "05Alice", "05lobby"])
    assert cmd == Reconnect(nick="Alice", lobby="lobby")


def test_parse_resume() -> None:
    cmd = parse_command(
        [
            "RESUME",
            "W",
            "03bob",
            "B",
            "ONGOING",
            "1",
            "0",
            "01",
            "0",
            "0",
            "01",
            "Q",
            "W",
        ]
    )

    assert cmd == Resume(
        color=Player.White,
        opponent="bob",
        current=Player.Black,
        result=GameResult.ONGOING,
        white_turns=1,
        black_turns=0,
        stacks=(
            Stack(
                pos=TilePointer(0, 0),
                pieces=(Piece(PieceKind.Queen, Player.White),),
            ),
        ),
    )


def test_parse_resume_finished_with_empty_board() -> None:
    cmd = parse_command(["RESUME", "B", "05alice", "W", "WHITE", "12", "11", "00"])

    assert isinstance(cmd, Resume)
    assert cmd.result is GameResult.WHITE_WINS
    assert cmd.stacks == ()
    assert cmd.white_turns == 12
    assert cmd.black_turns == 11


def test_parse_resume_rejects_unknown_result() -> None:
    with pytest.raises(ValueError, match="unknown result"):
        parse_command(["RESUME", "W", "03bob", "B", "TIED", "0", "0", "00"])


def test_serialize_reconnect() -> None:
    wire = serialize(Reconnect(nick="Alice", lobby="lobby"))
    assert wire == "HIVE RECONNECT 05Alice 05lobby"


def test_serialize_rematch() -> None:
    wire = serialize(Rematch())
    assert wire == "HIVE REMATCH"


def test_roundtrip_place() -> None:
    original = PlaceCommand(p=3, q=-1, piece=PieceKind.Ant)
    wire = serialize(original)
    # Re-parse: the wire format for PLACE is "HIVE PLACE p q piece"
    cmd = parse_command(wire.split(" ")[1:])
    assert cmd == original


def test_tile_pointer_str() -> None:
    ptr = TilePointer(3, -1)
    assert str(ptr) == "(3, -1)"


def test_tile_pointer_hash() -> None:
    assert hash(TilePointer(1, 2)) == hash(TilePointer(1, 2))


def test_domain_and_wire_move_roundtrip() -> None:
    placement = DomainMove.place(TilePointer(1, -2), PieceKind.Queen)
    wire_place = to_wire_command(placement)

    assert wire_place == PlaceCommand(p=1, q=-2, piece=PieceKind.Queen)
    assert to_domain_move(wire_place) == placement

    movement = DomainMove.move(TilePointer(0, 0), TilePointer(2, -1), PieceKind.Ant)
    wire_move = to_wire_command(movement)

    assert wire_move == MoveCommand(
        from_p=0,
        from_q=0,
        to_p=2,
        to_q=-1,
        piece=PieceKind.Ant,
    )
    assert to_domain_move(wire_move) == movement


def _connected_client() -> tuple[HiveClient, socket.socket]:
    server, client_socket = socket.socketpair()
    client = HiveClient("127.0.0.1", 0)
    client._sock = client_socket
    return client, server


def test_poll_returns_empty_without_data() -> None:
    client, server = _connected_client()
    try:
        assert client.poll() == []
    finally:
        client.close()
        server.close()


def test_poll_reassembles_fragmented_frames() -> None:
    client, server = _connected_client()
    try:
        server.sendall(b"HIVE ACK")
        assert client.poll(timeout=0.1) == []

        server.sendall(b"\nHIVE LEAVE\n")
        assert client.poll(timeout=0.1) == [Ack(), Leave()]
    finally:
        client.close()
        server.close()


def test_poll_returns_coalesced_frames() -> None:
    client, server = _connected_client()
    try:
        server.sendall(b"HIVE ACK\nHIVE LEAVE\n")
        assert client.poll(timeout=0.1) == [Ack(), Leave()]
    finally:
        client.close()
        server.close()


def test_poll_rejects_bad_magic() -> None:
    client, server = _connected_client()
    try:
        server.sendall(b"BOGUS ACK\n")
        with pytest.raises(ValueError, match="bad magic"):
            client.poll(timeout=0.1)
    finally:
        client.close()
        server.close()


def test_poll_raises_on_closed_connection() -> None:
    client, server = _connected_client()
    server.close()
    try:
        with pytest.raises(ConnectionError, match="closed"):
            client.poll(timeout=0.1)
    finally:
        client.close()


def test_close_is_idempotent() -> None:
    client, server = _connected_client()

    client.close()
    client.close()
    server.close()

    with pytest.raises(RuntimeError, match="not connected"):
        client.poll()


# ---------------------------------------------------------------------------
# Property-based tests (hypothesis)
# ---------------------------------------------------------------------------

from hypothesis import given, settings
from hypothesis import strategies as st


@st.composite
def tile_pointer(draw: st.DrawFn) -> TilePointer:
    return TilePointer(draw(st.integers(-5, 5)), draw(st.integers(-5, 5)))


@given(tile_pointer())
@settings(max_examples=200)
def test_prop_tile_pointer_hash_consistent(ptr: TilePointer) -> None:
    """Equal TilePointers have equal hashes."""
    other = TilePointer(ptr.p, ptr.q)
    assert hash(ptr) == hash(other)
    assert ptr == other


@given(st.sampled_from(["Q", "S", "B", "G", "A"]))
@settings(max_examples=100)
def test_prop_serialize_parse_roundtrip(piece_letter: str) -> None:
    """serialize(parse_command(tokens)) should reproduce the wire format."""
    cmd = parse_command(["PLACE", "3", "-1", piece_letter])
    assert isinstance(cmd, PlaceCommand)
    wire = serialize(cmd)
    # Re-parse the wire format.
    reparsed = parse_command(wire.split(" ")[1:])
    assert reparsed == cmd


@given(
    st.sampled_from(["LOGIN", "PLACE", "MOVE", "REMATCH", "FORFEIT", "LEAVE", "LIST"])
)
@settings(max_examples=100)
def test_prop_command_roundtrip(command: str) -> None:
    """Every serializable command round-trips through parse/serialize."""
    cmd_map = {
        "LOGIN": Login(nick="A", lobby="B"),
        "PLACE": PlaceCommand(p=1, q=2, piece=PieceKind.Queen),
        "MOVE": MoveCommand(from_p=0, from_q=0, to_p=1, to_q=0, piece=PieceKind.Queen),
        "REMATCH": Rematch(),
        "FORFEIT": Forfeit(),
        "LEAVE": Leave(),
        "LIST": ListRequest(),
    }
    cmd = cmd_map[command]
    wire = serialize(cmd)
    reparsed = parse_command(wire.split(" ")[1:])
    assert reparsed == cmd
