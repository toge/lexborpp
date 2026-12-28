#ifndef LEXBORPP_CORE_HPP_
#define LEXBORPP_CORE_HPP_

#include <algorithm>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "lexbor/html/parser.h"
#include "lexbor/dom/dom.h"

namespace lexborpp {
namespace detail {

constexpr auto ascii_lower_name(char const c) noexcept -> char {
  if (c >= 'A' && c <= 'Z') {
    return static_cast<char>(c - 'A' + 'a');
  }
  return c;
}

constexpr auto ascii_iequals_name(std::string_view const lhs, std::string_view const rhs) noexcept -> bool {
  if (lhs.size() != rhs.size()) {
    return false;
  }
  for (auto i = std::size_t{0}; i < lhs.size(); ++i) {
    if (ascii_lower_name(lhs[i]) != ascii_lower_name(rhs[i])) {
      return false;
    }
  }
  return true;
}

}  // namespace detail

// --- Forward Declarations & Helpers ---

/**
 * @brief テキストノードの文字列ビューを取得します。
 *
 * @param node 対象ノードです。
 * @return std::string_view テキストノードであればその内容、そうでなければ空文字列ビューを返します。
 */
[[nodiscard]] auto inline to_string(lxb_dom_node_t const* node) noexcept {
  if (node == nullptr || node->type != LXB_DOM_NODE_TYPE_TEXT) {
    return std::string_view{};
  }
  auto const data = lxb_dom_interface_character_data(const_cast<lxb_dom_node_t*>(node));
  return std::string_view{reinterpret_cast<const char*>(data->data.data), data->data.length};
}

/**
 * @brief 属性名を文字列ビューとして取得します。
 *
 * @param attr 対象属性です。
 * @return std::string_view 属性名を返します。取得できない場合は空文字列ビューを返します。
 */
[[nodiscard]] auto inline to_name_string(lxb_dom_attr_t const* attr) noexcept {
  if (attr == nullptr) {
    return std::string_view{};
  }
  auto attr_val_len  = std::size_t{};
  auto attr_val_data = lxb_dom_attr_qualified_name(const_cast<lxb_dom_attr_t*>(attr), &attr_val_len);
  if (attr_val_data == nullptr) {
    return std::string_view{};
  }
  return std::string_view{reinterpret_cast<const char*>(attr_val_data), attr_val_len};
}

/**
 * @brief 属性値を文字列ビューとして取得します。
 *
 * @param attr 対象属性です。
 * @return std::string_view 属性値を返します。取得できない場合は空文字列ビューを返します。
 */
[[nodiscard]] auto inline to_string(lxb_dom_attr_t const* attr) noexcept {
  if (attr == nullptr) {
    return std::string_view{};
  }
  auto attr_val_len  = std::size_t{};
  auto attr_val_data = lxb_dom_attr_value(const_cast<lxb_dom_attr_t*>(attr), &attr_val_len);
  if (attr_val_data == nullptr) {
    return std::string_view{};
  }
  return std::string_view{reinterpret_cast<const char*>(attr_val_data), attr_val_len};
}

/**
 * @brief ノードが要素ノード以外かを判定します。
 *
 * @param node 判定対象ノードです。
 * @return bool nullptr または要素ノード以外であれば true を返します。
 */
[[nodiscard]] auto constexpr inline is_non_element_node(lxb_dom_node_t const* node) noexcept -> bool {
  return node == nullptr || node->type != LXB_DOM_NODE_TYPE_ELEMENT;
}

/**
 * @brief ノードを要素型に変換します（キャスト）。
 *
 * 要素ノード以外 (テキスト、コメント、document など) に対しては nullptr を返します。
 */
[[nodiscard]] auto constexpr inline as_element(lxb_dom_node_t* node) noexcept -> lxb_dom_element_t* {
  if (node == nullptr || node->type != LXB_DOM_NODE_TYPE_ELEMENT) {
    return nullptr;
  }
  return lxb_dom_interface_element(node);
}

/**
 * @brief ノードを要素型（const）に変換します（キャスト）。
 *
 * 要素ノード以外に対しては nullptr を返します。
 */
[[nodiscard]] auto constexpr inline as_element(lxb_dom_node_t const* node) noexcept -> lxb_dom_element_t const* {
  if (node == nullptr || node->type != LXB_DOM_NODE_TYPE_ELEMENT) {
    return nullptr;
  }
  return reinterpret_cast<lxb_dom_element_t const*>(node);
}

// --- Walkers ---

// ボイラープレートとなるイテレータ型エイリアスを一括定義するマクロ。
#define LEXBORPP_ITERATOR_TYPEDEFS(Value)                      \
  using iterator_concept  = std::forward_iterator_tag;         \
  using iterator_category = std::forward_iterator_tag;         \
  using value_type        = Value;                             \
  using difference_type   = std::ptrdiff_t;                    \
  using pointer           = Value const*;                      \
  using reference         = Value const&;                      \
  auto operator++(int) noexcept -> iterator {                  \
    auto temp = *this; ++*this; return temp;                    \
  }                                                            \
  auto operator==(iterator const& rhs) const noexcept          \
    -> bool { return current == rhs.current; }                 \
  auto operator*() const noexcept                              \
    -> Value const& { return current; }

/**
 * @brief 指定ノード以下を深さ優先で巡回する Range View です。
 */
class node_walker : public std::ranges::view_interface<node_walker> {
public:
  using value_type = lxb_dom_node_t*;

