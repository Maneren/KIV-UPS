#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <utils/functional.hpp>
#include <utils/parse.hpp>
#include <utils/serde.hpp>
#include <variant>
#include <vector>

namespace proto {

constexpr std::string_view MAGIC = "HIVE";
constexpr char SEPARATOR = ' ';
constexpr std::size_t MIN_NAME_LEN = 3;
constexpr std::size_t MAX_NICK_LEN = 16;
constexpr std::size_t MAX_LOBBY_LEN = 32;
// Largest complete message frame, excluding the trailing newline.
constexpr std::size_t MAX_MESSAGE_SIZE = 16UZ * 1024UZ;
// Largest value representable by the protocol's two-digit count fields.
constexpr unsigned MAX_TWO_DIGIT_VALUE = 99;
constexpr unsigned MAX_LOBBY_COUNT = MAX_TWO_DIGIT_VALUE;
constexpr unsigned MAX_LOBBY_OCCUPANTS = MAX_TWO_DIGIT_VALUE;
constexpr unsigned MAX_RESUME_STACKS = MAX_TWO_DIGIT_VALUE;
constexpr unsigned MAX_STACK_PIECES = MAX_TWO_DIGIT_VALUE;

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
  unsigned occupants;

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

// Printable ASCII excluding space, usable as the first and last name character.
constexpr bool is_name_edge_char(char c) { return c >= '!' && c <= '~'; }

// Printable ASCII including space, for interior name characters.
constexpr bool is_name_char(char c) { return c >= ' ' && c <= '~'; }

inline auto write_sep(auto it) { return std::format_to(it, "{}", SEPARATOR); }
inline bool read_sep(auto &ctx) { return ctx.assert_prefix(SEPARATOR); }

// Fixed two-digit count, 00-99.
inline auto write_fixed2(unsigned value, auto it) {
  return std::format_to(it, "{:02}", value);
}

inline std::optional<unsigned> read_fixed2(auto &ctx) {
  if (ctx.size() < 2) {
    return std::nullopt;
  }
  const auto value = utils::parse_number<unsigned>(
    std::string_view(ctx.data(), 2)
  );
  if (!value.has_value()) {
    return std::nullopt;
  }
  ctx.remove_prefix(2);
  return value;
}

// Variable-width decimal number
inline auto write_number(std::integral auto value, auto it) {
  return std::format_to(it, "{}", value);
}

template <std::integral T> inline std::optional<T> read_number(auto &ctx) {
  const auto token = ctx.substr(0, ctx.find(SEPARATOR));
  const auto value = utils::parse_number<T>(token);
  if (!value.has_value()) {
    return std::nullopt;
  }
  ctx.remove_prefix(token.size());
  return value;
}

// Length-prefixed name: 2-digit len + raw chars.
inline auto write_name(std::string_view name, auto it) {
  return std::format_to(it, "{:02}{}", name.size(), name);
}

inline std::optional<std::string>
read_name(auto &ctx, std::size_t max_len = proto::MAX_NICK_LEN) {
  serde::DeserializationTransaction tx(ctx);
  const auto len = read_fixed2(ctx);
  if (!len.has_value() || *len < proto::MIN_NAME_LEN || *len > max_len) {
    return std::nullopt;
  }
  if (ctx.size() < *len) {
    return std::nullopt;
  }
  const auto view = std::string_view(ctx.data(), *len);
  if (
    !std::ranges::all_of(view, is_name_char) ||
    !is_name_edge_char(view.front()) || !is_name_edge_char(view.back())
  ) {
    return std::nullopt;
  }
  std::string out(view);
  ctx.remove_prefix(*len);
  tx.commit();
  return out;
}

inline auto write_pos(hive::TilePointer pos, auto it) {
  it = write_number(pos.p, it);
  it = write_sep(it);
  return write_number(pos.q, it);
}

inline std::optional<hive::TilePointer> read_pos(auto &ctx) {
  serde::DeserializationTransaction tx(ctx);
  auto p = read_number<hive::Coordinate>(ctx);
  if (!p.has_value() || !read_sep(ctx)) {
    return std::nullopt;
  }
  auto q = read_number<hive::Coordinate>(ctx);
  if (!q.has_value()) {
    return std::nullopt;
  }
  tx.commit();
  return hive::TilePointer{.p = *p, .q = *q};
}

} // namespace wire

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

