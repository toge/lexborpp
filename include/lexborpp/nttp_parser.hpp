#ifndef LEXBORPP_NTTP_PARSER_HPP_
#define LEXBORPP_NTTP_PARSER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <string_view>
#include <utility>

#include "lexbor/dom/dom.h"
#include "lexbor/css/css.h"

// is_non_element_node 等 core.hpp の DOM ヘルパを使用するため、
// 単独 include でも完結するように取り込む。
#include "lexborpp/config.hpp"
#include "lexborpp/core.hpp"
#include "lexborpp/tag_name.hpp"

namespace lexborpp {

namespace detail {

/**
 * @brief 文字列を非型テンプレートパラメータとして渡すためのヘルパーです。
 *
 * C++20 以降、構造体は NTTP として使用できます。
 */
template <std::size_t N>
struct fixed_string {
  char data[N]{};

  /**
   * @brief 文字列リテラルから fixed_string を構築します。
   *
  * @param str 元となる文字列リテラルです。
   */
  constexpr fixed_string(char const (&str)[N]) noexcept {
    std::copy_n(str, N, data);
  }

  /**
   * @brief 末尾のヌル文字を除いた文字列ビューを返します。
   *
  * @return std::string_view 保持中の文字列ビューを返します。
   */
  constexpr auto view() const noexcept -> std::string_view { return {data, N - 1}; }