  explicit node_walker(lxb_dom_node_t* node = nullptr) noexcept : start(node) { }

  class iterator {
  public:
    LEXBORPP_ITERATOR_TYPEDEFS(lxb_dom_node_t*)

    iterator(lxb_dom_node_t* begin_node = nullptr, lxb_dom_node_t* cur = nullptr) noexcept
      : start(begin_node), current(cur) { }

    auto operator++() noexcept -> iterator& {
      if (current == nullptr) return *this;
      if (current->first_child != nullptr) { current = current->first_child; return *this; }
      while (current != nullptr && current != start && current->next == nullptr) { current = current->parent; }
      current = (current == start || current == nullptr) ? nullptr : current->next;
      return *this;
    }

  private:
    lxb_dom_node_t* start;
    lxb_dom_node_t* current;
  };

  [[nodiscard]] iterator begin() noexcept       { return {start, start}; }
  [[nodiscard]] iterator begin() const noexcept { return {start, start}; }
  [[nodiscard]] iterator end() noexcept         { return {start, nullptr}; }
  [[nodiscard]] iterator end() const noexcept   { return {start, nullptr}; }

private:
  lxb_dom_node_t* start;
};

/**
 * @brief 指定ノードから後続兄弟を順方向に巡回する Range View です。
 */
class node_sibling_walker : public std::ranges::view_interface<node_sibling_walker> {
public:
  using value_type = lxb_dom_node_t*;

  explicit node_sibling_walker(lxb_dom_node_t* node = nullptr) noexcept : start(node) { }

  class iterator {
  public:
    LEXBORPP_ITERATOR_TYPEDEFS(lxb_dom_node_t*)

    explicit iterator(lxb_dom_node_t* node = nullptr) noexcept : current(node) { }

    auto operator++() noexcept -> iterator& {
      if (current != nullptr) current = current->next;
      return *this;
    }

  private:
    lxb_dom_node_t* current;
  };

  [[nodiscard]] iterator begin() noexcept       { return iterator{start}; }
  [[nodiscard]] iterator begin() const noexcept { return iterator{start}; }
  [[nodiscard]] iterator end() noexcept         { return iterator{}; }
  [[nodiscard]] iterator end() const noexcept   { return iterator{}; }

private:
  lxb_dom_node_t* start;
};

/**
 * @brief 指定ノードの直前兄弟を逆方向に巡回する Range View です。
 */
class node_prev_sibling_walker : public std::ranges::view_interface<node_prev_sibling_walker> {
public:
  using value_type = lxb_dom_node_t*;

  explicit node_prev_sibling_walker(lxb_dom_node_t* node = nullptr) noexcept
    : start(node ? node->prev : nullptr) { }