inline constexpr std::pair<std::string_view, RejectCode> REJECT_CODE[] = {
  {"BAD_SYNTAX", RejectCode::BadSyntax},
  {"NOT_YOUR_TURN", RejectCode::NotYourTurn},
  {"ILLEGAL_MOVE", RejectCode::IllegalMove},
  {"BAD_STATE", RejectCode::BadState},
};

inline constexpr std::pair<std::string_view, EndReason> END_REASON[] = {
  {"SURROUND", EndReason::Surround},
  {"FORFEIT", EndReason::Forfeit},
  {"DISCONNECT", EndReason::Disconnect},
};

inline constexpr std::pair<std::string_view, hive::GameResult> RESULT[] = {
  {"ONGOING", hive::GameResult::Ongoing},
  {"WHITE", hive::GameResult::WhiteWins},
  {"BLACK", hive::GameResult::BlackWins},
};

inline constexpr std::pair<std::string_view, LobbyState> LOBBY_STATE[] = {
  {"WAITING", LobbyState::Waiting},
  {"QUEUED", LobbyState::Queued},
  {"PROMOTED", LobbyState::Promoted},
  {"REMATCH_WAIT", LobbyState::RematchWait},
};

inline constexpr std::pair<std::string_view, OpponentState> OPPONENT_STATE[] = {
  {"AWAY", OpponentState::Away},
  {"BACK", OpponentState::Back},
};

} // namespace keywords

} // namespace proto

template <typename O> struct serde::serializer<hive::Player, O> {
  static auto serialize_to(hive::Player msg, auto &ctx) {
    return serde::write_keyword(msg, ctx.out(), proto::keywords::PLAYER);
  }
};

template <> struct serde::deserializer<hive::Player> {
  static std::optional<hive::Player> deserialize(auto &ctx) {
    return serde::read_keyword<hive::Player>(ctx, proto::keywords::PLAYER);
  }
};

template <typename O> struct serde::serializer<hive::PieceKind, O> {
  static auto serialize_to(hive::PieceKind msg, auto &ctx) {
    return serde::write_keyword(msg, ctx.out(), proto::keywords::PIECE);
  }
};

template <> struct serde::deserializer<hive::PieceKind> {
  static std::optional<hive::PieceKind> deserialize(auto &ctx) {
    return serde::read_keyword<hive::PieceKind>(ctx, proto::keywords::PIECE);
  }
};

template <typename O> struct serde::serializer<hive::Piece, O> {
  static auto serialize_to(const hive::Piece &msg, auto &ctx) {
    auto it = serde::write_keyword(msg.kind, ctx.out(), proto::keywords::PIECE);
    it = proto::wire::write_sep(it);
    return serde::write_keyword(msg.owner, it, proto::keywords::PLAYER);
  }
};

