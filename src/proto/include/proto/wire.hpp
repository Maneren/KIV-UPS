#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <utils/parse.hpp>
#include <vector>

namespace proto {

constexpr std::string_view MAGIC = "HIVE";
constexpr char SEPARATOR = ' ';
constexpr std::size_t MIN_NAME_LEN = 3;
constexpr std::size_t MAX_NAME_LEN = 32;
// Largest complete message frame, excluding the trailing newline.
constexpr std::size_t MAX_MESSAGE_SIZE = 16UZ * 1024UZ;

namespace wire {

bool consume(std::string_view &input, std::string_view prefix);
bool consume(std::string_view &input, char prefix);
void write_sep(std::string &out);
bool read_sep(std::string_view &ctx);

template <std::integral T> void write_number(T value, std::string &out) {
  out += std::to_string(value);
}

template <std::integral T> std::optional<T> read_number(std::string_view &ctx) {
  const auto token = ctx.substr(0, ctx.find(SEPARATOR));
  const auto value = utils::parse_number<T>(token);
  if (!value.has_value()) {
    return std::nullopt;
  }
  ctx.remove_prefix(token.size());
  return value;
}

void write_text(std::string &out, std::string_view text);
void write_name(std::string_view name, std::string &out);
std::optional<std::string> read_name(std::string_view &ctx);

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

template <typename T, std::size_t N>
std::optional<T> read_keyword(
  std::string_view &ctx, const std::pair<std::string_view, T> (&table)[N]
) {
  for (const auto &[text, value] : table) {
    if (consume(ctx, text)) {
      return value;
    }
  }
  return std::nullopt;
}

template <typename T, std::size_t N>
void write_keyword(
  const T &value,
  std::string &out,
  const std::pair<std::string_view, T> (&table)[N]
) {
  for (const auto &[text, entry] : table) {
    if (entry == value) {
      return write_text(out, text);
    }
  }
}

template <typename T> void write_value(const T &value, std::string &out);

template <typename T> std::optional<T> read_value(std::string_view &ctx);

template <typename T, std::size_t... I>
void write_fields(
  const T &obj, std::string &out, std::index_sequence<I...> /*unused*/
) {
  const auto write_one = [&]<std::size_t Index> {
    if constexpr (HasKeyword<T> || Index > 0) {
      // Keyword messages need a separator before every field.
      write_sep(out);
    }
    constexpr auto member = std::get<Index>(Schema<T>::fields);
    write_value(obj.*member, out);
  };
  (write_one.template operator()<I>(), ...);
}

template <typename T, std::size_t... I>
std::optional<T>
read_fields(std::string_view &ctx, std::index_sequence<I...> /*unused*/) {
  static_assert(std::default_initializable<T>);
  T out{};
  const auto read_one = [&]<std::size_t Index> -> bool {
    if constexpr (HasKeyword<T> || Index > 0) {
      // Keyword messages have a separator before every field.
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

template <typename T> std::optional<T> read_schema(std::string_view &ctx) {
  auto result = read_fields<T>(
    ctx, std::make_index_sequence<std::tuple_size_v<detail::schema_fields<T>>>{}
  );
  if constexpr (requires(const T &value) { Schema<T>::validate(value); }) {
    // Reject values that violate schema-specific constraints.
    if (result.has_value() && !Schema<T>::validate(*result)) {
      return std::nullopt;
    }
  }
  return result;
}

template <typename T> void write_value(const T &value, std::string &out) {
  if constexpr (HasKeyword<T>) {
    write_text(out, T::KEYWORD);
  }
  if constexpr (HasSchema<T>) {
    write_fields(
      value,
      out,
      std::make_index_sequence<std::tuple_size_v<detail::schema_fields<T>>>{}
    );
  } else if constexpr (HasKeyword<T>) {
    // Keyword-only message.
  } else if constexpr (std::integral<T>) {
    write_number(value, out);
  } else if constexpr (std::same_as<T, std::string>) {
    write_name(value, out);
  } else if constexpr (HasKeywordTable<T>) {
    write_keyword(value, out, KeywordTable<T>::value);
  } else if constexpr (detail::IsVector<T>) {
    // Encode the count first, then each element after a separator.
    using Element = detail::vector_element<T>::type;
    write_number(value.size(), out);
    for (const auto &element : value) {
      write_sep(out);
      write_value<Element>(element, out);
    }
  } else {
    static_assert(detail::always_false<T>::value, "No wire codec for type");
  }
}

template <typename T> std::optional<T> read_value(std::string_view &ctx) {
  std::optional<T> result;

  if constexpr (HasKeyword<T>) {
    if (!consume(ctx, T::KEYWORD)) {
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
    result = read_keyword<T>(ctx, KeywordTable<T>::value);
  } else if constexpr (detail::IsVector<T>) {
    using Element = detail::vector_element<T>::type;
    auto count = read_number<std::size_t>(ctx);
    if (!count.has_value()) {
      return std::nullopt;
    }
    T out;
    // Limit pre-allocation by the remaining input to avoid huge allocations
    // from malformed messages.
    out.reserve(std::min(*count, ctx.size()));
    // Elements follow the count, each preceded by a separator.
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

  return result;
}

} // namespace wire

template <typename T> std::string serialize(const T &value) {
  std::string out;
  wire::write_value(value, out);
  return out;
}

template <typename T> std::optional<T> deserialize(std::string_view data) {
  auto result = wire::read_value<T>(data);
  if (!result.has_value() || !data.empty()) {
    return std::nullopt;
  }
  return result;
}

} // namespace proto
