#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <string_view>
#include <utils/format.hpp>
#include <utils/match.hpp>
#include <variant>

namespace hive {

enum class Player : std::uint8_t {
  Black,
  White,
};
enum class PieceKind : std::uint8_t {
  Queen,
  Spider,
  Beetle,
  Grasshopper,
  Ant,
};
constexpr std::size_t NUMBER_OF_PIECES = 5;

struct Piece {
  PieceKind kind;
  Player owner;

  bool operator==(const Piece &other) const = default;
};

using Coordinate = std::int32_t;

struct Direction {
  Coordinate p;
  Coordinate q;

  bool operator==(const Direction &other) const = default;

  constexpr Direction operator+(Direction other) const {
    return {.p = p + other.p, .q = q + other.q};
  }
  constexpr Direction operator-(Direction other) const {
    return {.p = p - other.p, .q = q - other.q};
  }
  constexpr Direction operator-() const { return {.p = -p, .q = -q}; }

  [[nodiscard]] constexpr Direction rotate_left() const {
    return {.p = p + q, .q = -p};
  }
  [[nodiscard]] constexpr Direction rotate_right() const {
    return {.p = -q, .q = p + q};
  }
};

constexpr std::array<Direction, 6> DIRECTIONS{
    Direction{.p = 1, .q = 0},
    Direction{.p = 0, .q = 1},
    Direction{.p = -1, .q = 1},
    Direction{.p = -1, .q = 0},
    Direction{.p = 0, .q = -1},
    Direction{.p = 1, .q = -1},
};

struct TilePointer {
  Coordinate p;
  Coordinate q;

  std::strong_ordering operator<=>(const TilePointer &other) const = default;

  constexpr TilePointer operator+(Direction dir) const {
    return {.p = p + dir.p, .q = q + dir.q};
  }
  constexpr TilePointer operator-(Direction dir) const { return *this + -dir; }
  constexpr TilePointer &operator+=(Direction dir) {
    return *this = *this + dir;
  }
  constexpr Direction operator-(TilePointer other) const {
    return {.p = p - other.p, .q = q - other.q};
  }
};

constexpr TilePointer ORIGIN{};

struct MovePiece {
  TilePointer from;
  TilePointer to;
  PieceKind piece_kind;

  bool operator==(const MovePiece &other) const = default;
  auto operator<=>(const MovePiece &other) const = default;
};

struct PlacePiece {
  TilePointer pos;
  PieceKind piece_kind;

  bool operator==(const PlacePiece &other) const = default;
  auto operator<=>(const PlacePiece &other) const = default;
};

using Move = std::variant<MovePiece, PlacePiece>;

Move make_move(TilePointer from, TilePointer to, PieceKind piece_kind);

Move make_placement(TilePointer pos, PieceKind piece_kind);

using PlayerPiecesMap = std::map<PieceKind, size_t>;

} // namespace hive

template <> struct std::formatter<hive::Player> : utils::formatter_base {
  static auto format(auto &obj, auto &ctx) {
    const auto index = static_cast<uint_fast8_t>(obj);
    constexpr static std::array<std::string_view, 2> names{"White", "Black"};

    return std::format_to(
        ctx.out(), "{}", index < 2 ? names.at(index) : "UNKNOWN"
    );
  }
};

template <> struct std::formatter<hive::PieceKind> : utils::formatter_base {
  static auto format(const hive::PieceKind &obj, auto &ctx) {
    const auto index = static_cast<uint_fast8_t>(obj);
    constexpr static std::array<std::string_view, hive::NUMBER_OF_PIECES> names{
        "Queen",
        "Spider",
        "Beetle",
        "Grasshopper",
        "Ant",
    };

    return std::format_to(
        ctx.out(),
        "{}",
        index < hive::NUMBER_OF_PIECES ? names.at(index) : "Unknown"
    );
  }
};

template <> struct std::formatter<hive::Piece> : utils::formatter_base {
  static auto format(const hive::Piece &obj, auto &ctx) {
    if (obj.owner == hive::Player::White) {
      auto str = std::format("{}", obj.kind);
      std::ranges::transform(str, str.begin(), ::toupper);
      return std::format_to(ctx.out(), "{}", str);
    }

    return std::format_to(ctx.out(), "{}", obj.kind);
  }
};

template <> struct std::hash<hive::TilePointer> {
  std::size_t operator()(auto p) const {
    return std::hash<int>()(p.p) ^ std::hash<int>()(p.q);
  }
};

template <> struct std::formatter<hive::TilePointer> : utils::formatter_base {
  static auto format(const hive::TilePointer &obj, auto &ctx) {
    return std::format_to(ctx.out(), "({}, {})", obj.p, obj.q);
  }
};

template <> struct std::formatter<hive::MovePiece> : utils::formatter_base {
  static auto format(const hive::MovePiece &obj, auto &ctx) {
    return std::format_to(
        ctx.out(), "{}: {} -> {}", obj.piece_kind, obj.from, obj.to
    );
  }
};

template <> struct std::formatter<hive::PlacePiece> : utils::formatter_base {
  static auto format(const hive::PlacePiece &obj, auto &ctx) {
    return std::format_to(ctx.out(), "{}: {}", obj.piece_kind, obj.pos);
  }
};

template <> struct std::formatter<hive::Move> : utils::formatter_base {
  static auto format(const hive::Move &obj, auto &ctx) {
    return match::match(obj, [&ctx](const auto &move) {
      return std::format_to(ctx.out(), "{}", move);
    });
  }
};