template <> struct serde::deserializer<hive::Piece> {
  static std::optional<hive::Piece> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    auto kind = serde::deserialize<hive::PieceKind>(ctx);
    if (!kind.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto owner = serde::deserialize<hive::Player>(ctx);
    if (!owner.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return hive::Piece{.kind = *kind, .owner = *owner};
  }
};

template <typename O> struct serde::serializer<hive::TilePointer, O> {
  static auto serialize_to(hive::TilePointer msg, auto &ctx) {
    return proto::wire::write_pos(msg, ctx.out());
  }
};

template <> struct serde::deserializer<hive::TilePointer> {
  static std::optional<hive::TilePointer> deserialize(auto &ctx) {
    return proto::wire::read_pos(ctx);
  }
};

template <typename O> struct serde::serializer<proto::RejectCode, O> {
  static auto serialize_to(proto::RejectCode msg, auto &ctx) {
    return serde::write_keyword(msg, ctx.out(), proto::keywords::REJECT_CODE);
  }
};

template <> struct serde::deserializer<proto::RejectCode> {
  static std::optional<proto::RejectCode> deserialize(auto &ctx) {
    return serde::read_keyword<proto::RejectCode>(
      ctx, proto::keywords::REJECT_CODE
    );
  }
};

template <typename O> struct serde::serializer<proto::EndReason, O> {
  static auto serialize_to(proto::EndReason msg, auto &ctx) {
    return serde::write_keyword(msg, ctx.out(), proto::keywords::END_REASON);
  }
};

template <> struct serde::deserializer<proto::EndReason> {
  static std::optional<proto::EndReason> deserialize(auto &ctx) {
    return serde::read_keyword<proto::EndReason>(
      ctx, proto::keywords::END_REASON
    );
  }
};

template <typename O> struct serde::serializer<hive::GameResult, O> {
  static auto serialize_to(hive::GameResult msg, auto &ctx) {
    return serde::write_keyword(msg, ctx.out(), proto::keywords::RESULT);
  }
};

template <> struct serde::deserializer<hive::GameResult> {
  static std::optional<hive::GameResult> deserialize(auto &ctx) {
    return serde::read_keyword<hive::GameResult>(ctx, proto::keywords::RESULT);
  }
};

template <typename O> struct serde::serializer<proto::LobbyState, O> {
  static auto serialize_to(proto::LobbyState msg, auto &ctx) {
    return serde::write_keyword(msg, ctx.out(), proto::keywords::LOBBY_STATE);
  }
};

template <> struct serde::deserializer<proto::LobbyState> {
  static std::optional<proto::LobbyState> deserialize(auto &ctx) {
    return serde::read_keyword<proto::LobbyState>(
      ctx, proto::keywords::LOBBY_STATE
    );
  }
};

template <typename O> struct serde::serializer<proto::OpponentState, O> {
  static auto serialize_to(proto::OpponentState msg, auto &ctx) {
    return serde::write_keyword(
      msg, ctx.out(), proto::keywords::OPPONENT_STATE
    );
  }
};

template <> struct serde::deserializer<proto::OpponentState> {
  static std::optional<proto::OpponentState> deserialize(auto &ctx) {
    return serde::read_keyword<proto::OpponentState>(
      ctx, proto::keywords::OPPONENT_STATE
    );
  }
};

template <typename O> struct serde::serializer<proto::Login, O> {
  static auto serialize_to(const proto::Login &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::Login::KEYWORD);
    it = proto::wire::write_name(msg.nick, it);
    it = proto::wire::write_sep(it);
    return proto::wire::write_name(msg.lobby, it);
  }
};

