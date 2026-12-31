#pragma once

#include <cstddef>
#include <cstdint>
#include <format>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <optional>
#include <proto/wire.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <utils/functional.hpp>
#include <utils/serde.hpp>
#include <variant>
#include <vector>

namespace proto {

enum class RejectCode : std::uint8_t {
  BadSyntax,
  NotYourTurn,
  IllegalMove,
  BadState,
};

enum class EndReason : std::uint8_t {
  Surround,
  Forfeit,
  Disconnect,
};

enum class LobbyState : std::uint8_t {
  Waiting,
  Queued,
  Promoted,
  RematchWait,
};

enum class OpponentState : std::uint8_t {
  Away,
  Back,
};

struct Login {
  static constexpr std::string_view KEYWORD = "LOGIN";
  static constexpr bool ACK_REQUIRED = false;

  std::string nick;
  std::string lobby;

  bool operator==(const Login &) const = default;
};

struct Reconnect {
  static constexpr std::string_view KEYWORD = "RECONNECT";
  static constexpr bool ACK_REQUIRED = false;

  std::string nick;
  std::string lobby;

  bool operator==(const Reconnect &) const = default;
};

struct Place {
  static constexpr std::string_view KEYWORD = "PLACE";
  static constexpr bool ACK_REQUIRED = true;

  hive::TilePointer pos;
  hive::PieceKind piece;

  bool operator==(const Place &) const = default;
};

struct Move {
  static constexpr std::string_view KEYWORD = "MOVE";
  static constexpr bool ACK_REQUIRED = true;

  hive::TilePointer from;
  hive::TilePointer to;
  hive::PieceKind piece;

  bool operator==(const Move &) const = default;
};

struct RematchVote {
  static constexpr std::string_view KEYWORD = "REMATCH";
  static constexpr bool ACK_REQUIRED = false;

  bool operator==(const RematchVote &) const = default;
};

struct Leave {
  static constexpr std::string_view KEYWORD = "LEAVE";
  static constexpr bool ACK_REQUIRED = false;

  bool operator==(const Leave &) const = default;
};

struct ListLobbies {
  static constexpr std::string_view KEYWORD = "LIST";
  static constexpr bool ACK_REQUIRED = false;

  bool operator==(const ListLobbies &) const = default;
};

struct Forfeit {
  static constexpr std::string_view KEYWORD = "FORFEIT";
  // The reply is OVER, so no separate ACK is required.
  static constexpr bool ACK_REQUIRED = false;

  bool operator==(const Forfeit &) const = default;
};

struct Ack {
  static constexpr std::string_view KEYWORD = "ACK";
  static constexpr bool ACK_REQUIRED = false;

  bool operator==(const Ack &) const = default;
};

struct Ping {
  static constexpr std::string_view KEYWORD = "PING";
  // Server heartbeat; the client must answer with ACK within 5 seconds or it is
  // marked AFK and disconnected.
  static constexpr bool ACK_REQUIRED = true;

  bool operator==(const Ping &) const = default;
};

struct Reject {
  static constexpr std::string_view KEYWORD = "REJECT";
  static constexpr bool ACK_REQUIRED = false;

  RejectCode code;

  bool operator==(const Reject &) const = default;
};

struct GameStart {
  static constexpr std::string_view KEYWORD = "START";
  static constexpr bool ACK_REQUIRED = true;

  hive::Player color;
  std::string opponent;

  bool operator==(const GameStart &) const = default;
};

struct GameOver {
  static constexpr std::string_view KEYWORD = "OVER";
  static constexpr bool ACK_REQUIRED = true;

  hive::Player winner;
  EndReason reason;

  bool operator==(const GameOver &) const = default;
};

struct Stack {
  hive::TilePointer pos;
  std::vector<hive::Piece> pieces;

  bool operator==(const Stack &) const = default;
};

struct Resume {
  static constexpr std::string_view KEYWORD = "RESUME";
  static constexpr bool ACK_REQUIRED = true;

  hive::Player color;
  std::string opponent;
  hive::Player current;
  hive::GameResult result;
  std::size_t white_turns;
  std::size_t black_turns;
  std::vector<Stack> stacks;

