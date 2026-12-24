#pragma once

#include <algorithm>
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
#include <type_traits>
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
  // Queue position, 1-based. Set iff state == Queued.
  std::optional<std::size_t> position;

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

// Keyword spelling tables shared by the enum serializers/deserializers.
namespace keywords {

inline constexpr std::pair<std::string_view, hive::Player> PLAYER[] = {
  {"W", hive::Player::White},
  {"B", hive::Player::Black},
};

inline constexpr std::pair<std::string_view, hive::PieceKind> PIECE[] = {
  {"Q", hive::PieceKind::Queen},
  {"S", hive::PieceKind::Spider},
  {"B", hive::PieceKind::Beetle},
  {"G", hive::PieceKind::Grasshopper},
  {"A", hive::PieceKind::Ant},
};

inline constexpr std::pair<std::string_view, RejectCode> REJECT[] = {
  {"BAD_SYNTAX", RejectCode::BadSyntax},
  {"NOT_YOUR_TURN", RejectCode::NotYourTurn},
  {"ILLEGAL_MOVE", RejectCode::IllegalMove},
  {"BAD_STATE", RejectCode::BadState},
};

inline constexpr std::pair<std::string_view, EndReason> END[] = {
  {"SURROUND", EndReason::Surround},
  {"FORFEIT", EndReason::Forfeit},
  {"DISCONNECT", EndReason::Disconnect},
};

inline constexpr std::pair<std::string_view, hive::GameResult> RESULT[] = {
  {"ONGOING", hive::GameResult::Ongoing},
  {"WHITE", hive::GameResult::WhiteWins},
  {"BLACK", hive::GameResult::BlackWins},
};

inline constexpr std::pair<std::string_view, LobbyState> LOBBY[] = {
  {"WAITING", LobbyState::Waiting},
  {"QUEUED", LobbyState::Queued},
  {"PROMOTED", LobbyState::Promoted},
  {"REMATCH_WAIT", LobbyState::RematchWait},
};

inline constexpr std::pair<std::string_view, OpponentState> OPPONENT[] = {
  {"AWAY", OpponentState::Away},
  {"BACK", OpponentState::Back},
};

} // namespace keywords

namespace wire {

template <> struct KeywordTable<hive::Player> {
  static constexpr const auto &value = keywords::PLAYER;
};

template <> struct KeywordTable<hive::PieceKind> {
  static constexpr const auto &value = keywords::PIECE;
};

template <> struct KeywordTable<RejectCode> {
  static constexpr const auto &value = keywords::REJECT;
};

template <> struct KeywordTable<EndReason> {
  static constexpr const auto &value = keywords::END;
};

template <> struct KeywordTable<hive::GameResult> {
  static constexpr const auto &value = keywords::RESULT;
};

template <> struct KeywordTable<LobbyState> {
  static constexpr const auto &value = keywords::LOBBY;
};

template <> struct KeywordTable<OpponentState> {
  static constexpr const auto &value = keywords::OPPONENT;
};

template <> struct Schema<hive::Piece> {
  using fields = std::
    tuple<MemberField<&hive::Piece::kind>, MemberField<&hive::Piece::owner>>;
};

template <> struct Schema<hive::TilePointer> {
  using fields = std::tuple<
    MemberField<&hive::TilePointer::p>,
    MemberField<&hive::TilePointer::q>>;
};

template <> struct Schema<proto::Login> {
  using fields = std::tuple<
    NameField<&proto::Login::nick, MAX_NICK_LEN>,
    NameField<&proto::Login::lobby, MAX_LOBBY_LEN>>;
};

template <> struct Schema<proto::Reconnect> {
  using fields = std::tuple<
    NameField<&proto::Reconnect::nick, MAX_NICK_LEN>,
    NameField<&proto::Reconnect::lobby, MAX_LOBBY_LEN>>;
};

template <> struct Schema<proto::Place> {
  using fields = std::
    tuple<MemberField<&proto::Place::pos>, MemberField<&proto::Place::piece>>;
};

template <> struct Schema<proto::Move> {
  using fields = std::tuple<
    MemberField<&proto::Move::from>,
    MemberField<&proto::Move::to>,
    MemberField<&proto::Move::piece>>;
};

template <> struct Schema<proto::Reject> {
  using fields = std::tuple<MemberField<&proto::Reject::code>>;
};

template <> struct Schema<proto::GameStart> {
  using fields = std::tuple<
    MemberField<&proto::GameStart::color>,
    NameField<&proto::GameStart::opponent, MAX_NICK_LEN>>;
};

template <> struct Schema<proto::GameOver> {
  using fields = std::tuple<
    MemberField<&proto::GameOver::winner>,
    MemberField<&proto::GameOver::reason>>;
};

template <> struct Schema<proto::Stack> {
  using fields = std::
    tuple<MemberField<&proto::Stack::pos>, MemberField<&proto::Stack::pieces>>;
};

template <> struct Schema<proto::Resume> {
  using fields = std::tuple<
    MemberField<&proto::Resume::color>,
    NameField<&proto::Resume::opponent, MAX_NICK_LEN>,
    MemberField<&proto::Resume::current>,
    MemberField<&proto::Resume::result>,
    MemberField<&proto::Resume::white_turns>,
    MemberField<&proto::Resume::black_turns>,
    MemberField<&proto::Resume::stacks>>;
};

template <> struct Schema<proto::OpponentStatus> {
  using fields = std::tuple<MemberField<&proto::OpponentStatus::state>>;
};

template <> struct Schema<proto::LobbyEntry> {
  using fields = std::tuple<
    NameField<&proto::LobbyEntry::name, MAX_LOBBY_LEN>,
    MemberField<&proto::LobbyEntry::occupants>>;
};

template <> struct Schema<proto::LobbyList> {
  using fields = std::tuple<MemberField<&proto::LobbyList::entries>>;
};

} // namespace wire

} // namespace proto