template <> struct serde::deserializer<proto::Login> {
  static std::optional<proto::Login> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (!ctx.assert_prefix(proto::Login::KEYWORD)) {
      return std::nullopt;
    }
    if (!proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto nick = proto::wire::read_name(ctx);
    if (!nick.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto lobby = proto::wire::read_name(ctx, proto::MAX_LOBBY_LEN);
    if (!lobby.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::Login{.nick = *nick, .lobby = *lobby};
  }
};

template <typename O> struct serde::serializer<proto::Reconnect, O> {
  static auto serialize_to(const proto::Reconnect &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::Reconnect::KEYWORD);
    it = proto::wire::write_name(msg.nick, it);
    it = proto::wire::write_sep(it);
    return proto::wire::write_name(msg.lobby, it);
  }
};

template <> struct serde::deserializer<proto::Reconnect> {
  static std::optional<proto::Reconnect> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (!ctx.assert_prefix(proto::Reconnect::KEYWORD)) {
      return std::nullopt;
    }
    if (!proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto nick = proto::wire::read_name(ctx);
    if (!nick.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto lobby = proto::wire::read_name(ctx, proto::MAX_LOBBY_LEN);
    if (!lobby.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::Reconnect{.nick = *nick, .lobby = *lobby};
  }
};

template <typename O> struct serde::serializer<proto::Place, O> {
  static auto serialize_to(const proto::Place &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::Place::KEYWORD);
    it = proto::wire::write_pos(msg.pos, it);
    it = proto::wire::write_sep(it);
    return serde::write_keyword(msg.piece, it, proto::keywords::PIECE);
  }
};

template <> struct serde::deserializer<proto::Place> {
  static std::optional<proto::Place> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::Place::KEYWORD) || !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto pos = serde::deserialize<hive::TilePointer>(ctx);
    if (!pos.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto piece = serde::deserialize<hive::PieceKind>(ctx);
    if (!piece.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::Place{.pos = *pos, .piece = *piece};
  }
};

template <typename O> struct serde::serializer<proto::Move, O> {
  static auto serialize_to(const proto::Move &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::Move::KEYWORD);
    it = proto::wire::write_pos(msg.from, it);
    it = proto::wire::write_sep(it);
    it = proto::wire::write_pos(msg.to, it);
    it = proto::wire::write_sep(it);
    return serde::write_keyword(msg.piece, it, proto::keywords::PIECE);
  }
};

template <> struct serde::deserializer<proto::Move> {
  static std::optional<proto::Move> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::Move::KEYWORD) || !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto from = serde::deserialize<hive::TilePointer>(ctx);
    if (!from.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto to = serde::deserialize<hive::TilePointer>(ctx);
    if (!to.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto piece = serde::deserialize<hive::PieceKind>(ctx);
    if (!piece.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::Move{.from = *from, .to = *to, .piece = *piece};
  }
};

template <typename O> struct serde::serializer<proto::RematchVote, O> {
  static auto serialize_to(auto /*unused*/, auto &ctx) {
    return std::format_to(ctx.out(), "{}", proto::RematchVote::KEYWORD);
  }
};

template <> struct serde::deserializer<proto::RematchVote> {
  static std::optional<proto::RematchVote> deserialize(auto &ctx) {
    if (!ctx.assert_prefix(proto::RematchVote::KEYWORD)) {
      return std::nullopt;
    }
    return proto::RematchVote{};
  }
};

template <typename O> struct serde::serializer<proto::Leave, O> {
  static auto serialize_to(auto /*unused*/, auto &ctx) {
    return std::format_to(ctx.out(), "{}", proto::Leave::KEYWORD);
  }
};

template <> struct serde::deserializer<proto::Leave> {
  static std::optional<proto::Leave> deserialize(auto &ctx) {
    if (!ctx.assert_prefix(proto::Leave::KEYWORD)) {
      return std::nullopt;
    }
    return proto::Leave{};
  }
};

template <typename O> struct serde::serializer<proto::ListLobbies, O> {
  static auto serialize_to(auto /*unused*/, auto &ctx) {
    return std::format_to(ctx.out(), "{}", proto::ListLobbies::KEYWORD);
  }
};

template <> struct serde::deserializer<proto::ListLobbies> {
  static std::optional<proto::ListLobbies> deserialize(auto &ctx) {
    if (!ctx.assert_prefix(proto::ListLobbies::KEYWORD)) {
      return std::nullopt;
    }
    return proto::ListLobbies{};
  }
};

template <typename O> struct serde::serializer<proto::Forfeit, O> {
  static auto serialize_to(auto /*unused*/, auto &ctx) {
    return std::format_to(ctx.out(), "{}", proto::Forfeit::KEYWORD);
  }
};

template <> struct serde::deserializer<proto::Forfeit> {
  static std::optional<proto::Forfeit> deserialize(auto &ctx) {
    if (!ctx.assert_prefix(proto::Forfeit::KEYWORD)) {
      return std::nullopt;
    }
    return proto::Forfeit{};
  }
};

template <typename O> struct serde::serializer<proto::Ack, O> {
  static auto serialize_to(auto /*unused*/, auto &ctx) {
    return std::format_to(ctx.out(), "{}", proto::Ack::KEYWORD);
  }
};

template <> struct serde::deserializer<proto::Ack> {
  static std::optional<proto::Ack> deserialize(auto &ctx) {
    if (!ctx.assert_prefix(proto::Ack::KEYWORD)) {
      return std::nullopt;
    }
    return proto::Ack{};
  }
};

template <typename O> struct serde::serializer<proto::Ping, O> {
  static auto serialize_to(auto /*unused*/, auto &ctx) {
    return std::format_to(ctx.out(), "{}", proto::Ping::KEYWORD);
  }
};

template <> struct serde::deserializer<proto::Ping> {
  static std::optional<proto::Ping> deserialize(auto &ctx) {
    if (!ctx.assert_prefix(proto::Ping::KEYWORD)) {
      return std::nullopt;
    }
    return proto::Ping{};
  }
};

template <typename O> struct serde::serializer<proto::Reject, O> {
  static auto serialize_to(const proto::Reject &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::Reject::KEYWORD);
    return serde::write_keyword(msg.code, it, proto::keywords::REJECT_CODE);
  }
};

template <> struct serde::deserializer<proto::Reject> {
  static std::optional<proto::Reject> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::Reject::KEYWORD) || !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto code = serde::deserialize<proto::RejectCode>(ctx);
    if (!code.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::Reject{.code = *code};
  }
};

