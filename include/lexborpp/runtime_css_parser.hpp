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

// Max=32 gives ~3KB stack. セレクタ文字列の長さは最大 256 文字です。
// 超過した場合はエラーを返します。
[[nodiscard]] inline auto parse_runtime_selector_auto(
  std::string_view input) noexcept -> std::expected<selector_spec<32>, std::errc> {
  if (input.size() > 256) return std::unexpected(std::errc::invalid_argument);
  return parse_runtime_selector<32>(input);
}

}  // namespace detail
}  // namespace lexborpp

#endif  // LEXBORPP_RUNTIME_CSS_PARSER_HPP_
