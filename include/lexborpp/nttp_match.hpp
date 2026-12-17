#ifndef LEXBORPP_NTTP_MATCH_HPP_
#define LEXBORPP_NTTP_MATCH_HPP_

#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

#include "lexbor/dom/dom.h"

#include "lexborpp/core.hpp"
#include "lexborpp/nttp_parser.hpp"
#include "lexborpp/document_id_index.hpp"

namespace lexborpp {

namespace detail {

template <detail::fixed_string Selector>
inline constexpr auto compiled_selector_v = parse_selector_spec<Selector>();

// --- Compile-time specialized matching (shares simple matching helpers) ---
template <detail::fixed_string Selector, std::size_t GI, std::size_t CompoundI, std::size_t SimpleI>
[[nodiscard]] inline auto match_simple_nttp(
  lxb_dom_node_t const* node) noexcept -> bool {
  constexpr auto& spec = compiled_selector_v<Selector>;
  constexpr auto& g = spec.groups[GI];
  constexpr auto& c = spec.compounds[g.compound_start + CompoundI];
  constexpr auto& s = spec.simples[c.simple_start + SimpleI];
  using kind = selector_simple_kind;

  if constexpr (s.kind == kind::universal) {
    return not is_non_element_node(node);
  } else {
    if (node == nullptr || is_non_element_node(node)) {
      return false;
    }
    if constexpr (s.kind == kind::type) {
      if constexpr (s.tag_id != LXB_TAG__UNDEF) {
        return match_tag_id_selector(node, s.tag_id);
      } else {
        return match_type_name_selector(node, decoded_view(spec, s.value));
      }
    } else if constexpr (s.kind == kind::id) {
      return match_id_selector(node, decoded_view(spec, s.value));
    } else if constexpr (s.kind == kind::class_name) {
      return match_class_selector(node, decoded_view(spec, s.value));
    } else if constexpr (s.kind == kind::attribute) {
      return match_attribute_selector(
        node,
        decoded_view(spec, s.name),
        decoded_view(spec, s.value),
        s.attribute_match);
    }
  }
  return false;
}

template <detail::fixed_string Selector, std::size_t GI, std::size_t CompoundI, std::size_t... SimpleIs>
[[nodiscard]] inline auto match_compound_impl(
  lxb_dom_node_t const* node,
  std::index_sequence<SimpleIs...>) noexcept -> bool {
  return (... && match_simple_nttp<Selector, GI, CompoundI, SimpleIs>(node));
}

template <detail::fixed_string Selector, std::size_t GI, std::size_t CompoundI>
[[nodiscard]] inline auto match_compound_nttp(
  lxb_dom_node_t const* node) noexcept -> bool {
  constexpr auto& spec = compiled_selector_v<Selector>;
  constexpr auto& g = spec.groups[GI];
  constexpr auto& c = spec.compounds[g.compound_start + CompoundI];
  constexpr auto simple_count = c.simple_count;
  return match_compound_impl<Selector, GI, CompoundI>(
    node, std::make_index_sequence<simple_count>{});
}

template <detail::fixed_string Selector, std::size_t GI, std::size_t I = 0>
[[nodiscard]] inline auto match_compound_chain_nttp(
  lxb_dom_node_t const* node) noexcept -> bool {
  return match_compound_nttp<Selector, GI, I>(node);
}

template <detail::fixed_string Selector, std::size_t GI, std::size_t I>
  requires (I > 0)
[[nodiscard]] inline auto match_compound_chain_nttp(
  lxb_dom_node_t const* node) noexcept -> bool {
  if (not match_compound_nttp<Selector, GI, I>(node)) {
    return false;
  }

  constexpr auto& spec = compiled_selector_v<Selector>;
  constexpr auto& g = spec.groups[GI];
  constexpr auto& c = spec.compounds[g.compound_start + I];
  constexpr auto relation = c.relation;

  if constexpr (relation == selector_combinator::child) {
    return match_compound_chain_nttp<Selector, GI, I - 1>(parent_element(node));
  } else if constexpr (relation == selector_combinator::adjacent_sibling) {
    return match_compound_chain_nttp<Selector, GI, I - 1>(prev_element_sibling(node));
  } else if constexpr (relation == selector_combinator::following_sibling) {
    for (auto* prev = prev_element_sibling(node); prev != nullptr; prev = prev_element_sibling(prev)) {
      if (match_compound_chain_nttp<Selector, GI, I - 1>(prev)) {
        return true;
      }
    }
    return false;
  } else {
    for (auto* ancestor = parent_element(node); ancestor != nullptr; ancestor = parent_element(ancestor)) {
      if (match_compound_chain_nttp<Selector, GI, I - 1>(ancestor)) {
        return true;
      }
    }
    return false;
  }
}

template <detail::fixed_string Selector, std::size_t GI>
[[nodiscard]] inline auto match_group_nttp(
  lxb_dom_node_t const* node) noexcept -> bool {
  constexpr auto& g = compiled_selector_v<Selector>.groups[GI];
  constexpr auto compound_count = g.compound_count;
  if constexpr (compound_count == 0) {
    return false;
  } else {
    return match_compound_chain_nttp<Selector, GI, compound_count - 1>(node);
  }
}

template <detail::fixed_string Selector, std::size_t... GIs>
[[nodiscard]] inline auto match_all_groups_nttp(
  lxb_dom_node_t const* node,
  std::index_sequence<GIs...>) noexcept -> bool {
  return (... || match_group_nttp<Selector, GIs>(node));
}

template <detail::fixed_string Selector>
[[nodiscard]] inline auto match_selector_compiled(
  lxb_dom_node_t const* node) noexcept -> bool {
  if (node == nullptr) {
    return false;
  }
  constexpr auto group_count = compiled_selector_v<Selector>.group_count;
  return match_all_groups_nttp<Selector>(
    node, std::make_index_sequence<group_count>{});
}

// --- Query implementations (walk DOM, test each node) ---
template <detail::fixed_string Selector>
[[nodiscard]] auto inline query_selector_impl(
  lxb_dom_node_t const* node) noexcept -> lxb_dom_node_t* {
  if (node == nullptr) {
    return nullptr;
  }
  for (auto* current : node_walker{const_cast<lxb_dom_node_t*>(node)}) {
    if (is_non_element_node(current)) {
      continue;
    }
    if (match_selector_compiled<Selector>(current)) {
      return current;
    }
  }
  return nullptr;
}

template <detail::fixed_string Selector>
[[nodiscard]] auto inline query_selector_all_impl(
  lxb_dom_node_t const* node) -> std::vector<lxb_dom_node_t*> {
  auto result = std::vector<lxb_dom_node_t*>{};
  if (node == nullptr) {
    return result;
  }
  result.reserve(16);
  for (auto* current : node_walker{const_cast<lxb_dom_node_t*>(node)}) {
    if (is_non_element_node(current)) {
      continue;
    }
    if (match_selector_compiled<Selector>(current)) {
      result.push_back(current);
    }
  }
  return result;
}

// --- Query implementations with document_id_index ---
// NOTE: インデックスは構築時のスナップショットです。構築後に DOM を編集した場合、
//       結果は古いノードを指す可能性があります。検索の直前に rebuild してください。
//       インデックス fast path は id が右端 compound にある場合のみ使う。それ以外は
//       id ノードの部分木だけを走査すると後続兄弟・子孫を見落とすため、通常の
//       DOM 走査にフォールバックする (README の契約どおり)。
template <detail::fixed_string Selector>
[[nodiscard]] auto inline query_selector_impl(
  lxb_dom_node_t const* node,
  document_id_index const& index) noexcept -> lxb_dom_node_t* {
  if (node == nullptr) {
    return nullptr;
  }
  constexpr auto info = get_id_prefilter(compiled_selector_v<Selector>);
  if constexpr (info.found && info.is_last) {
    if (index.covers_scope(node) && !index.is_ambiguous(info.value)) {
      auto* found = index.find(info.value);
      if (found == nullptr || !is_descendant_of(found, node)) return nullptr;
      if (match_selector_compiled<Selector>(found)) return found;
      return nullptr;
    }
  }
  return query_selector_impl<Selector>(node);
}

template <detail::fixed_string Selector>
[[nodiscard]] auto inline query_selector_all_impl(
  lxb_dom_node_t const* node,
  document_id_index const& index) -> std::vector<lxb_dom_node_t*> {
  if (node == nullptr) {
    return {};
  }
  constexpr auto info = get_id_prefilter(compiled_selector_v<Selector>);
  if constexpr (info.found && info.is_last) {
    if (index.covers_scope(node) && !index.is_ambiguous(info.value)) {
      auto* found = index.find(info.value);
      if (found == nullptr || !is_descendant_of(found, node)) return {};
      if (match_selector_compiled<Selector>(found)) return {found};
      return {};
    }
  }
  return query_selector_all_impl<Selector>(node);
}

}  // namespace detail
}  // namespace lexborpp

#endif  // LEXBORPP_NTTP_MATCH_HPP_
