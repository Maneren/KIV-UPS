"""Headless tests for lobby-picker state and endpoint parsing."""

from hive_client.ui.lobby_picker import LobbyPicker


def test_picker_prefills_server_nick_and_lobby() -> None:
    picker = LobbyPicker("alice", address="example.test:9000", lobby="demo")

    assert picker.nick == "alice"
    assert picker.address == "example.test:9000"
    assert picker.endpoint == ("example.test", 9000)
    assert picker.chosen() == "demo"


def test_picker_exposes_invalid_endpoint_as_none() -> None:
    picker = LobbyPicker("alice", address="example.test")

    assert picker.endpoint is None