  bool operator==(const Resume &) const = default;
};

struct LobbyStatus {
  static constexpr std::string_view KEYWORD = "LOBBY";
  static constexpr bool ACK_REQUIRED = false;

  LobbyState state;
  // Queue position: 1-based for Queued, 0 sentinel otherwise.
  std::size_t position;

  bool operator==(const LobbyStatus &) const = default;
};

struct OpponentStatus {
  static constexpr std::string_view KEYWORD = "OPPONENT";
  static constexpr bool ACK_REQUIRED = false;

  OpponentState state;

  bool operator==(const OpponentStatus &) const = default;
};

struct LobbyEntry {
  std::string name;
  std::size_t occupants;

  bool operator==(const LobbyEntry &) const = default;
};

struct LobbyList {
  static constexpr std::string_view KEYWORD = "LOBBIES";
  static constexpr bool ACK_REQUIRED = false;

  std::vector<LobbyEntry> entries;

  bool operator==(const LobbyList &) const = default;
};

using Message = std::variant<
  Login,
  Reconnect,
  Place,
  Move,
  RematchVote,
  Leave,
  ListLobbies,
  Forfeit,
  Ack,
  Ping,
  Reject,
  GameStart,
  GameOver,
  Resume,
  LobbyStatus,
  OpponentStatus,
  LobbyList>;

// Whether the client must answer this message with an ACK.
bool requires_ack(const Message &message);

namespace wire {

template <> struct KeywordTable<hive::Player> {
  static constexpr std::pair<std::string_view, hive::Player> value[] = {
    {"W", hive::Player::White},
    {"B", hive::Player::Black},
  };
};

template <> struct KeywordTable<hive::PieceKind> {
  static constexpr std::pair<std::string_view, hive::PieceKind> value[] = {
    {"Q", hive::PieceKind::Queen},
    {"S", hive::PieceKind::Spider},
    {"B", hive::PieceKind::Beetle},
    {"G", hive::PieceKind::Grasshopper},
    {"A", hive::PieceKind::Ant},
  };
};

template <> struct KeywordTable<RejectCode> {
  static constexpr std::pair<std::string_view, RejectCode> value[] = {
    {"BAD_SYNTAX", RejectCode::BadSyntax},
    {"NOT_YOUR_TURN", RejectCode::NotYourTurn},
    {"ILLEGAL_MOVE", RejectCode::IllegalMove},
    {"BAD_STATE", RejectCode::BadState},
  };
};

template <> struct KeywordTable<EndReason> {
  static constexpr std::pair<std::string_view, EndReason> value[] = {
    {"SURROUND", EndReason::Surround},
    {"FORFEIT", EndReason::Forfeit},
    {"DISCONNECT", EndReason::Disconnect},
  };
};

template <> struct KeywordTable<hive::GameResult> {
  static constexpr std::pair<std::string_view, hive::GameResult> value[] = {
    {"ONGOING", hive::GameResult::Ongoing},
    {"WHITE", hive::GameResult::WhiteWins},
    {"BLACK", hive::GameResult::BlackWins},
  };
};

template <> struct KeywordTable<LobbyState> {
  static constexpr std::pair<std::string_view, LobbyState> value[] = {
    {"WAITING", LobbyState::Waiting},
    {"QUEUED", LobbyState::Queued},
    {"PROMOTED", LobbyState::Promoted},
    {"REMATCH_WAIT", LobbyState::RematchWait},
  };
};

template <> struct KeywordTable<OpponentState> {
  static constexpr std::pair<std::string_view, OpponentState> value[] = {
    {"AWAY", OpponentState::Away},
    {"BACK", OpponentState::Back},
  };
};

template <> struct Schema<hive::Piece> {
  static constexpr auto fields = std::tuple{
    &hive::Piece::kind, &hive::Piece::owner
  };
};

template <> struct Schema<hive::TilePointer> {
  static constexpr auto fields = std::tuple{
    &hive::TilePointer::p, &hive::TilePointer::q
  };
};

template <> struct Schema<proto::Login> {
  static constexpr auto fields = std::tuple{
    &proto::Login::nick, &proto::Login::lobby
  };
};

template <> struct Schema<proto::Reconnect> {
  static constexpr auto fields = std::tuple{
    &proto::Reconnect::nick, &proto::Reconnect::lobby
  };
};

template <> struct Schema<proto::Place> {
  static constexpr auto fields = std::tuple{
    &proto::Place::pos, &proto::Place::piece
  };
};

template <> struct Schema<proto::Move> {
  static constexpr auto fields = std::tuple{
    &proto::Move::from, &proto::Move::to, &proto::Move::piece
  };
};

template <> struct Schema<proto::Reject> {
  static constexpr auto fields = std::tuple{&proto::Reject::code};
};

template <> struct Schema<proto::GameStart> {
  static constexpr auto fields = std::tuple{
    &proto::GameStart::color, &proto::GameStart::opponent
  };
};

template <> struct Schema<proto::GameOver> {
  static constexpr auto fields = std::tuple{
    &proto::GameOver::winner, &proto::GameOver::reason
  };
};

template <> struct Schema<proto::Stack> {
  static constexpr auto fields = std::tuple{
    &proto::Stack::pos, &proto::Stack::pieces
  };
};

template <> struct Schema<proto::Resume> {
  static constexpr auto fields = std::tuple{
    &proto::Resume::color,
    &proto::Resume::opponent,
    &proto::Resume::current,
    &proto::Resume::result,
    &proto::Resume::white_turns,
    &proto::Resume::black_turns,
    &proto::Resume::stacks,
  };
};

template <> struct Schema<proto::OpponentStatus> {
  static constexpr auto fields = std::tuple{&proto::OpponentStatus::state};
};

template <> struct Schema<proto::LobbyStatus> {
  static constexpr auto fields = std::tuple{
    &proto::LobbyStatus::state, &proto::LobbyStatus::position
  };

  static bool validate(const proto::LobbyStatus &msg) {
    return msg.state == proto::LobbyState::Queued ? msg.position >= 1
                                                  : msg.position == 0;
  }
};

template <> struct Schema<proto::LobbyEntry> {
  static constexpr auto fields = std::tuple{
    &proto::LobbyEntry::name, &proto::LobbyEntry::occupants
  };
};

template <> struct Schema<proto::LobbyList> {
  static constexpr auto fields = std::tuple{&proto::LobbyList::entries};
};

} // namespace wire

} // namespace proto

