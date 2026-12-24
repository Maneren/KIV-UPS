#pragma once

#include <algorithm>
#include <concepts>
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
constexpr std::size_t MAX_NICK_LEN = 16;
constexpr std::size_t MAX_LOBBY_LEN = 32;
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

inline std::optional<std::string>
read_name(auto &ctx, std::size_t max_len = MAX_NICK_LEN) {
  serde::DeserializationTransaction tx(ctx);
  const auto len = read_fixed2(ctx);
  if (!len.has_value() || *len < MIN_NAME_LEN || *len > max_len) {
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

template <typename T> struct Schema;

template <typename T>
concept HasSchema = requires { typename Schema<T>::fields; };

template <typename T>
concept HasKeyword = requires { T::KEYWORD; };

template <typename E> struct KeywordTable;

template <typename E>
concept HasKeywordTable = requires { KeywordTable<E>::value; };

namespace detail {

template <typename M> struct member_pointer;

template <typename C, typename T> struct member_pointer<T C::*> {
  using class_type = C;
  using value_type = T;
};

template <typename T> struct is_vector : std::false_type {};

template <typename T, typename A>
struct is_vector<std::vector<T, A>> : std::true_type {
  using element_type = T;
};

template <typename T> constexpr bool is_vector_v = is_vector<T>::value;

template <typename T> struct vector_element;

template <typename T, typename A> struct vector_element<std::vector<T, A>> {
  using type = T;
};

template <typename T> struct always_false : std::false_type {};

template <typename F> struct is_name_field : std::false_type {};

} // namespace detail

template <auto Member> struct MemberField {
  using member = detail::member_pointer<decltype(Member)>;
  using class_type = typename member::class_type;
  using value_type = typename member::value_type;
  static constexpr auto member_ptr = Member;
};

template <auto Member, std::size_t MaxLen> struct NameField {
  using member = detail::member_pointer<decltype(Member)>;
  using class_type = typename member::class_type;
  using value_type = std::string;
  static constexpr auto member_ptr = Member;
  static constexpr std::size_t max_len = MaxLen;
};

template <auto Member, std::size_t MaxLen>
struct detail::is_name_field<NameField<Member, MaxLen>> : std::true_type {};

template <typename T, typename It> It write_value(const T &value, It it);

template <typename T> std::optional<T> read_value(auto &ctx);

template <typename Field> auto write_member(const auto &obj, auto it) {
  const auto &value = obj.*(Field::member_ptr);
  if constexpr (detail::is_name_field<Field>::value) {
    return write_name(value, it);
  } else {
    return write_value(value, it);
  }
}

template <typename Field>
std::optional<typename Field::value_type> read_member(auto &ctx) {
  if constexpr (detail::is_name_field<Field>::value) {
    return read_name(ctx, Field::max_len);
  } else {
    return read_value<typename Field::value_type>(ctx);
  }
}

template <typename T, typename It, std::size_t... I>
It write_fields(const T &obj, It it, std::index_sequence<I...>) {
  using Fields = typename Schema<T>::fields;
  auto write_one = [&]<std::size_t Index>() {
    if constexpr (HasKeyword<T> || Index > 0) {
      it = write_sep(it);
    }
    using Field = std::tuple_element_t<Index, Fields>;
    it = write_member<Field>(obj, it);
  };
  (write_one.template operator()<I>(), ...);
  return it;
}

template <typename T, std::size_t... I>
std::optional<T> read_fields(auto &ctx, std::index_sequence<I...>) {
  static_assert(std::default_initializable<T>);
  T out{};
  auto read_one = [&]<std::size_t Index>() -> bool {
    if constexpr (HasKeyword<T> || Index > 0) {
      if (!read_sep(ctx)) {
        return false;
      }
    }
    using Field = std::tuple_element_t<Index, typename Schema<T>::fields>;
    auto value = read_member<Field>(ctx);
    if (!value.has_value()) {
      return false;
    }
    out.*(Field::member_ptr) = std::move(*value);
    return true;
  };
  if (!(read_one.template operator()<I>() && ...)) {
    return std::nullopt;
  }
  return out;
}

template <typename T, typename It> It write_value(const T &value, It it) {
  if constexpr (HasKeyword<T>) {
    it = std::format_to(it, "{}", T::KEYWORD);
  }
  if constexpr (HasSchema<T>) {
    it = write_fields(
      value,
      it,
      std::make_index_sequence<std::tuple_size_v<typename Schema<T>::fields>>{}
    );
  } else if constexpr (HasKeyword<T>) {
    // Keyword-only message.
  } else if constexpr (std::integral<T>) {
    it = write_number(value, it);
  } else if constexpr (HasKeywordTable<T>) {
    it = serde::write_keyword(value, it, KeywordTable<T>::value);
  } else if constexpr (detail::is_vector_v<T>) {
    using Element = typename detail::vector_element<T>::type;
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
    result = read_fields<T>(
      ctx,
      std::make_index_sequence<std::tuple_size_v<typename Schema<T>::fields>>{}
    );
  } else if constexpr (HasKeyword<T>) {
    result = T{};
  } else if constexpr (std::integral<T>) {
    result = read_number<T>(ctx);
  } else if constexpr (HasKeywordTable<T>) {
    result = serde::read_keyword<T>(ctx, KeywordTable<T>::value);
  } else if constexpr (detail::is_vector_v<T>) {
    using Element = typename detail::vector_element<T>::type;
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

template <typename T> struct SchemaSerde {
  static auto serialize_to(const T &value, auto &ctx) {
    return write_value(value, ctx.out());
  }

  static std::optional<T> deserialize(auto &ctx) { return read_value<T>(ctx); }
};

} // namespace wire
} // namespace proto