  class iterator {
  public:
    LEXBORPP_ITERATOR_TYPEDEFS(lxb_dom_node_t*)

    explicit iterator(lxb_dom_node_t* node = nullptr) noexcept : current(node) { }

    auto operator++() noexcept -> iterator& {
      if (current != nullptr) current = current->prev;
      return *this;
    }

  private:
    lxb_dom_node_t* current;
  };

  [[nodiscard]] iterator begin() noexcept       { return iterator{start}; }
  [[nodiscard]] iterator begin() const noexcept { return iterator{start}; }
  [[nodiscard]] iterator end() noexcept         { return iterator{}; }
  [[nodiscard]] iterator end() const noexcept   { return iterator{}; }

private:
  lxb_dom_node_t* start;
};

/**
 * @brief 要素の属性列を巡回する Range View です。
 */
class attr_walker : public std::ranges::view_interface<attr_walker> {
public:
  using value_type = lxb_dom_attr_t*;

  explicit attr_walker(lxb_dom_node_t* node) noexcept : start(nullptr) {
    if (node != nullptr and not is_non_element_node(node)) {
      start = lxb_dom_element_first_attribute(lxb_dom_interface_element(node));
    }
  }

  explicit attr_walker(lxb_dom_attr_t* attr) noexcept : start(attr) { }

  class iterator {
  public:
    LEXBORPP_ITERATOR_TYPEDEFS(lxb_dom_attr_t*)

    explicit iterator(lxb_dom_attr_t* node = nullptr) noexcept : current(node) { }

    auto operator++() noexcept -> iterator& {
      if (current != nullptr) current = lxb_dom_element_next_attribute(current);
      return *this;
    }

  private:
    lxb_dom_attr_t* current;
  };