#define PROTO_SERDE(TYPE)                                                      \
  template <typename O>                                                        \
  struct serde::serializer<TYPE, O> : proto::wire::SchemaSerde<TYPE> {};       \
  template <>                                                                  \
  struct serde::deserializer<TYPE> : proto::wire::SchemaSerde<TYPE> {}

PROTO_SERDE(hive::Player);
PROTO_SERDE(hive::PieceKind);
PROTO_SERDE(hive::Piece);
PROTO_SERDE(hive::TilePointer);
PROTO_SERDE(hive::GameResult);
PROTO_SERDE(proto::RejectCode);
PROTO_SERDE(proto::EndReason);
PROTO_SERDE(proto::LobbyState);
PROTO_SERDE(proto::OpponentState);
PROTO_SERDE(proto::Login);
PROTO_SERDE(proto::Reconnect);
PROTO_SERDE(proto::Place);
PROTO_SERDE(proto::Move);
PROTO_SERDE(proto::RematchVote);
PROTO_SERDE(proto::Leave);
PROTO_SERDE(proto::ListLobbies);
PROTO_SERDE(proto::Forfeit);
PROTO_SERDE(proto::Ack);
PROTO_SERDE(proto::Ping);
PROTO_SERDE(proto::Reject);
PROTO_SERDE(proto::GameStart);
PROTO_SERDE(proto::GameOver);
PROTO_SERDE(proto::Stack);
PROTO_SERDE(proto::Resume);
PROTO_SERDE(proto::OpponentStatus);
PROTO_SERDE(proto::LobbyEntry);
PROTO_SERDE(proto::LobbyList);

#undef PROTO_SERDE

template <typename O> struct serde::serializer<proto::LobbyStatus, O> {
  static auto serialize_to(const proto::LobbyStatus &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::LobbyStatus::KEYWORD);
    it = serde::write_keyword(msg.state, it, proto::keywords::LOBBY);
    if (msg.state == proto::LobbyState::Queued) {
      // QUEUED must always carry a position; value() enforces the precondition.
      it = proto::wire::write_sep(it);
      it = proto::wire::write_number(msg.position.value(), it);
    }
    return it;
  }
};

template <> struct serde::deserializer<proto::LobbyStatus> {
  static std::optional<proto::LobbyStatus> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::LobbyStatus::KEYWORD) ||
      !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto state = serde::deserialize<proto::LobbyState>(ctx);
    if (!state.has_value()) {
      return std::nullopt;
    }
    if (*state == proto::LobbyState::Queued) {
      if (!proto::wire::read_sep(ctx)) {
        return std::nullopt;
      }
      auto pos = proto::wire::read_number<std::size_t>(ctx);
      if (!pos.has_value() || *pos < 1) {
        return std::nullopt;
      }
      tx.commit();
      return proto::LobbyStatus{.state = *state, .position = pos};
    }
    tx.commit();
    return proto::LobbyStatus{.state = *state, .position = std::nullopt};
  }
};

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