template <typename O> struct serde::serializer<proto::GameStart, O> {
  static auto serialize_to(const proto::GameStart &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::GameStart::KEYWORD);
    it = serde::write_keyword(msg.color, it, proto::keywords::PLAYER);
    it = proto::wire::write_sep(it);
    return proto::wire::write_name(msg.opponent, it);
  }
};

template <> struct serde::deserializer<proto::GameStart> {
  static std::optional<proto::GameStart> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::GameStart::KEYWORD) ||
      !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto color = serde::deserialize<hive::Player>(ctx);
    if (!color.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto opponent = proto::wire::read_name(ctx);
    if (!opponent.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::GameStart{.color = *color, .opponent = *opponent};
  }
};

template <typename O> struct serde::serializer<proto::GameOver, O> {
  static auto serialize_to(const proto::GameOver &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::GameOver::KEYWORD);
    it = serde::write_keyword(msg.winner, it, proto::keywords::PLAYER);
    it = proto::wire::write_sep(it);
    return serde::write_keyword(msg.reason, it, proto::keywords::END_REASON);
  }
};

template <> struct serde::deserializer<proto::GameOver> {
  static std::optional<proto::GameOver> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::GameOver::KEYWORD) ||
      !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto winner = serde::deserialize<hive::Player>(ctx);
    if (!winner.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto reason = serde::deserialize<proto::EndReason>(ctx);
    if (!reason.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::GameOver{.winner = *winner, .reason = *reason};
  }
};

template <typename O> struct serde::serializer<proto::Stack, O> {
  static auto serialize_to(const proto::Stack &msg, auto &ctx) {
    auto it = ctx.out();
    it = proto::wire::write_pos(msg.pos, it);
    it = proto::wire::write_sep(it);
    it = proto::wire::write_fixed2(
      static_cast<unsigned>(msg.pieces.size()), it
    );
    for (const auto &piece : msg.pieces) {
      it = proto::wire::write_sep(it);
      it = serde::write_keyword(piece.kind, it, proto::keywords::PIECE);
      it = proto::wire::write_sep(it);
      it = serde::write_keyword(piece.owner, it, proto::keywords::PLAYER);
    }
    return it;
  }
};