  [[nodiscard]] iterator begin() noexcept       { return iterator{start}; }
  [[nodiscard]] iterator begin() const noexcept { return iterator{start}; }
  [[nodiscard]] iterator end() noexcept         { return iterator{}; }
  [[nodiscard]] iterator end() const noexcept   { return iterator{}; }

private:
  lxb_dom_attr_t* start;
};

#undef LEXBORPP_ITERATOR_TYPEDEFS

// --- Core API ---

/**
 * @brief 要素から指定属性の値を取得します。
 *
 * @param node 対象ノードです。
 * @param attr_name 属性名です（ASCII 大文字小文字を区別しない）。
 * @return std::optional<std::string_view> 属性値を返します。存在しない場合は std::nullopt を返します。
 */
[[nodiscard]] auto inline get_attr_value(lxb_dom_node_t const* node, std::string_view attr_name) noexcept -> std::optional<std::string_view> {
  if (node == nullptr or is_non_element_node(node)) {
    return std::nullopt;
  }

  auto* const element = lxb_dom_interface_element(const_cast<lxb_dom_node_t*>(node));
  auto attr_val_len = std::size_t{};

  if (attr_name == "id") {
    if (element->attr_id == nullptr) {
      return std::nullopt;
    }
    auto const attr_val_data = lxb_dom_element_id(element, &attr_val_len);
    if (attr_val_data != nullptr) {
      return std::string_view{reinterpret_cast<const char*>(attr_val_data), attr_val_len};
    }
    return std::string_view{};
  }

  if (attr_name == "class") {
    if (element->attr_class == nullptr) {
      return std::nullopt;
    }
    auto const attr_val_data = lxb_dom_element_class(element, &attr_val_len);
    if (attr_val_data != nullptr) {
      return std::string_view{reinterpret_cast<const char*>(attr_val_data), attr_val_len};
    }
    return std::string_view{};
  }

  auto has_upper = false;
  for (auto const c : attr_name) {
    if (c >= 'A' && c <= 'Z') {
      has_upper = true;
      break;
    }
  }

  if (has_upper) {
    for (auto* attr = element->first_attr; attr != nullptr; attr = lxb_dom_element_next_attribute(attr)) {
      if (not detail::ascii_iequals_name(to_name_string(attr), attr_name)) {
        continue;
      }
      auto const attr_val_data = lxb_dom_attr_value(attr, &attr_val_len);
      if (attr_val_data != nullptr) {
        return std::string_view{reinterpret_cast<const char*>(attr_val_data), attr_val_len};
      }
      return std::string_view{};
    }
    return std::nullopt;
  }

  auto* attr = lxb_dom_element_attr_by_name(element, reinterpret_cast<lxb_char_t const*>(attr_name.data()), attr_name.size());
  if (attr != nullptr) {
    auto const attr_val_data = lxb_dom_attr_value(attr, &attr_val_len);
    if (attr_val_data != nullptr) {
      return std::string_view{reinterpret_cast<const char*>(attr_val_data), attr_val_len};
    }
    return std::string_view{};
  }
  return std::nullopt;
}

/**
 * @brief ノードが指定されたクラスを持っているか確認します。
 *
 * @param node 確認対象のノードです。
 * @param class_name クラス名です。
 * @return bool 指定されたクラスを持っている場合は true、そうでない場合は false を返します。
 * @note class 属性が空白区切りのリストであることに対応しています。
 */
[[nodiscard]] auto inline has_class(lxb_dom_node_t const* node, std::string_view class_name) noexcept -> bool {
  if (node == nullptr or class_name.empty() or is_non_element_node(node)) {
    return false;
  }

  auto const attr = get_attr_value(node, "class");
  if (not attr.has_value()) {
    return false;
  }
  if (attr->size() < class_name.size()) return false;

  auto constexpr delimiters = std::string_view{" \t\n\r\f"};

  for (auto start = attr->find_first_not_of(delimiters); start != std::string_view::npos; ) {
    auto const end = attr->find_first_of(delimiters, start);
    if (attr->substr(start, end - start) == class_name) {
      return true;
    }
    start = attr->find_first_not_of(delimiters, end);
  }

  return false;
}


/**
 * @brief ノードが指定されたすべてのクラスを持っているか確認します。
 *
 * @param node 確認対象のノードです。
 * @param class_names クラス名のリストです。
 * @return bool すべてのクラスを持っている場合は true、そうでない場合は false を返します。
 * @note 空リスト（`has_class(node, {})`)は false を返します。
 *       数学的な全称量化（vacuous truth）とは異なる挙動です。
 */
[[nodiscard]] auto inline has_class(lxb_dom_node_t const* node, std::initializer_list<std::string_view> class_names) noexcept -> bool {
  if (class_names.size() == 0 or node == nullptr) {
    return false;
  }

  for (auto const& name : class_names) {
    if (not has_class(node, name)) {
      return false;
    }
  }
  return true;
}

/**
 * @brief class 属性が指定された文字列と完全一致する最初の要素を取得します。
 *
 * @param node 検索を開始するノードです。
 * @param class_name 検索するクラス属性文字列（完全一致）です。
 * @return lxb_dom_node_t* 最初に見つかった要素を返します。見つからない場合は nullptr を返します。
 */
[[nodiscard]] auto inline get_first_element_by_class(lxb_dom_node_t const* node, std::string_view class_name) noexcept -> lxb_dom_node_t* {
  if (node == nullptr or class_name.empty()) {
    return nullptr;
  }

  auto walker = node_walker{const_cast<lxb_dom_node_t*>(node)};
  auto const it = std::ranges::find_if(walker, [&](lxb_dom_node_t* n) noexcept {
    return not is_non_element_node(n) && get_attr_value(n, "class") == class_name;
  });
  return it != std::ranges::end(walker) ? *it : nullptr;
}

/**
 * @brief 指定されたクラスを持つすべての要素を取得します。
 *
 * @param node 検索対象のノードです。
 * @param class_name 検索するクラス名です。
 * @return std::vector<lxb_dom_node_t*> マッチした全要素のリストを返します。
 * @note has_class 関数を使用して、空白区切りのリストからマッチングを行います。
 */
[[nodiscard]] auto inline get_elements_by_class(lxb_dom_node_t const* node, std::string_view class_name) -> std::vector<lxb_dom_node_t*> {
  auto result = std::vector<lxb_dom_node_t*>{};
  if (node == nullptr or class_name.empty()) {
    return result;
  }

  for (auto* current : node_walker{const_cast<lxb_dom_node_t*>(node)}) {
    if (has_class(current, class_name)) {
      result.push_back(current);
    }
  }
  return result;
}

/**
 * @brief 全子孫テキストノードを結合して取得します。
 *
 * @param node 対象のノード。`const` ポインタも可。
 * @param sep 各テキストノードの間に挿入するセパレータ（デフォルトは空文字列）です。
 * @return std::string 結合されたテキスト文字列を返します。
 *
 * @note
 * get_first_child_text  → 直下の最初のテキストノードのみ
 * get_all_children_text → 直下のテキストノードのみ（孫以下除外）
 * get_deep_text         → 全子孫テキストノード（本関数）
 *
 * 文書ノードを含む非テキストノードは、node_walker で子孫のテキストノードだけを
 * 走査して結合する。コメントノード自身の本文は含めない。
 *
 * 注意: sep を指定した場合、セパレータは「各テキストノードの間」に挿入されるため、
 * 隣接するテキストノードの境界で sep が現れます。例: `<p>Hello <b>World</b></p>` に
 * 対して sep=" " を与えると `"Hello  World"`（単語間に元々あった空白 + sep で 2 つ）
 * になります。単語間の空白を正規化したい場合は呼び出し側で trim/collapse してください。
 */
[[nodiscard]] auto inline get_deep_text(lxb_dom_node_t const* node, std::string_view sep = "") -> std::string {
  if (node == nullptr) {
    return "";
  }

  if (node->type == LXB_DOM_NODE_TYPE_TEXT) {
    return std::string{to_string(const_cast<lxb_dom_node_t*>(node))};
  }

  auto result = std::string{};
  auto first = true;
  for (auto* n : node_walker{const_cast<lxb_dom_node_t*>(node)}) {
    if (n->type != LXB_DOM_NODE_TYPE_TEXT) {
      continue;
    }
    auto const data = lxb_dom_interface_character_data(n);
    auto const sv = std::string_view{reinterpret_cast<const char*>(data->data.data), data->data.length};
    if (not first) {
      result.append(sep);
    }
    result.append(sv);
    first = false;
  }
  return result;
}

/**
 * @brief 要素に属性を設定または更新します。
 *
 * @param element 対象要素です。
 * @param name 属性名です。
 * @param value 属性値です。
 * @return bool 設定に成功した場合に true を返します。
 */
[[nodiscard]] auto inline set_attr(lxb_dom_element_t* element, std::string_view name, std::string_view value) noexcept -> bool {
  if (element == nullptr) {
    return false;
  }
  auto const attr = lxb_dom_element_set_attribute(element,
    reinterpret_cast<lxb_char_t const*>(name.data()), name.size(),
    reinterpret_cast<lxb_char_t const*>(value.data()), value.size());
  return attr != nullptr;
}

/**
 * @brief 要素から指定属性を削除します。
 *
 * @param element 対象要素です。
 * @param name 削除する属性名です。
 * @return bool 削除に成功した場合に true を返します。
 */
[[nodiscard]] auto inline remove_attr(lxb_dom_element_t* element, std::string_view name) noexcept -> bool {
  if (element == nullptr) {
    return false;
  }
  auto const status = lxb_dom_element_remove_attribute(element,
    reinterpret_cast<lxb_char_t const*>(name.data()), name.size());
  return status == LXB_STATUS_OK;
}

/**
 * @brief ノードの子要素をテキストノード 1 つに置き換えます。
 *
 * @param node 対象ノードです。
 * @param text 設定するテキストです。
 * @return bool 設定に成功した場合に true を返します。
 */
[[nodiscard]] auto inline set_text_content(lxb_dom_node_t* node, std::string_view text) noexcept -> bool {
  if (node == nullptr || node->type != LXB_DOM_NODE_TYPE_ELEMENT) {
    // テキストノードやコメントに子を足すと不正な DOM になるため、要素のみ受け付ける。
    return false;
  }

  // 既存の子を破棄する前に置換用テキストノードを先に生成する。
  // 生成に失敗した場合でも既存子を失わないようにするため。
  lxb_dom_node_t* text_node = nullptr;
  if (!text.empty()) {
    text_node = lxb_dom_interface_node(lxb_dom_document_create_text_node(
      node->owner_document,
      reinterpret_cast<lxb_char_t const*>(text.data()), text.size()));
    if (text_node == nullptr) {
      return false;
    }
  }

  auto* child = lxb_dom_node_first_child(node);
  while (child != nullptr) {
    auto* next = lxb_dom_node_next(child);
    // 孫以下も含めて確実に破棄する。lxb_dom_node_destroy は浅いため、
    // 要素ノードの子孫がリークする。
    lxb_dom_node_destroy_deep(child);
    child = next;
  }

  if (text_node != nullptr) {
    // 戻り値なしのため挿入成否は判定できない (Lexbor API の制約)。
    lxb_dom_node_insert_child(node, text_node);
  }
  return true;
}

// --- Document RAII ---

namespace detail {

/**
 * @brief `lxb_html_document_t` を `std::unique_ptr` で破棄するための deleter です。
 *
 * document_ptr 経由でのみ使用します。
 */
struct document_deleter {
  /**
   * @brief HTML ドキュメントを破棄します。
   *
   * @param doc 破棄対象ドキュメントです。
   */
  auto constexpr operator()(lxb_html_document_t* doc) const noexcept -> void {
    if (doc != nullptr) {
      lxb_html_document_destroy(doc);
    }
  }
};

}  // namespace detail

using document_ptr = std::unique_ptr<lxb_html_document_t, detail::document_deleter>;

/**
 * @brief HTML 文字列をパースして RAII 管理されたドキュメントを返します。
 *
 * @param html パース対象の HTML 文字列です。
 * @return std::expected<document_ptr, lxb_status_t> 成功時はドキュメント、失敗時は Lexbor ステータスを返します。
 */
[[nodiscard]] auto inline parse_html(std::string_view const html) noexcept -> std::expected<document_ptr, lxb_status_t> {
  auto* const doc = lxb_html_document_create();
  if (doc == nullptr) {
    return std::unexpected{LXB_STATUS_ERROR_MEMORY_ALLOCATION};
  }

  auto const status = lxb_html_document_parse(doc, reinterpret_cast<lxb_char_t const*>(html.data()), html.size());
  if (status != LXB_STATUS_OK) {
    lxb_html_document_destroy(doc);
    return std::unexpected{status};
  }

  return document_ptr{doc};
}

/**
 * @brief ドキュメントのルートノードを取得します。
 *
 * @param doc ドキュメントです。
 * @return lxb_dom_node_t* ルートノードを返します。無効な場合は nullptr を返します。
 */
[[nodiscard]] auto constexpr inline get_root(document_ptr const& doc) noexcept -> lxb_dom_node_t* {
  if (not doc) {
    return nullptr;
  }
  return lxb_dom_interface_node(doc.get());
}

// --- Lookup & Attributes ---

/**
 * @brief 指定した id 属性値を持つ最初の要素を取得します。
 *
 * @param node 検索開始ノードです。
 * @param id_name 検索する id 属性値です。
 * @return lxb_dom_node_t* 最初に見つかった要素を返します。見つからない場合は nullptr を返します。
 */
[[nodiscard]] auto inline get_element_by_id(lxb_dom_node_t const* node, std::string_view id_name) noexcept -> lxb_dom_node_t* {
  if (node == nullptr) {
    return nullptr;
  }

  auto walker = node_walker{const_cast<lxb_dom_node_t*>(node)};
  auto const it = std::ranges::find_if(walker, [&](lxb_dom_node_t* n) noexcept {
    return not is_non_element_node(n) && get_attr_value(n, "id") == id_name;
  });
  return it != std::ranges::end(walker) ? *it : nullptr;
}

/**
 * @brief 直下の最初のテキスト子ノードを取得します。
 *
 * @param node 対象ノードです。
 * @return std::optional<std::string_view> 最初のテキストを返します。存在しない場合は std::nullopt を返します。
 */
[[nodiscard]] auto inline get_first_child_text(lxb_dom_node_t const* node) noexcept -> std::optional<std::string_view> {
  if (node == nullptr) {
    return std::nullopt;
  }

  for (auto* current = lxb_dom_node_first_child(const_cast<lxb_dom_node_t*>(node));
       current != nullptr; current = lxb_dom_node_next(current)) {
    if (current->type == LXB_DOM_NODE_TYPE_TEXT) {
      auto const data = lxb_dom_interface_character_data(current);
      return std::string_view{reinterpret_cast<const char*>(data->data.data), data->data.length};
    }
  }
  return std::nullopt;
}

/**
 * @brief 直下のすべてのテキスト子ノードを連結して取得します。
 *
 * @param node 対象ノードです。
 * @param sep 各テキストの間に挿入する区切り文字（デフォルトは空文字列）です。
 * @return std::optional<std::string> 連結文字列を返します。テキスト子が無い場合は std::nullopt を返します。
 */
[[nodiscard]] auto inline get_all_children_text(lxb_dom_node_t const* node, std::string_view const sep = "") -> std::optional<std::string> {
  if (node == nullptr) {
    return std::nullopt;
  }

  auto result    = std::string{};
  auto find_text = false;
  for (auto* current = lxb_dom_node_first_child(const_cast<lxb_dom_node_t*>(node));
       current != nullptr; current = lxb_dom_node_next(current)) {
    if (current->type == LXB_DOM_NODE_TYPE_TEXT) {
      auto const data = lxb_dom_interface_character_data(current);
      if (find_text) {
        result.append(sep);
      }
      find_text = true;
      result.append(reinterpret_cast<const char*>(data->data.data), data->data.length);
    }
  }
  if (not find_text) {
    return std::nullopt;
  }
  return result;
}

/**
 * @brief 指定ノード自身とその子孫を深さ優先で走査し、述語に最初に一致したノードを返します。
 *
 * @warning 名前に "following" と入っていますが CSS の "following 軸"（後続兄弟）ではありません。
 *          内部では node_walker を使った深さ優先探索を行い、開始ノード自身も対象に含まれます。
 *
 * @tparam Op ノードを判定する述語型です。
 * @param node 検索開始ノード（自身を含む）です。
 * @param op 判定関数です。
 * @return lxb_dom_node_t* 一致したノードを返します。見つからない場合は nullptr を返します。
 */
template <typename Op>
[[nodiscard]] auto inline get_following_element_by_op(lxb_dom_node_t const* node, Op op)
  noexcept(std::is_nothrow_invocable_v<Op&, lxb_dom_node_t*>) -> lxb_dom_node_t* {
  if (node == nullptr) {
    return nullptr;
  }
  auto walker = node_walker{const_cast<lxb_dom_node_t*>(node)};
  auto const it = std::ranges::find_if(walker, [&](lxb_dom_node_t* n)
    noexcept(std::is_nothrow_invocable_v<Op&, lxb_dom_node_t*>) { return op(n); });
  return it != std::ranges::end(walker) ? *it : nullptr;
}

/**
 * @brief 兄弟列を順方向に走査し、述語に一致する最初のノードを返します。
 *
 * @tparam Op ノードを判定する述語型です。
 * @param node 検索開始ノードです。
 * @param op 判定関数です。
 * @return lxb_dom_node_t* 一致したノードを返します。見つからない場合は nullptr を返します。
 */
template <typename Op>
[[nodiscard]] auto inline get_sibling_element_by_op(lxb_dom_node_t const* node, Op op)
  noexcept(std::is_nothrow_invocable_v<Op&, lxb_dom_node_t*>) -> lxb_dom_node_t* {
  if (node == nullptr) {
    return nullptr;
  }
  for (auto* current = const_cast<lxb_dom_node_t*>(node);
       current != nullptr; current = lxb_dom_node_next(current)) {
    if (op(current)) {
      return current;
    }
  }
  return nullptr;
}
}  // namespace lexborpp

#endif  // LEXBORPP_CORE_HPP_
