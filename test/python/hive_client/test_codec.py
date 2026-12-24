"""Tests for the wire protocol codec."""

from pathlib import Path
from typing import cast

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
    MAX_MESSAGE_SIZE,
    decode_frames,
    parse_command,
    piece_kind_from_letter,
    serialize,
    to_domain_move,
    to_wire_command,
)
from hive_client.wire.messages import (
    Command,
    EndReason,
    Forfeit,
    Leave,
    ListRequest,
    Lobbies,
    LobbyState,
    LobbyStatus,
    Login,
    MoveCommand,
    OpponentState,
    OpponentStatus,
    Over,
    PlaceCommand,
    Reconnect,
    Reject,
    RejectCode,
    Rematch,
    Resume,
    Stack,
    Start,
)


def shared_frames(name: str) -> list[str]:
    """Load a protocol corpus shared with the C++ codec tests."""
    corpus = Path(__file__).parents[2] / "fixtures" / name
    return [
        line
        for line in corpus.read_text().splitlines()
        if line and not line.startswith("#")
    ]


@pytest.mark.parametrize("frame", shared_frames("wire_frames.txt"))
def test_shared_wire_corpus_roundtrip(frame: str) -> None:
    """The Python codec agrees with the shared wire-format corpus."""
    messages, tail = decode_frames(f"{frame}\n")
    assert tail == ""
    assert len(messages) == 1
    assert serialize(cast(Command, messages[0])) == frame


@pytest.mark.parametrize("frame", shared_frames("server_frames.txt"))
def test_shared_server_corpus_decodes(frame: str) -> None:
    """The Python codec accepts and round-trips every shared server frame."""
    messages, tail = decode_frames(f"{frame}\n")
    assert tail == ""
    assert len(messages) == 1
    assert serialize(cast(Command, messages[0])) == frame


@pytest.mark.parametrize("frame", shared_frames("malformed_frames.txt"))
def test_shared_malformed_corpus_is_rejected(frame: str) -> None:
    """The Python codec rejects every shared malformed frame."""
    with pytest.raises(ValueError):
        decode_frames(f"{frame}\n")


def test_parse_login() -> None:
    cmd = parse_command(["LOGIN", "05Alice", "05lobby"])
    assert isinstance(cmd, Login)
    assert cmd.nick == "Alice"
    assert cmd.lobby == "lobby"


def test_parse_login_with_interior_name_spaces() -> None:
    cmd = parse_command(["LOGIN", "11alice huang", "08my lobby"])
    assert cmd == Login(nick="alice huang", lobby="my lobby")


def test_piece_letter_is_case_sensitive() -> None:
    with pytest.raises(ValueError, match="unknown piece letter"):
        piece_kind_from_letter("q")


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
    assert cmd.code is RejectCode.BAD_SYNTAX


def test_parse_start() -> None:
    cmd = parse_command(["START", "W", "03Bob"])
    assert isinstance(cmd, Start)
    assert cmd.color is Player.White
    assert cmd.nick == "Bob"


def test_parse_over() -> None:
    cmd = parse_command(["OVER", "B", "SURROUND"])
    assert isinstance(cmd, Over)
    assert cmd.color is Player.Black
    assert cmd.reason is EndReason.SURROUND


def test_parse_lobby_status() -> None:
    waiting = parse_command(["LOBBY", "WAITING", "0"])
    assert waiting == LobbyStatus(state=LobbyState.WAITING, position=0)
    queued = parse_command(["LOBBY", "QUEUED", "3"])
    assert queued == LobbyStatus(state=LobbyState.QUEUED, position=3)


def test_parse_opponent_status() -> None:
    assert parse_command(["OPPONENT", "AWAY"]) == OpponentStatus(
        state=OpponentState.AWAY
    )


def test_parse_lobbies() -> None:
    assert parse_command(["LOBBIES", "2", "08my-lobby", "3", "08my lobby", "0"]) == (
        Lobbies(entries=[("my-lobby", 3), ("my lobby", 0)])
    )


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


@pytest.mark.parametrize(
    "command",
    [
        Login(nick="Alice", lobby="Lobby"),
        PlaceCommand(p=1, q=2, piece=PieceKind.Queen),
        MoveCommand(from_p=0, from_q=0, to_p=1, to_q=0, piece=PieceKind.Queen),
        Rematch(),
        Forfeit(),
        Leave(),
        ListRequest(),
    ],
    ids=lambda command: serialize(command).split(" ")[1],
)
def test_command_roundtrip(command: Command) -> None:
    """Every serializable command round-trips through serialize/parse."""
    wire = serialize(command)
    assert parse_command(wire.split(" ")[1:]) == command


@pytest.mark.parametrize(
    ("move", "wire"),
    [
        (
            DomainMove.place(TilePointer(1, -2), PieceKind.Queen),
            PlaceCommand(p=1, q=-2, piece=PieceKind.Queen),
        ),
        (
            DomainMove.move(TilePointer(0, 0), TilePointer(2, -1), PieceKind.Ant),
            MoveCommand(
                from_p=0,
                from_q=0,
                to_p=2,
                to_q=-1,
                piece=PieceKind.Ant,
            ),
        ),
    ],
    ids=["place", "move"],
)
def test_domain_and_wire_move_roundtrip(
    move: DomainMove,
    wire: PlaceCommand | MoveCommand,
) -> None:
    assert to_wire_command(move) == wire
    assert to_domain_move(wire) == move


@pytest.mark.parametrize("piece_letter", ["Q", "S", "B", "G", "A"])
def test_place_roundtrip_all_pieces(piece_letter: str) -> None:
    cmd = parse_command(["PLACE", "3", "-1", piece_letter])
    assert isinstance(cmd, PlaceCommand)
    assert parse_command(serialize(cmd).split(" ")[1:]) == cmd


def test_decode_frame_size_limit_boundary() -> None:
    """Frames are accepted at MAX_MESSAGE_SIZE and rejected one byte over."""
    stack_count = 2719
    first_stack = " 0 0 8" + " Q W" * 8
    other_stacks = " 0 0 0" * (stack_count - 1)
    frame = (
        f"HIVE RESUME W 03bob W ONGOING 0 0 {stack_count}{first_stack}{other_stacks}"
    )
    assert len(frame) == MAX_MESSAGE_SIZE

    messages, tail = decode_frames(f"{frame}\n")
    assert tail == ""
    assert isinstance(messages[0], Resume)
    assert len(messages[0].stacks) == stack_count

    oversized = frame.replace("ONGOING 0 0", "ONGOING 10 0", 1)
    assert len(oversized) == MAX_MESSAGE_SIZE + 1
    with pytest.raises(ValueError, match="frame too large"):
        decode_frames(f"{oversized}\n")