  /**
   * @brief ほかの fixed_string と内容が同じか比較します。
   *
   * @param rhs 比較対象です。
   * @return bool 内容が一致する場合に true を返します。
   */
  constexpr auto operator==(fixed_string const& rhs) const noexcept -> bool = default;
};

/**
 * @brief CSS セレクタ間の結合方法を表します。
 */
enum class selector_combinator {
  descendant,
  child,
  adjacent_sibling,
  following_sibling,
};

/**
 * @brief 単一 selector の種類を表します。
 */
enum class selector_simple_kind {
  universal,
  type,
  id,
  class_name,
  attribute,
};

/**
 * @brief 属性 selector の比較方法を表します。
 */
enum class selector_attribute_match {
  exists,
  equals,
  includes,
  dash,
  prefix,
  suffix,
  substring,
};

/**
 * @brief CSS 解析で使用する空白判定を行います。
 */
constexpr auto is_space(char const c) noexcept -> bool {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

/**
 * @brief selector 名称の終端文字を判定します。
 */
constexpr auto is_name_terminator(char const c) noexcept -> bool {
  return c == '\0' || is_space(c) || c == ',' || c == '>' || c == '+' || c == '~' ||
         c == '[' || c == ']' || c == '#' || c == '.' || c == ':' || c == '(' || c == ')' ||
         c == '"' || c == '\'' || c == '=' || c == '|' || c == '^' || c == '$' || c == '*' ||
         c == '!';
}

/**
 * @brief ASCII 大文字小文字を無視して文字列を比較します。
 */
constexpr auto iequals(std::string_view lhs, std::string_view rhs) noexcept -> bool {
  if (lhs.size() != rhs.size()) {
    return false;
  }

  for (auto const index : std::views::iota(std::size_t{0}, lhs.size())) {
    if (ascii_lower(lhs[index]) != ascii_lower(rhs[index])) {
      return false;
    }
  }
  return true;
}
// Tag id lookup for type selector optimization (case-insensitive) — ponytail: 1 integer compare beats iequals
// 内部 synthetic tag (#text 等) はここに含めない。SVG <text> のような動的登録タグは
// qualified name 比較へのフォールバックで一致させる。


[[nodiscard]] constexpr auto lookup_tag_id(std::string_view name) noexcept -> lxb_tag_id_t {
  auto low = std::size_t{0};
  auto high = kTagNameEntries.size();
  while (low < high) {
    auto const mid = low + (high - low) / 2;
    auto const comparison = compare_tag_name_ci(name, kTagNameEntries[mid].name);
    if (comparison == 0) {
      return kTagNameEntries[mid].id;
    }
    if (comparison < 0) {
      high = mid;
    } else {
      low = mid + 1;
    }
  }
  return LXB_TAG__UNDEF;
}


/**
 * @brief 入力文字列の空白を読み飛ばします。
 */
constexpr auto skip_spaces(std::string_view input, std::size_t& pos) noexcept -> void {
  while (pos < input.size() && is_space(input[pos])) {
    ++pos;
  }
}

/**
 * @brief selector 内でデコード済み文字列の位置を保持します。
 */
struct selector_string_ref {
  std::size_t offset{};
  std::size_t length{};
};

/**
 * @brief 単一 selector の解析結果を保持します。
 */
struct selector_simple_spec {
  selector_simple_kind kind{selector_simple_kind::universal};
  selector_string_ref name{};
  selector_string_ref value{};
  selector_attribute_match attribute_match{selector_attribute_match::exists};
  lxb_tag_id_t tag_id{LXB_TAG__UNDEF}; // for type kind: resolved tag id, else UNDEF
};

/**
 * @brief フラット配列中の compound selector の範囲を保持します。
 */
struct selector_compound_info {
  std::size_t simple_start{};
  std::size_t simple_count{};
  selector_combinator relation{selector_combinator::descendant};
};

/**
 * @brief フラット配列中の selector group の範囲を保持します。
 */
struct selector_group_info {
  std::size_t compound_start{};
  std::size_t compound_count{};
};

/**
 * @brief selector 全体の解析結果をフラット配列で保持します。
 *
 * groups → compounds → simples の三段階をフラットにし、
 * 各 group/compound が自身の子要素の範囲を offset + count で参照します。
 * これにより O(N³) の compile-time メモリ消費を O(N) に抑えます。
 */
template <std::size_t Max>
struct selector_spec {
  // NTTP は文字数、runtime は simple/compound/group 数 (最大 selector 256 バイト) を Max に渡す。
  // エスケープのデコードで最大 1.5 倍程度に増えるため、余裕を持たせる。
  static constexpr std::size_t decoded_capacity = Max * 2 > 512 ? Max * 2 : 512;

  std::array<selector_simple_spec, Max> simples{};
  std::size_t simple_count{};
  std::array<selector_compound_info, Max> compounds{};
  std::size_t compound_count{};
  std::array<selector_group_info, Max> groups{};
  std::size_t group_count{};
  std::array<char, decoded_capacity> decoded{};
  std::size_t decoded_size{};
};

template <std::size_t Max>
[[nodiscard]] constexpr auto decoded_view(
  selector_spec<Max> const& spec,
  selector_string_ref const ref) noexcept -> std::string_view {
  return {spec.decoded.data() + ref.offset, ref.length};
}

/**
 * @brief 右端 compound の一意な id を高速検索するための情報です。
 */
struct selector_id_prefilter {
  std::string_view value{};
  std::size_t compound_idx{}; // index within group (0-based)
  std::size_t group_idx{};
  bool found{false};
  bool is_last{false};
};

template <std::size_t Max>
[[nodiscard]] constexpr auto get_id_prefilter(
  selector_spec<Max> const& spec) noexcept -> selector_id_prefilter {
  if (spec.group_count != 1) return {};
  auto const& g = spec.groups[0];
  for (auto ci = g.compound_count; ci-- > 0; ) {
    auto const cidx = g.compound_start + ci;
    auto const& c = spec.compounds[cidx];
    for (auto si = std::size_t{0}; si < c.simple_count; ++si) {
      auto const& s = spec.simples[c.simple_start + si];
      if (s.kind == selector_simple_kind::id) {
        return {decoded_view(spec, s.value), ci, 0, true,
                ci == g.compound_count - 1};
      }
    }
  }
  return {};
}

constexpr auto is_css_newline(char const c) noexcept -> bool {
  return c == '\n' || c == '\r' || c == '\f';
}

constexpr auto is_ident_start_char(char const c) noexcept -> bool {
  auto const uc = static_cast<unsigned char>(c);
  return (uc >= 'a' && uc <= 'z') || (uc >= 'A' && uc <= 'Z') ||
         uc == '_' || uc >= 0x80;
}

constexpr auto is_ident_char(char const c) noexcept -> bool {
  return is_ident_start_char(c) || (c >= '0' && c <= '9') || c == '-';
}

constexpr auto is_valid_escape_start(
  std::string_view const input, std::size_t const pos) noexcept -> bool {
  return pos < input.size() && input[pos] == '\\' &&
         pos + 1 < input.size() && !is_css_newline(input[pos + 1]);
}

constexpr auto can_start_identifier(
  std::string_view const input, std::size_t const pos) noexcept -> bool {
  if (pos >= input.size()) {
    return false;
  }
  auto const c = input[pos];
  if (c == '-') {
    auto const next = pos + 1;
    if (next >= input.size()) {
      return false;
    }
    return input[next] == '-' || is_ident_start_char(input[next]) ||
           is_valid_escape_start(input, next);
  }
  return is_ident_start_char(c) || is_valid_escape_start(input, pos);
}

constexpr auto is_hex_digit(char const c) noexcept -> bool {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr auto hex_digit_value(char const c) noexcept -> std::uint32_t {
  if (c >= '0' && c <= '9') return static_cast<std::uint32_t>(c - '0');
  if (c >= 'a' && c <= 'f') return static_cast<std::uint32_t>(c - 'a' + 10);
  return static_cast<std::uint32_t>(c - 'A' + 10);
}

constexpr auto append_utf8_code_point(
  char* const out, std::size_t const capacity, std::size_t& length,
  std::uint32_t const code_point) noexcept -> bool {
  auto const needed = code_point <= 0x7F ? std::size_t{1}
                    : code_point <= 0x7FF ? std::size_t{2}
                    : code_point <= 0xFFFF ? std::size_t{3}
                    : std::size_t{4};
  if (length > capacity || capacity - length < needed) {
    return false;
  }
  if (needed == 1) {
    out[length++] = static_cast<char>(code_point);
  } else if (needed == 2) {
    out[length++] = static_cast<char>(0xC0 | (code_point >> 6));
    out[length++] = static_cast<char>(0x80 | (code_point & 0x3F));
  } else if (needed == 3) {
    out[length++] = static_cast<char>(0xE0 | (code_point >> 12));
    out[length++] = static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
    out[length++] = static_cast<char>(0x80 | (code_point & 0x3F));
  } else {
    out[length++] = static_cast<char>(0xF0 | (code_point >> 18));
    out[length++] = static_cast<char>(0x80 | ((code_point >> 12) & 0x3F));
    out[length++] = static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
    out[length++] = static_cast<char>(0x80 | (code_point & 0x3F));
  }
  return true;
}

constexpr auto decode_css_escape(
  std::string_view const input, std::size_t& pos,
  char* const out, std::size_t const capacity, std::size_t& out_length,
  bool const allow_line_continuation) noexcept -> bool {
  if (pos >= input.size() || input[pos] != '\\') {
    return false;
  }
  auto const next = pos + 1;
  if (next >= input.size()) {
    return false;
  }
  if (is_css_newline(input[next])) {
    if (!allow_line_continuation) {
      return false;
    }
    pos = next + 1;
    if (input[next] == '\r' && pos < input.size() && input[pos] == '\n') {
      ++pos;
    }
    return true;
  }
  if (is_hex_digit(input[next])) {
    auto code_point = std::uint32_t{0};
    auto digits = 0;
    pos = next;
    while (pos < input.size() && digits < 6 && is_hex_digit(input[pos])) {
      code_point = code_point * 16 + hex_digit_value(input[pos]);
      ++pos;
      ++digits;
    }
    if (pos < input.size() && is_space(input[pos])) {
      if (input[pos] == '\r' && pos + 1 < input.size() && input[pos + 1] == '\n') {
        pos += 2;
      } else {
        ++pos;
      }
    }
    if (code_point == 0 || (code_point >= 0xD800 && code_point <= 0xDFFF) ||
        code_point > 0x10FFFF) {
      code_point = 0xFFFD;
    }
    return append_utf8_code_point(out, capacity, out_length, code_point);
  }
  if (out_length >= capacity) {
    return false;
  }
  out[out_length++] = input[next];
  pos = next + 1;
  return true;
}

/**
 * @brief CSS 識別子を読み取り、エスケープをデコードして spec の領域へ保存します。
 */
template <std::size_t Max>
constexpr auto parse_name_decoded(
  std::string_view const input, std::size_t& pos,
  selector_spec<Max>& spec, selector_string_ref& out) noexcept -> bool {
  if (!can_start_identifier(input, pos)) {
    return false;
  }
  auto const start = spec.decoded_size;
  auto const capacity = spec.decoded.size() - start;
  auto length = std::size_t{0};
  while (pos < input.size()) {
    if (input[pos] == '\\') {
      if (!decode_css_escape(input, pos, spec.decoded.data() + start,
                             capacity, length, false)) {
        return false;
      }
      continue;
    }
    if (!is_ident_char(input[pos])) {
      break;
    }
    if (length >= capacity) {
      return false;
    }
    spec.decoded[start + length++] = input[pos++];
  }
  spec.decoded_size = start + length;
  out = {start, length};
  return true;
}

/**
 * @brief CSS 引用符付き文字列を読み取り、エスケープをデコードして spec の領域へ保存します。
 *
 * 空文字列（`[attr=""]`）も有効な値として許容します。
 * 未終端の引用符や未エスケープの改行は不正な selector とみなします。
 */
template <std::size_t Max>
constexpr auto parse_quoted_value_decoded(
  std::string_view const input, std::size_t& pos,
  selector_spec<Max>& spec, selector_string_ref& out) noexcept -> bool {
  if (pos >= input.size() || (input[pos] != '"' && input[pos] != '\'')) {
    return false;
  }
  auto const quote = input[pos++];
  auto const start = spec.decoded_size;
  auto const capacity = spec.decoded.size() - start;
  auto length = std::size_t{0};
  while (pos < input.size()) {
    auto const c = input[pos];
    if (c == quote) {
      ++pos;
      spec.decoded_size = start + length;
      out = {start, length};
      return true;
    }
    if (c == '\\') {
      if (!decode_css_escape(input, pos, spec.decoded.data() + start,
                             capacity, length, true)) {
        return false;
      }
      continue;
    }
    if (is_css_newline(c)) {
      return false;
    }
    if (length >= capacity) {
      return false;
    }
    spec.decoded[start + length++] = c;
    ++pos;
  }
  return false;
}

/**
 * @brief 要素ノードの qualified name を文字列として取得します。
 */
[[nodiscard]] constexpr auto node_qualified_name(lxb_dom_node_t const* node) noexcept -> std::string_view {
  if (node == nullptr || is_non_element_node(node)) {
    return {};
  }

  auto len = size_t{};
  auto* const data = lxb_dom_element_qualified_name(lxb_dom_interface_element(const_cast<lxb_dom_node_t*>(node)), &len);
  if (data == nullptr) {
    return {};
  }

  return {reinterpret_cast<const char*>(data), len};
}

/**
 * @brief 直前の要素兄弟を返します。
 */
[[nodiscard]] constexpr auto prev_element_sibling(lxb_dom_node_t const* node) noexcept -> lxb_dom_node_t* {
  if (node == nullptr) {
    return nullptr;
  }

  for (auto* prev = lxb_dom_node_prev(const_cast<lxb_dom_node_t*>(node)); prev != nullptr; prev = lxb_dom_node_prev(prev)) {
    if (not is_non_element_node(prev)) {
      return prev;
    }
  }
  return nullptr;
}

/**
 * @brief `candidate` が `scope` 自身または `scope` の子孫かを判定します。
 */
[[nodiscard]] constexpr auto is_descendant_of(lxb_dom_node_t const* candidate, lxb_dom_node_t const* scope) noexcept -> bool {
  for (auto* n = const_cast<lxb_dom_node_t*>(candidate); n != nullptr; n = n->parent) {
    if (n == scope) {
      return true;
    }
  }
  return false;
}

/**
 * @brief 最も近い親要素ノードを返します。
 *
 * @param node 対象ノードです。
 * @return lxb_dom_node_t* 親要素ノードを返します。存在しない場合は nullptr を返します。
 */
[[nodiscard]] constexpr auto parent_element(lxb_dom_node_t const* node) noexcept -> lxb_dom_node_t* {
  if (node == nullptr) {
    return nullptr;
  }

  auto* parent = const_cast<lxb_dom_node_t*>(node)->parent;
  while (parent != nullptr && is_non_element_node(parent)) {
    parent = parent->parent;
  }
  return parent;
}

/**
 * @brief 属性 selector の条件を DOM 属性値に対して評価します。
 */
[[nodiscard]] constexpr auto match_attribute(
  std::string_view attr_value,
  std::string_view expected,
  selector_attribute_match match) noexcept -> bool {
  switch (match) {
  case selector_attribute_match::exists:
    return true;
  case selector_attribute_match::equals:
    return attr_value == expected;
  case selector_attribute_match::includes:
    if (expected.empty() || expected.find_first_of(" \t\n\r\f") != std::string_view::npos) {
      return false;
    }
    for (auto start = attr_value.find_first_not_of(" \t\n\r\f"); start != std::string_view::npos; ) {
      auto const end = attr_value.find_first_of(" \t\n\r\f", start);
      auto const length = end == std::string_view::npos ? attr_value.size() - start : end - start;
      if (attr_value.substr(start, length) == expected) {
        return true;
      }
      start = attr_value.find_first_not_of(" \t\n\r\f", end);
    }
    return false;
  case selector_attribute_match::dash:
    return attr_value == expected || (attr_value.size() > expected.size() &&
      attr_value.starts_with(expected) && attr_value[expected.size()] == '-');
  case selector_attribute_match::prefix:
    // CSS 仕様: 空の期待値は何にも一致しない。
    return !expected.empty() && attr_value.starts_with(expected);
  case selector_attribute_match::suffix:
    return !expected.empty() && attr_value.ends_with(expected);
  case selector_attribute_match::substring:
    return !expected.empty() && attr_value.find(expected) != std::string_view::npos;
  }

  return false;
}

/**
 * @brief 1 つの simple selector が始まる位置かを判定します。
 */
[[nodiscard]] constexpr auto is_simple_selector_start(char const c) noexcept -> bool {
  return c == '*' || c == '#' || c == '.' || c == '[' || c == ':' ||
         (!is_name_terminator(c) && c != '>');
}

// --- Simple selector matching helpers (shared by NTTP and runtime) ---
[[nodiscard]] inline auto match_tag_id_selector(
  lxb_dom_node_t const* node, lxb_tag_id_t const tag_id) noexcept -> bool {
  return lxb_dom_node_tag_id(const_cast<lxb_dom_node_t*>(node)) == tag_id;
}

[[nodiscard]] inline auto match_type_name_selector(
  lxb_dom_node_t const* node, std::string_view const name) noexcept -> bool {
  return iequals(node_qualified_name(node), name);
}

[[nodiscard]] inline auto match_id_selector(
  lxb_dom_node_t const* node, std::string_view const id) noexcept -> bool {
  return get_attr_value(node, "id") == id;
}

[[nodiscard]] inline auto match_class_selector(
  lxb_dom_node_t const* node, std::string_view const class_name) noexcept -> bool {
  return has_class(node, class_name);
}

[[nodiscard]] inline auto match_attribute_selector(
  lxb_dom_node_t const* node,
  std::string_view const name,
  std::string_view const value,
  selector_attribute_match const match) noexcept -> bool {
  auto const attr_value = get_attr_value(node, name);
  if (not attr_value.has_value()) {
    return false;
  }
  return match_attribute(*attr_value, value, match);
}

template <std::size_t Max>
[[nodiscard]] inline auto match_simple_selector(
  lxb_dom_node_t const* node,
  selector_spec<Max> const& spec,
  selector_simple_spec const& simple) noexcept -> bool {
  if (simple.kind == selector_simple_kind::universal) {
    return not is_non_element_node(node);
  }
  if (node == nullptr || is_non_element_node(node)) return false;
  switch (simple.kind) {
  case selector_simple_kind::type:
    if (simple.tag_id != LXB_TAG__UNDEF) {
      return match_tag_id_selector(node, simple.tag_id);
    }
    return match_type_name_selector(node, decoded_view(spec, simple.value));
  case selector_simple_kind::id:
    return match_id_selector(node, decoded_view(spec, simple.value));
  case selector_simple_kind::class_name:
    return match_class_selector(node, decoded_view(spec, simple.value));
  case selector_simple_kind::attribute:
    return match_attribute_selector(
      node,
      decoded_view(spec, simple.name),
      decoded_view(spec, simple.value),
      simple.attribute_match);
  case selector_simple_kind::universal:
    return true;
  }
  return false;
}

/**
 * @brief selector パーサーの成功可否と解析結果を保持します。
 */
template <std::size_t Max>
struct selector_parse_result {
  selector_spec<Max> spec{};
  bool ok{false};
};

/**
 * @brief compound selector 1 個分の simple selector を解析します。
 *
 * NTTP / runtime 共通のパース処理です。失敗時は false を返し、例外は投げません。
 */
template <std::size_t Max>
constexpr auto parse_simple_selector_impl(
  std::string_view input,
  std::size_t& pos,
  selector_spec<Max>& result) noexcept -> bool {
  auto append = [&](auto&& simple) -> bool {
    if (result.simple_count >= result.simples.size()) return false;
    result.simples[result.simple_count++] = std::forward<decltype(simple)>(simple);
    return true;
  };

  if (pos >= input.size()) return false;

  if (input[pos] == '*') {
    ++pos;
    return append(selector_simple_spec{.kind = selector_simple_kind::universal});
  }

  if (input[pos] == '#') {
    ++pos;
    auto value = selector_string_ref{};
    if (!parse_name_decoded(input, pos, result, value) || value.length == 0) return false;
    return append(selector_simple_spec{.kind = selector_simple_kind::id, .value = value});
  }

  if (input[pos] == '.') {
    ++pos;
    auto value = selector_string_ref{};
    if (!parse_name_decoded(input, pos, result, value) || value.length == 0) return false;
    return append(selector_simple_spec{.kind = selector_simple_kind::class_name, .value = value});
  }

  if (input[pos] == '[') {
    ++pos;
    skip_spaces(input, pos);
    auto name = selector_string_ref{};
    if (!parse_name_decoded(input, pos, result, name) || name.length == 0) return false;
    // HTML の属性名は ASCII 大文字小文字を区別しないため、比較用に小文字へ正規化する。
    for (auto i = name.offset; i < name.offset + name.length; ++i) {
      result.decoded[i] = ascii_lower(result.decoded[i]);
    }
    skip_spaces(input, pos);

    auto match = selector_attribute_match::exists;
    auto value = selector_string_ref{};
    if (pos < input.size() && input[pos] != ']') {
      if (input[pos] == '=') { match = selector_attribute_match::equals; ++pos; }
      else if (pos + 1 < input.size() && input[pos + 1] == '=' && input[pos] == '~') { match = selector_attribute_match::includes; pos += 2; }
      else if (pos + 1 < input.size() && input[pos + 1] == '=' && input[pos] == '|') { match = selector_attribute_match::dash; pos += 2; }
      else if (pos + 1 < input.size() && input[pos + 1] == '=' && input[pos] == '^') { match = selector_attribute_match::prefix; pos += 2; }
      else if (pos + 1 < input.size() && input[pos + 1] == '=' && input[pos] == '$') { match = selector_attribute_match::suffix; pos += 2; }
      else if (pos + 1 < input.size() && input[pos + 1] == '=' && input[pos] == '*') { match = selector_attribute_match::substring; pos += 2; }
      else return false;

      skip_spaces(input, pos);
      if (pos >= input.size()) return false;

      auto was_quoted = false;
      if (input[pos] == '"' || input[pos] == '\'') {
        was_quoted = true;
        if (!parse_quoted_value_decoded(input, pos, result, value)) return false;
      } else if (!parse_name_decoded(input, pos, result, value)) {
        return false;
      }

      // 空値は引用符付きの場合のみ有効 (`[attr=""]`)。`[attr=]` は不正。
      if (value.length == 0 && not was_quoted) return false;
      skip_spaces(input, pos);
    }

    if (pos >= input.size() || input[pos] != ']') return false;
    ++pos;
    return append(selector_simple_spec{
      .kind = selector_simple_kind::attribute,
      .name = name,
      .value = value,
      .attribute_match = match});
  }

  if (input[pos] == ':') return false;

  auto value = selector_string_ref{};
  if (!parse_name_decoded(input, pos, result, value) || value.length == 0) return false;
  auto const decoded = decoded_view(result, value);
  return append(selector_simple_spec{
    .kind = selector_simple_kind::type,
    .value = value,
    .tag_id = lookup_tag_id(decoded)});
}

/**
 * @brief compound selector 内の simple selector 列を解析します。
 */
template <std::size_t Max>
constexpr auto parse_compound_elements_impl(
  std::string_view input,
  std::size_t& pos,
  selector_spec<Max>& result) noexcept -> bool {
  if (pos >= input.size()) return false;
  if (!parse_simple_selector_impl<Max>(input, pos, result)) return false;
  while (pos < input.size()) {
    if (is_space(input[pos]) || input[pos] == ',' || input[pos] == '>' ||
        input[pos] == '+' || input[pos] == '~') {
      break;
    }
    if (!is_simple_selector_start(input[pos])) return false;
    auto const simple_before = result.simple_count;
    if (!parse_simple_selector_impl<Max>(input, pos, result)) return false;
    auto const kind = result.simples[simple_before].kind;
    if (kind == selector_simple_kind::type || kind == selector_simple_kind::universal) {
      return false;
    }
  }
  return true;
}

/**
 * @brief CSS selector を NTTP / runtime 共通のフラットな spec へ解析します。
 */
template <std::size_t Max>
constexpr auto parse_selector_spec_impl(
  std::string_view input) noexcept -> selector_parse_result<Max> {
  auto parsed = selector_parse_result<Max>{};
  auto& result = parsed.spec;
  auto pos = std::size_t{0};
  skip_spaces(input, pos);
  if (pos >= input.size()) return parsed;

  while (pos < input.size()) {
    if (result.group_count >= result.groups.size()) return parsed;
    auto& group = result.groups[result.group_count];
    group.compound_start = result.compound_count;
    group.compound_count = 0;
    auto relation = selector_combinator::descendant;

    while (true) {
      if (result.compound_count >= result.compounds.size()) return parsed;
      auto& compound = result.compounds[result.compound_count];
      auto const simple_start = result.simple_count;
      compound.simple_start = simple_start;
      compound.relation = relation;
      if (!parse_compound_elements_impl<Max>(input, pos, result)) return parsed;
      compound.simple_count = result.simple_count - simple_start;
      ++result.compound_count;
      ++group.compound_count;

      skip_spaces(input, pos);
      if (pos >= input.size()) break;
      if (input[pos] == ',') {
        ++pos;
        skip_spaces(input, pos);
        if (pos >= input.size()) return parsed;
        break;
      }
      if (input[pos] == '>') {
        relation = selector_combinator::child;
        ++pos;
        skip_spaces(input, pos);
        continue;
      }
      if (input[pos] == '+') {
        relation = selector_combinator::adjacent_sibling;
        ++pos;
        skip_spaces(input, pos);
        continue;
      }
      if (input[pos] == '~') {
        relation = selector_combinator::following_sibling;
        ++pos;
        skip_spaces(input, pos);
        continue;
      }
      if (is_simple_selector_start(input[pos])) {
        relation = selector_combinator::descendant;
        continue;
      }
      return parsed;
    }

    if (group.compound_count == 0) return parsed;
    ++result.group_count;
  }

  parsed.ok = true;
  return parsed;
}

/**
 * @brief CSS セレクタ文字列をコンパイル時に解析します。
 *
 * @tparam Selector 解析対象の selector 文字列です。
 * @return auto 解析済み selector 情報を返します。
 *
 * @note 無効なセレクタは compile error になります。エラーメッセージは
 *       throw の内容を直接表示せず "not a constant expression" になります。
 */
template <detail::fixed_string Selector>
constexpr auto parse_selector_spec() {
  auto constexpr max = Selector.view().empty() ? std::size_t{1} : Selector.view().size();
  auto parsed = parse_selector_spec_impl<max>(Selector.view());
  if (!parsed.ok) {
    LEXBORPP_CONSTEVAL_FAIL(std::runtime_error{"NTTP CSS selector is invalid"});
  }
  return parsed.spec;
}
}  // namespace detail
}  // namespace lexborpp

#endif  // LEXBORPP_NTTP_PARSER_HPP_
