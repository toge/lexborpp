#ifndef LEXBORPP_RUNTIME_CSS_MATCH_HPP_
#define LEXBORPP_RUNTIME_CSS_MATCH_HPP_

#include <cstddef>
#include <expected>
#include <string_view>
#include <system_error>
#include <vector>

#include "lexbor/dom/dom.h"

#include "lexborpp/config.hpp"
#include "lexborpp/core.hpp"
#include "lexborpp/nttp_parser.hpp"
#include "lexborpp/runtime_css_parser.hpp"
#include "lexborpp/document_id_index.hpp"

namespace lexborpp {
namespace detail {

// Match all simples in a compound (AND)
template <std::size_t Max>
[[nodiscard]] inline auto match_compound_selector(
  lxb_dom_node_t const* node,
  selector_spec<Max> const& spec,
  std::size_t compound_idx) noexcept -> bool {
  if (node == nullptr || is_non_element_node(node)) return false;
  auto const& c = spec.compounds[compound_idx];
  if (c.simple_count == 0) return false;
  for (auto i = std::size_t{0}; i < c.simple_count; ++i) {
    if (!match_simple_selector(node, spec, spec.simples[c.simple_start + i])) return false;
  }
  return true;
}

// Recursive right-to-left chain matching (flat)
template <std::size_t Max>
[[nodiscard]] inline auto match_compound_chain(
  lxb_dom_node_t const* node,
  selector_spec<Max> const& spec,
  std::size_t group_idx,
  std::size_t compound_pos) noexcept -> bool {
  if (node == nullptr) return false;
  auto const& g = spec.groups[group_idx];
  if (compound_pos >= g.compound_count) return false;
  auto const compound_idx = g.compound_start + compound_pos;
  if (!match_compound_selector(node, spec, compound_idx)) return false;
  if (compound_pos == 0) return true;
  auto const relation = spec.compounds[compound_idx].relation;
  switch (relation) {
  case selector_combinator::child:
    return match_compound_chain(parent_element(node), spec, group_idx, compound_pos - 1);
  case selector_combinator::adjacent_sibling:
    return match_compound_chain(prev_element_sibling(node), spec, group_idx, compound_pos - 1);
  case selector_combinator::following_sibling:
    for (auto* prev = prev_element_sibling(node); prev != nullptr; prev = prev_element_sibling(prev)) {
      if (match_compound_chain(prev, spec, group_idx, compound_pos - 1)) return true;
    }
    return false;
  case selector_combinator::descendant:
    for (auto* anc = parent_element(node); anc != nullptr; anc = parent_element(anc)) {
      if (match_compound_chain(anc, spec, group_idx, compound_pos - 1)) return true;
    }
    return false;
  }
  return false;
}

template <std::size_t Max>
[[nodiscard]] inline auto match_selector_group(
  lxb_dom_node_t const* node,
  selector_spec<Max> const& spec,
  std::size_t group_idx) noexcept -> bool {
  auto const& g = spec.groups[group_idx];
  if (g.compound_count == 0) return false;
  return match_compound_chain(node, spec, group_idx, g.compound_count - 1);
}

template <std::size_t Max>
[[nodiscard]] inline auto match_selector_spec(
  lxb_dom_node_t const* node,
  selector_spec<Max> const& spec) noexcept -> bool {
  if (node == nullptr) return false;
  for (auto i = std::size_t{0}; i < spec.group_count; ++i) {
    if (match_selector_group(node, spec, i)) return true;
  }
  return false;
}

// --- Spec-based scan cores ---

template <std::size_t Max>
[[nodiscard]] inline auto query_selector_spec_first(
  lxb_dom_node_t const* node,
  selector_spec<Max> const& spec) noexcept -> lxb_dom_node_t* {
  if (node == nullptr) return nullptr;
  for (auto* cur : node_walker{const_cast<lxb_dom_node_t*>(node)}) {
    if (is_non_element_node(cur)) continue;
    if (match_selector_spec(cur, spec)) return cur;
  }
  return nullptr;
}

// 注意: 内部で vector を確保するため noexcept にしない。OOM は呼び出し元の
//       noexcept 境界で std::errc::not_enough_memory に変換される。
template <std::size_t Max>
[[nodiscard]] inline auto query_selector_spec_all(
  lxb_dom_node_t const* node,
  selector_spec<Max> const& spec) -> std::vector<lxb_dom_node_t*> {
  auto result = std::vector<lxb_dom_node_t*>{};
  if (node == nullptr) return result;
  result.reserve(16);
  for (auto* cur : node_walker{const_cast<lxb_dom_node_t*>(node)}) {
    if (is_non_element_node(cur)) continue;
    if (match_selector_spec(cur, spec)) result.push_back(cur);
  }
  return result;
}

// Public API: query_selector (runtime) - returns std::expected
[[nodiscard]] inline auto query_selector_runtime(
  lxb_dom_node_t const* node,
  std::string_view selector) noexcept -> std::expected<lxb_dom_node_t*, std::errc> {
  if (node == nullptr || selector.empty()) return std::unexpected(std::errc::invalid_argument);
  auto spec = parse_runtime_selector_auto(selector);
  if (!spec) return std::unexpected(spec.error());
  return query_selector_spec_first(node, *spec);
}

[[nodiscard]] inline auto query_selector_all_runtime(
  lxb_dom_node_t const* node,
  std::string_view selector) noexcept -> std::expected<std::vector<lxb_dom_node_t*>, std::errc> {
  if (node == nullptr || selector.empty()) return std::unexpected(std::errc::invalid_argument);
  auto spec = parse_runtime_selector_auto(selector);
  if (!spec) return std::unexpected(spec.error());
  return detail::with_bad_alloc_guard(
    [&]() -> std::expected<std::vector<lxb_dom_node_t*>, std::errc> {
      return query_selector_spec_all(node, *spec);
    },
    [] { return std::unexpected(std::errc::not_enough_memory); });
}



// query_selector_runtime with index
// インデックスを使うのは id が右端 compound にある場合のみ。それ以外は
// id ノードの部分木だけを見ても後続兄弟・子孫を見落とすため、通常の
// DOM 走査にフォールバックする (README の契約どおり)。
[[nodiscard]] inline auto query_selector_runtime(
  lxb_dom_node_t const* node,
  std::string_view selector,
  document_id_index const& index) noexcept -> std::expected<lxb_dom_node_t*, std::errc> {
  if (node == nullptr || selector.empty()) return std::unexpected(std::errc::invalid_argument);
  auto spec = parse_runtime_selector_auto(selector);
  if (!spec) return std::unexpected(spec.error());
  if (spec->group_count == 0) return std::unexpected(std::errc::invalid_argument);
  auto const pf = get_id_prefilter(*spec);
  if (pf.found && pf.is_last &&
      index.covers_scope(node) &&
      !index.is_ambiguous(pf.value)) {
    auto* found = index.find(pf.value);
    if (found == nullptr || !is_descendant_of(found, node)) return nullptr;
    if (match_selector_spec(found, *spec)) return found;
    return nullptr;
  }
  return query_selector_spec_first(node, *spec);
}

[[nodiscard]] inline auto query_selector_all_runtime(
  lxb_dom_node_t const* node,
  std::string_view selector,
  document_id_index const& index) noexcept -> std::expected<std::vector<lxb_dom_node_t*>, std::errc> {
  if (node == nullptr || selector.empty()) return std::unexpected(std::errc::invalid_argument);
  auto spec = parse_runtime_selector_auto(selector);
  if (!spec) return std::unexpected(spec.error());
  if (spec->group_count == 0) return std::unexpected(std::errc::invalid_argument);
  // fast path (要素 1 つ分の vector 確保) も含めて OOM を expected のエラーへ変換する。
  return detail::with_bad_alloc_guard(
    [&]() -> std::expected<std::vector<lxb_dom_node_t*>, std::errc> {
      auto const pf = get_id_prefilter(*spec);
      if (pf.found && pf.is_last &&
          index.covers_scope(node) &&
          !index.is_ambiguous(pf.value)) {
        auto* found = index.find(pf.value);
        if (found == nullptr || !is_descendant_of(found, node)) return std::vector<lxb_dom_node_t*>{};
        if (match_selector_spec(found, *spec)) return std::vector<lxb_dom_node_t*>{found};
        return std::vector<lxb_dom_node_t*>{};
      }
      return query_selector_spec_all(node, *spec);
    },
    [] { return std::unexpected(std::errc::not_enough_memory); });
}

}  // namespace detail

// --- Public runtime query API ---

[[nodiscard]] auto inline query_selector(lxb_dom_node_t const* node, std::string_view selector) noexcept -> std::expected<lxb_dom_node_t*, std::errc> {
  return detail::query_selector_runtime(node, selector);
}
[[nodiscard]] auto inline query_selector_all(lxb_dom_node_t const* node, std::string_view selector) noexcept -> std::expected<std::vector<lxb_dom_node_t*>, std::errc> {
  return detail::query_selector_all_runtime(node, selector);
}
[[nodiscard]] auto inline query_selector(
  lxb_dom_node_t const* node,
  std::string_view selector,
  document_id_index const& index) noexcept -> std::expected<lxb_dom_node_t*, std::errc> {
  return detail::query_selector_runtime(node, selector, index);
}
[[nodiscard]] auto inline query_selector_all(
  lxb_dom_node_t const* node,
  std::string_view selector,
  document_id_index const& index) noexcept -> std::expected<std::vector<lxb_dom_node_t*>, std::errc> {
  return detail::query_selector_all_runtime(node, selector, index);
}

}  // namespace lexborpp

#endif  // LEXBORPP_RUNTIME_CSS_MATCH_HPP_