template <> struct serde::deserializer<proto::Stack> {
  static std::optional<proto::Stack> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    auto pos = serde::deserialize<hive::TilePointer>(ctx);
    if (!pos.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto count = proto::wire::read_fixed2(ctx);
    if (!count.has_value() || *count > proto::MAX_STACK_PIECES) {
      return std::nullopt;
    }
    proto::Stack out{.pos = *pos, .pieces = {}};
    out.pieces.reserve(*count);
    for (const auto _ : std::views::iota(0U, *count)) {
      if (!proto::wire::read_sep(ctx)) {
        return std::nullopt;
      }
      auto piece = serde::deserialize<hive::Piece>(ctx);
      if (!piece.has_value()) {
        return std::nullopt;
      }
      out.pieces.push_back(*piece);
    }
    tx.commit();
    return out;
  }
};

template <typename O> struct serde::serializer<proto::Resume, O> {
  static auto serialize_to(const proto::Resume &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::Resume::KEYWORD);
    it = serde::write_keyword(msg.color, it, proto::keywords::PLAYER);
    it = proto::wire::write_sep(it);
    it = proto::wire::write_name(msg.opponent, it);
    it = proto::wire::write_sep(it);
    it = serde::write_keyword(msg.current, it, proto::keywords::PLAYER);
    it = proto::wire::write_sep(it);
    it = serde::write_keyword(msg.result, it, proto::keywords::RESULT);
    it = proto::wire::write_sep(it);
    it = proto::wire::write_number(msg.white_turns, it);
    it = proto::wire::write_sep(it);
    it = proto::wire::write_number(msg.black_turns, it);
    it = proto::wire::write_sep(it);
    it = proto::wire::write_fixed2(
      static_cast<unsigned>(msg.stacks.size()), it
    );
    for (const auto &stack : msg.stacks) {
      it = proto::wire::write_sep(it);
      it = proto::wire::write_pos(stack.pos, it);
      it = proto::wire::write_sep(it);
      it = proto::wire::write_fixed2(
        static_cast<unsigned>(stack.pieces.size()), it
      );
      for (const auto &piece : stack.pieces) {
        it = proto::wire::write_sep(it);
        it = serde::write_keyword(piece.kind, it, proto::keywords::PIECE);
        it = proto::wire::write_sep(it);
        it = serde::write_keyword(piece.owner, it, proto::keywords::PLAYER);
      }
    }
    return it;
  }
};

