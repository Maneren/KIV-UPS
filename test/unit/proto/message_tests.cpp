#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <optional>
#include <proto/message.hpp>
#include <string>
#include <utils/serde.hpp>

namespace {

void expect_round_trip(const proto::Message &msg) {
  const auto frame = serde::serialize(msg);
  const auto decoded = serde::deserialize<proto::Message>(frame);
  ASSERT_TRUE(decoded.has_value()) << frame;
  EXPECT_EQ(*decoded, msg);
}

void expect_invalid(std::string_view frame) {
  EXPECT_FALSE(serde::deserialize<proto::Message>(frame).has_value()) << frame;
}

template <typename T> void expect_value_round_trip(const T &value) {
  const auto wire = serde::serialize(value);
  const auto decoded = serde::deserialize_full<T>(std::string_view{wire});
  ASSERT_TRUE(decoded.has_value()) << wire;
  EXPECT_EQ(*decoded, value);
}

} // namespace

TEST(ProtoTest, LoginWireFormat) {
  const proto::Message msg{
    proto::Login{.nick = "alice huang", .lobby = "my-lobby"}
  };
  EXPECT_EQ(serde::serialize(msg), "HIVE LOGIN 11alice huang 08my-lobby\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, ReconnectWireFormat) {
  const proto::Message msg{
    proto::Reconnect{.nick = "alice_huang", .lobby = "my-lobby"}
  };
  EXPECT_EQ(serde::serialize(msg), "HIVE RECONNECT 11alice_huang 08my-lobby\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, PlaceWireFormat) {
  const proto::Message msg{
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  };
  EXPECT_EQ(serde::serialize(msg), "HIVE PLACE 0 0 Q\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, MoveWireFormat) {
  const proto::Message msg{proto::Move{
    .from = {.p = 0, .q = 1},
    .to = {.p = 1, .q = 0},
    .piece = hive::PieceKind::Grasshopper,
  }};
  EXPECT_EQ(serde::serialize(msg), "HIVE MOVE 0 1 1 0 G\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, GameStartWireFormat) {
  const proto::Message msg{
    proto::GameStart{.color = hive::Player::White, .opponent = "bob"}
  };
  EXPECT_EQ(serde::serialize(msg), "HIVE START W 03bob\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, GameOverWireFormat) {
  const proto::Message msg{proto::GameOver{
    .winner = hive::Player::White,
    .reason = proto::EndReason::Surround,
  }};
  EXPECT_EQ(serde::serialize(msg), "HIVE OVER W SURROUND\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, ResumeWireFormat) {
  const proto::Message msg{proto::Resume{
    .color = hive::Player::White,
    .opponent = "bob",
    .current = hive::Player::Black,
    .result = hive::GameResult::Ongoing,
    .white_turns = 1,
    .black_turns = 0,
    .stacks = {
      proto::Stack{
        .pos = {.p = 0, .q = 0},
        .pieces = {
          hive::Piece{
            .kind = hive::PieceKind::Queen,
            .owner = hive::Player::White,
          },
        },
      },
    },
  }};
  EXPECT_EQ(
    serde::serialize(msg), "HIVE RESUME W 03bob B ONGOING 1 0 1 0 0 1 Q W\n"
  );
  expect_round_trip(msg);
}

TEST(ProtoTest, ResumeEmptyBoardWireFormat) {
  const proto::Message msg{proto::Resume{
    .color = hive::Player::Black,
    .opponent = "alice",
    .current = hive::Player::White,
    .result = hive::GameResult::WhiteWins,
    .white_turns = 12,
    .black_turns = 11,
    .stacks = {},
  }};
  EXPECT_EQ(serde::serialize(msg), "HIVE RESUME B 05alice W WHITE 12 11 0\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, RejectWireFormat) {
  const proto::Message msg{
    proto::Reject{.code = proto::RejectCode::NotYourTurn}
  };
  EXPECT_EQ(serde::serialize(msg), "HIVE REJECT NOT_YOUR_TURN\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, LobbyQueuedWireFormat) {
  const proto::Message msg{
    proto::LobbyStatus{.state = proto::LobbyState::Queued, .position = 1}
  };
  EXPECT_EQ(serde::serialize(msg), "HIVE LOBBY QUEUED 1\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, LobbyWaitingWireFormat) {
  const proto::Message msg{
    proto::LobbyStatus{.state = proto::LobbyState::Waiting, .position = 0}
  };
  EXPECT_EQ(serde::serialize(msg), "HIVE LOBBY WAITING 0\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, OpponentStatusWireFormat) {
  const proto::Message away{
    proto::OpponentStatus{.state = proto::OpponentState::Away}
  };
  EXPECT_EQ(serde::serialize(away), "HIVE OPPONENT AWAY\n");
  expect_round_trip(away);

  const proto::Message back{
    proto::OpponentStatus{.state = proto::OpponentState::Back}
  };
  EXPECT_EQ(serde::serialize(back), "HIVE OPPONENT BACK\n");
  expect_round_trip(back);
}

TEST(ProtoTest, LobbyListWireFormat) {
  const proto::Message msg{proto::LobbyList{
    .entries = {proto::LobbyEntry{.name = "my-lobby", .occupants = 3}},
  }};
  EXPECT_EQ(serde::serialize(msg), "HIVE LOBBIES 1 08my-lobby 3\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, LobbyListEmptyWireFormat) {
  const proto::Message msg{proto::LobbyList{.entries = {}}};
  EXPECT_EQ(serde::serialize(msg), "HIVE LOBBIES 0\n");
  expect_round_trip(msg);
}

TEST(ProtoTest, BareCommandsRoundTrip) {
  expect_round_trip(proto::RematchVote{});
  expect_round_trip(proto::Leave{});
  expect_round_trip(proto::ListLobbies{});
  expect_round_trip(proto::Ack{});
  EXPECT_EQ(serde::serialize(proto::Message{proto::Ack{}}), "HIVE ACK\n");
  expect_round_trip(proto::Ping{});
  EXPECT_EQ(serde::serialize(proto::Message{proto::Ping{}}), "HIVE PING\n");
}

TEST(ProtoTest, AllRejectCodesRoundTrip) {
  for (const auto code : {
         proto::RejectCode::BadSyntax,
         proto::RejectCode::NotYourTurn,
         proto::RejectCode::IllegalMove,
         proto::RejectCode::BadState,
       }) {
    expect_round_trip(proto::Reject{.code = code});
  }
}

TEST(ProtoTest, ForfeitRoundTrip) {
  expect_round_trip(proto::Forfeit{});
  EXPECT_EQ(
    serde::serialize(proto::Message{proto::Forfeit{}}), "HIVE FORFEIT\n"
  );
  EXPECT_FALSE(proto::requires_ack(proto::Forfeit{}));
}

TEST(ProtoTest, DisconnectEndReasonRoundTrip) {
  expect_round_trip(
    proto::GameOver{
      .winner = hive::Player::White,
      .reason = proto::EndReason::Disconnect,
    }
  );
  EXPECT_EQ(
    serde::serialize(
      proto::Message{proto::GameOver{
        .winner = hive::Player::White,
        .reason = proto::EndReason::Disconnect,
      }}
    ),
    "HIVE OVER W DISCONNECT\n"
  );
}

TEST(ProtoTest, AllLobbyStatesRoundTrip) {
  expect_round_trip(
    proto::LobbyStatus{
      .state = proto::LobbyState::Waiting,
      .position = 0,
    }
  );
  expect_round_trip(
    proto::LobbyStatus{
      .state = proto::LobbyState::Queued,
      .position = 12345,
    }
  );
  expect_round_trip(
    proto::LobbyStatus{
      .state = proto::LobbyState::Promoted,
      .position = 0,
    }
  );
  expect_round_trip(
    proto::LobbyStatus{
      .state = proto::LobbyState::RematchWait,
      .position = 0,
    }
  );
}

TEST(ProtoTest, LobbyListCountsAreVariableWidth) {
  proto::LobbyList list;
  for (std::size_t i = 0; i < 100; ++i) {
    list.entries.push_back(
      proto::LobbyEntry{
        .name = "lobby" + std::to_string(i),
        .occupants = 100 + i,
      }
    );
  }

  const auto frame = serde::serialize(proto::Message{list});
  EXPECT_NE(frame.find("HIVE LOBBIES 100 "), std::string::npos);
  expect_round_trip(list);
}

TEST(ProtoTest, NegativeCoordinatesRoundTrip) {
  expect_round_trip(
    proto::Place{
      .pos = {.p = INT32_MIN, .q = INT32_MAX},
      .piece = hive::PieceKind::Ant,
    }
  );
}

TEST(ProtoTest, InvalidFramesRejected) {
  expect_invalid("");
  expect_invalid("HIVE");
  expect_invalid("HIVE ");
  expect_invalid("HIVE \n");
  expect_invalid("HIVX0004 ACK\n");
  expect_invalid("hive0004 ACK\n");
  expect_invalid("HIVE00X4 ACK\n");
  expect_invalid("HIVE PLACE 0 0 Q \n");
  expect_invalid("HIVE PLACE  0 0 Q\n");
  expect_invalid("HIVE XXXX\n");
  expect_invalid("HIVE ACK \n");
  // Every message frame ends with exactly one newline.
  expect_invalid("HIVE ACK");
  expect_invalid("HIVE ACK\n\n");
  expect_invalid("HIVE REMATCHX\n");
  expect_invalid("HIVE PLACE 0 0 X\n");
  expect_invalid("HIVE PLACE 0 0 q\n");
  expect_invalid("HIVE MOVE 0 1 1 0 G \n");
  expect_invalid("HIVE START X 03bob\n");
  expect_invalid("HIVE OVER W DRAW\n");
  expect_invalid("HIVE OVER W ABRT\n");
  expect_invalid("HIVE LOBBY WAITING\n");
  expect_invalid("HIVE LOBBY WAITING 1\n");
  expect_invalid("HIVE LOBBY QUEUED\n");
  expect_invalid("HIVE LOBBY QUEUED 0\n");
  expect_invalid("HIVE LOBBY QUEUED 00\n");
  expect_invalid("HIVE LOBBY PROMOTED\n");
  expect_invalid("HIVE LOBBY PROMOTED 01\n");
  expect_invalid("HIVE OPPONENT\n");
  expect_invalid("HIVE OPPONENT MAYBE\n");
  expect_invalid("HIVE OPPONENT AWAY EXTRA\n");
  expect_invalid("HIVE REJECT XXXX\n");
  expect_invalid("HIVE REJECT BADV\n");
  expect_invalid("HIVE LIST 01\n");
  expect_invalid("HIVE LIST 00 X\n");
  expect_invalid("HIVE LOBBIES\n");
  expect_invalid("HIVE LOBBIES 01\n");
  // Magic is part of deserialization, not framing.
  expect_invalid("GARBAGE\n");
  expect_invalid("HIVEACK\n");
  expect_invalid("\n");
  expect_invalid("HIVE ACK\r\n");
}

TEST(ProtoTest, InvalidNestedSeparatorsRejected) {
  expect_invalid("HIVE START  W 03bob\n");
  expect_invalid("HIVE LOBBIES 1  08my-lobby 3\n");
  expect_invalid("HIVE LOBBIES 1 08my-lobby  3\n");
  expect_invalid("HIVE PLACE 0  0 Q\n");
  expect_invalid("HIVE RESUME W 03bob B ONGOING 0 0 1 0 0 1 Q  W\n");
  expect_invalid("HIVE LOGIN 11alice huang  08my-lobby\n");
}

TEST(ProtoTest, DirectValueWireFormat) {
  const auto check = [](const auto &value, std::string_view wire) {
    EXPECT_EQ(serde::serialize(value), wire);
    expect_value_round_trip(value);
  };

  check(hive::TilePointer{.p = 0, .q = 1}, "0 1");
  check(
    hive::Piece{.kind = hive::PieceKind::Queen, .owner = hive::Player::White},
    "Q W"
  );
  check(
    proto::Login{.nick = "alice huang", .lobby = "my-lobby"},
    "LOGIN 11alice huang 08my-lobby"
  );
  check(
    proto::Reconnect{.nick = "alice huang", .lobby = "my-lobby"},
    "RECONNECT 11alice huang 08my-lobby"
  );
  check(
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen},
    "PLACE 0 0 Q"
  );
  check(
    proto::Move{
      .from = {.p = 0, .q = 1},
      .to = {.p = 1, .q = 0},
      .piece = hive::PieceKind::Grasshopper,
    },
    "MOVE 0 1 1 0 G"
  );
  check(
    proto::Reject{.code = proto::RejectCode::NotYourTurn},
    "REJECT NOT_YOUR_TURN"
  );
  check(
    proto::GameStart{.color = hive::Player::White, .opponent = "bob"},
    "START W 03bob"
  );
  check(
    proto::GameOver{
      .winner = hive::Player::White, .reason = proto::EndReason::Surround
    },
    "OVER W SURROUND"
  );
  check(
    proto::Stack{
      .pos = {.p = 0, .q = 0},
      .pieces = {hive::Piece{
        .kind = hive::PieceKind::Queen, .owner = hive::Player::White
      }},
    },
    "0 0 1 Q W"
  );
  check(
    proto::Resume{
      .color = hive::Player::White,
      .opponent = "bob",
      .current = hive::Player::Black,
      .result = hive::GameResult::Ongoing,
      .white_turns = 1,
      .black_turns = 0,
      .stacks = {},
    },
    "RESUME W 03bob B ONGOING 1 0 0"
  );
  check(
    proto::LobbyStatus{.state = proto::LobbyState::Waiting, .position = 0},
    "LOBBY WAITING 0"
  );
  check(
    proto::LobbyStatus{.state = proto::LobbyState::Queued, .position = 2},
    "LOBBY QUEUED 2"
  );
  check(
    proto::OpponentStatus{.state = proto::OpponentState::Away}, "OPPONENT AWAY"
  );
  check(proto::LobbyEntry{.name = "my-lobby", .occupants = 3}, "08my-lobby 3");
  check(
    proto::LobbyList{
      .entries = {proto::LobbyEntry{.name = "my-lobby", .occupants = 3}},
    },
    "LOBBIES 1 08my-lobby 3"
  );
  check(proto::RematchVote{}, "REMATCH");
  check(proto::Leave{}, "LEAVE");
  check(proto::ListLobbies{}, "LIST");
  check(proto::Forfeit{}, "FORFEIT");
  check(proto::Ack{}, "ACK");
  check(proto::Ping{}, "PING");
}

TEST(ProtoTest, DirectValueRejectsTrailingGarbage) {
  EXPECT_FALSE(
    serde::deserialize_full<proto::Login>(
      std::string_view{"LOGIN 11alice huang 08my-lobby extra"}
    )
      .has_value()
  );
  EXPECT_FALSE(
    serde::deserialize_full<proto::Stack>(std::string_view{"0 0 0 extra"})
      .has_value()
  );
  EXPECT_FALSE(
    serde::deserialize_full<proto::Ack>(std::string_view{"ACK extra"})
      .has_value()
  );
}

TEST(ProtoTest, InvalidCoordinatesRejected) {
  expect_invalid("HIVE PLACE 9999999999 0 Q\n");
  expect_invalid("HIVE PLACE -9999999999 0 Q\n");
  expect_invalid("HIVE PLACE +1 0 Q\n");
  expect_invalid("HIVE PLACE  0 Q\n");
  expect_invalid("HIVE PLACE 1x 0 Q\n");
  expect_invalid("HIVE PLACE - 0 Q\n");
}

TEST(ProtoTest, ValidNamesRoundTrip) {
  // Interior spaces and punctuation are allowed.
  expect_round_trip(proto::Login{.nick = "alice huang", .lobby = "my lobby!"});
  expect_round_trip(proto::Login{.nick = "a.b-c_d", .lobby = "lobby~42"});
  // Minimum and maximum lengths.
  expect_round_trip(proto::Login{.nick = "abc", .lobby = "xyz"});
  expect_round_trip(
    proto::Login{
      .nick = "abcdefghijklmnopqrstuvwxyz123456",
      .lobby = "abcdefghijklmnopqrstuvwxyz123456",
    }
  );
}

TEST(ProtoTest, InvalidNamesRejected) {
  expect_invalid("HIVE LOGIN 00 08my-lobby\n");
  expect_invalid("HIVE LOGIN 05alice 00\n");
  // Nick can't start/end with a space.
  expect_invalid("HIVE START W 04bob \n");
  expect_invalid("HIVE START W 04 bob\n");
  // Length prefix must match limits from docs/documentation.md#protocol.
  expect_invalid("HIVE LOGIN 01a 01l\n");
  expect_invalid("HIVE LOGIN 02ab 03abc\n");
  expect_invalid("HIVE LOGIN 33abcdefghijklmnopqrstuvwxyz1234567 03abc\n");
  expect_invalid("HIVE LOGIN 05alice 33abcdefghijklmnopqrstuvwxyz1234567\n");
  // Control characters and DEL are rejected.
  expect_invalid("HIVE LOGIN 05al\tce 08my-lobby\n");
  expect_invalid(
    "HIVE LOGIN 05al\x7f"
    "ce 08my-lobby\n"
  );
  // Non-ASCII bytes are rejected.
  expect_invalid(
    "HIVE LOGIN 05al\x80"
    "ce 08my-lobby\n"
  );
}

TEST(ProtoTest, InvalidWireRoundTrip) {
  // Serializing out-of-range values still produces wire the peer rejects.
  const proto::Message bad_nick{
    proto::Login{.nick = "this-nick-is-way-too-long-for-wire", .lobby = "l"}
  };
  EXPECT_FALSE(
    serde::deserialize<proto::Message>(serde::serialize(bad_nick)).has_value()
  );
}

namespace {

// Two-digit turn count; one byte wider than a single digit.
constexpr std::size_t TWO_DIGIT_TURN = 10;

proto::Resume resume_with_stacks(std::size_t stack_count) {
  proto::Resume msg{
    .color = hive::Player::White,
    .opponent = "bob",
    .current = hive::Player::White,
    .result = hive::GameResult::Ongoing,
    .white_turns = 0,
    .black_turns = 0,
    .stacks = {},
  };
  msg.stacks.reserve(stack_count);
  for (std::size_t i = 0; i < stack_count; ++i) {
    msg.stacks.push_back(proto::Stack{.pos = {.p = 0, .q = 0}, .pieces = {}});
  }
  return msg;
}

std::size_t frame_size(const proto::Message &msg) {
  // Exclude the trailing newline.
  return serde::serialize(msg).size() - 1;
}

// Build a valid Resume whose frame is exactly MAX_MESSAGE_SIZE bytes.
std::optional<proto::Resume> resume_at_limit() {
  constexpr std::size_t MAX_STACKS = proto::MAX_MESSAGE_SIZE / 4;
  for (std::size_t count = 1; count <= MAX_STACKS; ++count) {
    auto msg = resume_with_stacks(count);
    const auto size = frame_size(proto::Message{msg});
    if (size > proto::MAX_MESSAGE_SIZE) {
      continue;
    }
    const auto diff = proto::MAX_MESSAGE_SIZE - size;
    if (diff % 4 != 0) {
      continue;
    }
    const auto pieces = diff / 4;
    for (std::size_t i = 0; i < pieces; ++i) {
      msg.stacks[i % count].pieces.push_back(
        hive::Piece{
          .kind = hive::PieceKind::Queen,
          .owner = hive::Player::White,
        }
      );
    }
    if (frame_size(proto::Message{msg}) == proto::MAX_MESSAGE_SIZE) {
      return msg;
    }
  }
  return std::nullopt;
}

} // namespace

TEST(ProtoTest, MessageSizeLimitBoundary) {
  const auto exact = resume_at_limit();
  ASSERT_TRUE(exact.has_value());

  auto frame = serde::serialize(proto::Message{*exact});
  EXPECT_EQ(frame.size() - 1, proto::MAX_MESSAGE_SIZE);
  EXPECT_TRUE(serde::deserialize<proto::Message>(frame).has_value());

  // Turn counts are variable width, so `10` adds exactly one byte.
  auto over = *exact;
  over.white_turns = TWO_DIGIT_TURN;
  frame = serde::serialize(proto::Message{over});
  EXPECT_EQ(frame.size() - 1, proto::MAX_MESSAGE_SIZE + 1);
  EXPECT_FALSE(serde::deserialize<proto::Message>(frame).has_value());
}

TEST(ProtoTest, ResumeCountsAreVariableWidth) {
  auto msg = resume_with_stacks(100);
  for (auto &stack : msg.stacks) {
    stack.pieces.push_back(
      hive::Piece{.kind = hive::PieceKind::Queen, .owner = hive::Player::White}
    );
  }
  for (std::size_t i = 1; i < 100; ++i) {
    msg.stacks.front().pieces.push_back(
      hive::Piece{.kind = hive::PieceKind::Ant, .owner = hive::Player::Black}
    );
  }

  const auto frame = serde::serialize(proto::Message{msg});
  EXPECT_NE(frame.find(" 100 0 0 100 "), std::string::npos);
  expect_round_trip(msg);
}

TEST(ProtoTest, RequiresAckClassifiesMessages) {
  EXPECT_TRUE(proto::requires_ack(proto::Ping{}));
  EXPECT_TRUE(proto::requires_ack(proto::Place{}));
  EXPECT_TRUE(proto::requires_ack(proto::Move{}));
  EXPECT_TRUE(proto::requires_ack(proto::Resume{}));
  EXPECT_TRUE(proto::requires_ack(proto::GameOver{}));
  EXPECT_TRUE(
    proto::requires_ack(
      proto::GameStart{.color = hive::Player::White, .opponent = "bob"}
    )
  );

  EXPECT_FALSE(proto::requires_ack(proto::Ack{}));
  EXPECT_FALSE(proto::requires_ack(proto::Reject{}));
  EXPECT_FALSE(proto::requires_ack(proto::LobbyList{}));
}