template <typename O> struct serde::serializer<proto::Message, O> {
  static auto serialize_to(const proto::Message &msg, auto &ctx) {
    std::format_to(ctx.out(), "{} ", proto::MAGIC);
    std::visit([&](const auto &m) { return serde::serialize_to(m, ctx); }, msg);
    return std::format_to(ctx.out(), "\n");
  }
};

template <> struct serde::deserializer<proto::Message> {
  // Compile-time loop over types in a variant.
  // Source - https://stackoverflow.com/a/57643845
  // Posted by Piotr Skotnicki, modified by community.
  template <std::size_t I = 0>
  static std::optional<proto::Message>
  try_parse(const auto &keyword, const auto &msg) {
    if constexpr (I < std::variant_size_v<proto::Message>) {
      using T = std::variant_alternative_t<I, proto::Message>;

      if (keyword != T::KEYWORD) {
        return try_parse<I + 1>(keyword, msg);
      }

      DeserializationContext tmp(msg);
      auto result = serde::deserialize<T>(tmp);
      return tmp.empty()
               ? result.transform(functional::Constructor<proto::Message>())
               : std::nullopt;
    }

    // all options were tried and none succeeded
    return std::nullopt;
  }

  static std::optional<proto::Message> deserialize(auto &ctx) {
    const serde::DeserializationTransaction tx(ctx);
    if (ctx.empty() || ctx.back() != '\n') {
      return std::nullopt;
    }
    // The size limit covers the whole frame, excluding the trailing newline.
    if (ctx.size() - 1 > proto::MAX_MESSAGE_SIZE) {
      return std::nullopt;
    }
    if (!ctx.assert_prefix(proto::MAGIC)) {
      return std::nullopt;
    }
    if (!proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    std::string_view raw = ctx;
    raw.remove_suffix(1);
    if (raw.empty()) {
      return std::nullopt;
    }
    const auto word = raw.substr(0, raw.find(' '));
    return try_parse(word, raw);
  }
};