template <> struct serde::deserializer<proto::Resume> {
  static std::optional<proto::Resume> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::Resume::KEYWORD) || !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto color = serde::deserialize<hive::Player>(ctx);
    if (!color.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto opponent = proto::wire::read_name(ctx);
    if (!opponent.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto current = serde::deserialize<hive::Player>(ctx);
    if (!current.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto result = serde::deserialize<hive::GameResult>(ctx);
    if (!result.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto white_turns = proto::wire::read_number<std::size_t>(ctx);
    if (!white_turns.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto black_turns = proto::wire::read_number<std::size_t>(ctx);
    if (!black_turns.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto count = proto::wire::read_fixed2(ctx);
    if (!count.has_value() || *count > proto::MAX_RESUME_STACKS) {
      return std::nullopt;
    }
    proto::Resume out{
      .color = *color,
      .opponent = *opponent,
      .current = *current,
      .result = *result,
      .white_turns = *white_turns,
      .black_turns = *black_turns,
      .stacks = {},
    };
    out.stacks.reserve(*count);
    for (const auto _ : std::views::iota(0U, *count)) {
      if (!proto::wire::read_sep(ctx)) {
        return std::nullopt;
      }
      auto stack = serde::deserialize<proto::Stack>(ctx);
      if (!stack.has_value()) {
        return std::nullopt;
      }
      out.stacks.push_back(std::move(*stack));
    }
    tx.commit();
    return out;
  }
};

template <typename O> struct serde::serializer<proto::LobbyStatus, O> {
  static auto serialize_to(const proto::LobbyStatus &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::LobbyStatus::KEYWORD);
    it = serde::write_keyword(msg.state, it, proto::keywords::LOBBY_STATE);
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

template <typename O> struct serde::serializer<proto::OpponentStatus, O> {
  static auto serialize_to(const proto::OpponentStatus &msg, auto &ctx) {
    auto it = std::format_to(ctx.out(), "{} ", proto::OpponentStatus::KEYWORD);
    return serde::write_keyword(msg.state, it, proto::keywords::OPPONENT_STATE);
  }
};

template <> struct serde::deserializer<proto::OpponentStatus> {
  static std::optional<proto::OpponentStatus> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::OpponentStatus::KEYWORD) ||
      !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto state = serde::deserialize<proto::OpponentState>(ctx);
    if (!state.has_value()) {
      return std::nullopt;
    }
    tx.commit();
    return proto::OpponentStatus{.state = *state};
  }
};

template <typename O> struct serde::serializer<proto::LobbyEntry, O> {
  static auto serialize_to(const proto::LobbyEntry &msg, auto &ctx) {
    auto it = ctx.out();
    it = proto::wire::write_name(msg.name, it);
    it = proto::wire::write_sep(it);
    return proto::wire::write_fixed2(msg.occupants, it);
  }
};

template <> struct serde::deserializer<proto::LobbyEntry> {
  static std::optional<proto::LobbyEntry> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    auto name = proto::wire::read_name(ctx, proto::MAX_LOBBY_LEN);
    if (!name.has_value() || !proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    auto occupants = proto::wire::read_fixed2(ctx);
    if (!occupants.has_value() || *occupants > proto::MAX_LOBBY_OCCUPANTS) {
      return std::nullopt;
    }
    tx.commit();
    return proto::LobbyEntry{.name = *name, .occupants = *occupants};
  }
};

template <typename O> struct serde::serializer<proto::LobbyList, O> {
  static auto serialize_to(const proto::LobbyList &msg, auto &ctx) {
    auto it = ctx.out();
    it = std::format_to(it, "{} ", proto::LobbyList::KEYWORD);
    it = proto::wire::write_fixed2(
      static_cast<unsigned>(msg.entries.size()), it
    );
    for (const auto &entry : msg.entries) {
      it = proto::wire::write_sep(it);
      it = proto::wire::write_name(entry.name, it);
      it = proto::wire::write_sep(it);
      it = proto::wire::write_fixed2(entry.occupants, it);
    }
    return it;
  }
};

template <> struct serde::deserializer<proto::LobbyList> {
  static std::optional<proto::LobbyList> deserialize(auto &ctx) {
    serde::DeserializationTransaction tx(ctx);
    if (
      !ctx.assert_prefix(proto::LobbyList::KEYWORD) ||
      !proto::wire::read_sep(ctx)
    ) {
      return std::nullopt;
    }
    auto count = proto::wire::read_fixed2(ctx);
    if (!count.has_value() || *count > proto::MAX_LOBBY_COUNT) {
      return std::nullopt;
    }
    proto::LobbyList out;
    for (const auto _ : std::views::iota(0U, *count)) {
      if (!proto::wire::read_sep(ctx)) {
        return std::nullopt;
      }
      auto entry = serde::deserialize<proto::LobbyEntry>(ctx);
      if (!entry.has_value()) {
        return std::nullopt;
      }
      out.entries.push_back(*entry);
    }
    tx.commit();
    return out;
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
    // The size limit covers the whole frame, excluding the trailing newline.
    const auto frame_size = ctx.ends_with('\n') ? ctx.size() - 1 : ctx.size();
    if (frame_size > proto::MAX_MESSAGE_SIZE) {
      return std::nullopt;
    }
    if (!ctx.assert_prefix(proto::MAGIC)) {
      return std::nullopt;
    }
    if (!proto::wire::read_sep(ctx)) {
      return std::nullopt;
    }
    std::string_view raw = ctx;
    if (raw.empty()) {
      return std::nullopt;
    }
    if (raw.back() == '\n') {
      raw.remove_suffix(1);
    }
    const auto word = raw.substr(0, raw.find(' '));
    return try_parse(word, raw);
  }
};
