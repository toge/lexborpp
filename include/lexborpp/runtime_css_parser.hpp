#ifndef LEXBORPP_RUNTIME_CSS_PARSER_HPP_
#define LEXBORPP_RUNTIME_CSS_PARSER_HPP_

#include <cstddef>
#include <expected>
#include <string_view>
#include <system_error>
#include <utility>

#include "lexbor/dom/dom.h"
#include "lexborpp/core.hpp"
#include "lexborpp/nttp_parser.hpp"

namespace lexborpp {
namespace detail {

// --- Flat spec reuse (same as NTTP) ---
// Runtime now reuses the flat selector_spec<Max> from nttp_parser.hpp.
// Old triple-nested array<array<array<...>>> (137KB) is gone -> ~3KB for Max=32.
template <std::size_t Max>
using runtime_selector_spec = selector_spec<Max>;

// Keep legacy aliases for external code that may have used detail::runtime_simple_spec
using runtime_simple_spec = selector_simple_spec;
template <std::size_t Max>
using runtime_compound_spec = selector_compound_info;
template <std::size_t Max>
using runtime_group_spec = selector_group_info;

// --- Runtime parsing wrapper (shared parser is defined in nttp_parser.hpp) ---

template <std::size_t Max>
[[nodiscard]] constexpr auto parse_runtime_selector(
  std::string_view input) noexcept -> std::expected<selector_spec<Max>, std::errc> {
  auto parsed = parse_selector_spec_impl<Max>(input);
  if (!parsed.ok) {
    return std::unexpected(std::errc::invalid_argument);
  }
  return std::move(parsed.spec);
}

// Convenience; Max=32 gives ~3KB stack, Max=12 was 137KB via triple nesting.
// セレクタ文字列の長さは最大 256 文字です。超過した場合はエラーを返します。
[[nodiscard]] inline auto parse_runtime_selector_auto(
  std::string_view input) noexcept -> std::expected<selector_spec<32>, std::errc> {
  if (input.size() > 256) return std::unexpected(std::errc::invalid_argument);
  return parse_runtime_selector<32>(input);
}

// Legacy alias for code that used runtime_selector_spec<12>
template <std::size_t Max>
constexpr auto parse_runtime_selector_legacy(std::string_view input) noexcept -> runtime_selector_spec<Max> {
  auto result = parse_runtime_selector<Max>(input);
  if (!result) return {};
  return *result;
}

}  // namespace detail
}  // namespace lexborpp

#endif  // LEXBORPP_RUNTIME_CSS_PARSER_HPP_
