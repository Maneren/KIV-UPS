#pragma once

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <utils/parse.hpp>
#include <utils/serde.hpp>
#include <vector>

namespace proto {

constexpr std::string_view MAGIC = "HIVE";
constexpr char SEPARATOR = ' ';
constexpr std::size_t MIN_NAME_LEN = 3;
constexpr std::size_t MAX_NAME_LEN = 32;
// Largest complete message frame, excluding the trailing newline.
constexpr std::size_t MAX_MESSAGE_SIZE = 16UZ * 1024UZ;

namespace wire {

// Printable ASCII excluding space, usable as the first and last name character.
constexpr bool is_name_edge_char(char c) { return c >= '!' && c <= '~'; }

// Printable ASCII including space, for interior name characters.
constexpr bool is_name_char(char c) { return c >= ' ' && c <= '~'; }

inline auto write_sep(auto it) { return std::format_to(it, "{}", SEPARATOR); }
inline bool read_sep(auto &ctx) { return ctx.assert_prefix(SEPARATOR); }

// Fixed two-digit prefix, used by the length-prefixed name fields.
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

inline std::optional<std::string> read_name(auto &ctx) {
  serde::DeserializationTransaction tx(ctx);
  const auto len = read_fixed2(ctx);
  if (!len.has_value() || *len < MIN_NAME_LEN || *len > MAX_NAME_LEN) {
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

// Composite codec declaration: `fields` is a tuple of member pointers in wire
// order; optional `validate(const T &)` rejects invalid values.
template <typename T> struct Schema;

template <typename T>
concept HasSchema = requires { Schema<T>::fields; };

// Keyword-only message marker (messages with fields use a Schema).
template <typename T>
concept HasKeyword = requires { T::KEYWORD; };

// Enum spelling table declaration: `value` is an array of `{text, value}`
// pairs.
template <typename E> struct KeywordTable;

template <typename E>
concept HasKeywordTable = requires { KeywordTable<E>::value; };

namespace detail {

template <typename M> struct member_pointer;

template <typename C, typename T> struct member_pointer<T C::*> {
  using class_type = C;
  using value_type = T;
};

template <typename T> struct vector_element;

template <typename T, typename A> struct vector_element<std::vector<T, A>> {
  using type = T;
};

template <typename T>
concept IsVector = requires { typename vector_element<T>::type; };

template <typename T> struct always_false : std::false_type {};

template <typename T>
using schema_fields = std::remove_cvref_t<decltype(Schema<T>::fields)>;

template <typename T, std::size_t I>
using schema_field = std::tuple_element_t<I, schema_fields<T>>;

} // namespace detail

template <typename T, typename It> It write_value(const T &value, It it);

template <typename T> std::optional<T> read_value(auto &ctx);

template <typename T, typename It, std::size_t... I>
It write_fields(const T &obj, It it, std::index_sequence<I...> /*unused*/) {
  auto write_one = [&]<std::size_t Index> {
    if constexpr (HasKeyword<T> || Index > 0) {
      it = write_sep(it);
    }
    constexpr auto member = std::get<Index>(Schema<T>::fields);
    it = write_value(obj.*member, it);
  };
  (write_one.template operator()<I>(), ...);
  return it;
}

template <typename T, std::size_t... I>
std::optional<T> read_fields(auto &ctx, std::index_sequence<I...> /*unused*/) {
  static_assert(std::default_initializable<T>);
  T out{};
  auto read_one = [&]<std::size_t Index> -> bool {
    if constexpr (HasKeyword<T> || Index > 0) {
      if (!read_sep(ctx)) {
        return false;
      }
    }
    using Field = detail::schema_field<T, Index>;
    using Value = detail::member_pointer<Field>::value_type;
    auto value = read_value<Value>(ctx);
    if (!value.has_value()) {
      return false;
    }
    out.*std::get<Index>(Schema<T>::fields) = std::move(*value);
    return true;
  };
  if (!(read_one.template operator()<I>() && ...)) {
    return std::nullopt;
  }
  return out;
}

template <typename T> std::optional<T> read_schema(auto &ctx) {
  auto result = read_fields<T>(
    ctx, std::make_index_sequence<std::tuple_size_v<detail::schema_fields<T>>>{}
  );
  if constexpr (requires(const T &value) { Schema<T>::validate(value); }) {
    if (result.has_value() && !Schema<T>::validate(*result)) {
      return std::nullopt;
    }
  }
  return result;
}

template <typename T, typename It> It write_value(const T &value, It it) {
  if constexpr (HasKeyword<T>) {
    it = std::format_to(it, "{}", T::KEYWORD);
  }
  if constexpr (HasSchema<T>) {
    it = write_fields(
      value,
      it,
      std::make_index_sequence<std::tuple_size_v<detail::schema_fields<T>>>{}
    );
  } else if constexpr (HasKeyword<T>) {
    // Keyword-only message.
  } else if constexpr (std::integral<T>) {
    it = write_number(value, it);
  } else if constexpr (std::same_as<T, std::string>) {
    it = write_name(value, it);
  } else if constexpr (HasKeywordTable<T>) {
    it = serde::write_keyword(value, it, KeywordTable<T>::value);
  } else if constexpr (detail::IsVector<T>) {
    using Element = detail::vector_element<T>::type;
    it = write_number(value.size(), it);
    for (const auto &element : value) {
      it = write_sep(it);
      it = write_value<Element>(element, it);
    }
  } else {
    static_assert(detail::always_false<T>::value, "No wire codec for type");
  }
  return it;
}

template <typename T> std::optional<T> read_value(auto &ctx) {
  serde::DeserializationTransaction tx(ctx);
  std::optional<T> result;

  if constexpr (HasKeyword<T>) {
    if (!ctx.assert_prefix(T::KEYWORD)) {
      return std::nullopt;
    }
  }

  if constexpr (HasSchema<T>) {
    result = read_schema<T>(ctx);
  } else if constexpr (HasKeyword<T>) {
    result = T{};
  } else if constexpr (std::integral<T>) {
    result = read_number<T>(ctx);
  } else if constexpr (std::same_as<T, std::string>) {
    result = read_name(ctx);
  } else if constexpr (HasKeywordTable<T>) {
    result = serde::read_keyword<T>(ctx, KeywordTable<T>::value);
  } else if constexpr (detail::IsVector<T>) {
    using Element = detail::vector_element<T>::type;
    auto count = read_number<std::size_t>(ctx);
    if (!count.has_value()) {
      return std::nullopt;
    }
    T out;
    out.reserve(std::min(*count, ctx.size()));
    for (std::size_t i = 0; i < *count; ++i) {
      if (!read_sep(ctx)) {
        return std::nullopt;
      }
      auto element = read_value<Element>(ctx);
      if (!element.has_value()) {
        return std::nullopt;
      }
      out.push_back(std::move(*element));
    }
    result = std::move(out);
  } else {
    static_assert(detail::always_false<T>::value, "No wire codec for type");
  }

  if (!result.has_value()) {
    return std::nullopt;
  }
  tx.commit();
  return result;
}

} // namespace wire
} // namespace proto

namespace serde {

// Wire types opt into serde through a schema, keyword table, or message
// keyword.
template <typename T, typename O, typename C>
  requires(
    proto::wire::HasSchema<T> || proto::wire::HasKeyword<T> ||
    proto::wire::HasKeywordTable<T>
  )
struct serializer<T, O, C> {
  static auto serialize_to(const T &value, auto &ctx) {
    return proto::wire::write_value(value, ctx.out());
  }
};

template <typename T, typename C>
  requires(
    proto::wire::HasSchema<T> || proto::wire::HasKeyword<T> ||
    proto::wire::HasKeywordTable<T>
  )
struct deserializer<T, C> {
  static std::optional<T> deserialize(auto &ctx) {
    return proto::wire::read_value<T>(ctx);
  }
};

} // namespace serde
