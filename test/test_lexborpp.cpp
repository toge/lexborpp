#include <array>
#include <concepts>
#include <cstdlib>
#include <ranges>
#include "catch2/catch_all.hpp"

#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "test_support.hpp"

// OOM 変換の回帰テスト用: フラグが立っている間だけグローバル new を失敗させる。
// 通常の確保は malloc にフォワードするため、フラグが立っていない限り
// Catch2 自身の動作には影響しない。
// Emscripten は例外ランタイム (unwind) を持たないため throw すると abort する。
// OOM 注入はホストのビルドでのみ行う。
#ifndef __EMSCRIPTEN__
namespace lexborpp_test {
inline thread_local bool fail_allocations = false;
inline thread_local bool fail_after_first_allocation = false;
}

#if defined(_MSC_VER)
#define LEXBORPP_TEST_NOINLINE __declspec(noinline)
#else
#define LEXBORPP_TEST_NOINLINE __attribute__((noinline))
#endif

LEXBORPP_TEST_NOINLINE
void* operator new(std::size_t count) {
  if (lexborpp_test::fail_allocations) {
    if (lexborpp_test::fail_after_first_allocation) {
      lexborpp_test::fail_after_first_allocation = false;
    } else {
      throw std::bad_alloc{};
    }
  }
  if (void* p = std::malloc(count)) {
    return p;
  }
  throw std::bad_alloc{};
}

LEXBORPP_TEST_NOINLINE
void operator delete(void* ptr) noexcept {
  std::free(ptr);
}

LEXBORPP_TEST_NOINLINE
void operator delete(void* ptr, std::size_t) noexcept {
  std::free(ptr);
}

#undef LEXBORPP_TEST_NOINLINE
#endif

namespace {

#ifndef __EMSCRIPTEN__
class allocation_failure_scope {
public:
  explicit allocation_failure_scope(bool after_first = false) {
    lexborpp_test::fail_allocations = true;
    lexborpp_test::fail_after_first_allocation = after_first;
  }

  ~allocation_failure_scope() {
    lexborpp_test::fail_allocations = false;
    lexborpp_test::fail_after_first_allocation = false;
  }
};
#endif

template <typename Walker>
concept ranges_compatible_walker =
    std::ranges::forward_range<Walker> &&
    std::ranges::view<Walker> &&
    std::ranges::borrowed_range<Walker> &&
    std::ranges::forward_range<Walker const> &&
    std::ranges::borrowed_range<Walker const> &&
    std::ranges::viewable_range<Walker const>;

static_assert(ranges_compatible_walker<lexborpp::node_walker>);
static_assert(ranges_compatible_walker<lexborpp::node_sibling_walker>);
static_assert(ranges_compatible_walker<lexborpp::attr_walker>);
static_assert(ranges_compatible_walker<lexborpp::node_prev_sibling_walker>);
static_assert(requires(lxb_dom_node_t* node) { lexborpp::query_selector<"div">(node); });
static_assert(requires(lxb_dom_node_t* node) { lexborpp::query_selector_all<"div">(node); });
constexpr auto kHtml = R"HTML(<!doctype html><html><body id="body"><div id="container" class="alpha beta" data-role="main"><section id="tree"><article id="branch-a"><em id="leaf-a"></em></article><article id="branch-b"><strong id="leaf-b"></strong></article></section><div id="text-only">first<!--comment-->second</div><div id="mixed"><span>ignore</span>left<b>inner</b>right</div><div id="nested-only"><span>ignore</span></div><p id="class-target" class="match target-class"></p><p id="class-second" class="match"></p><div id="attrs" class="alpha beta" data-role="main" title="Title"></div></div></body></html>)HTML";

auto require_node(html_document_fixture const& fixture, std::string_view id) -> lxb_dom_node_t* {
  auto* node = fixture.by_id(id);
  REQUIRE(node != nullptr);
  return node;
}

template <typename Range>
auto collect_ids(Range&& range) -> std::vector<std::string> {
  auto result = std::vector<std::string>{};

  for (auto* node : range) {
    auto const id = lexborpp::get_attr_value(node, "id");
    result.emplace_back(id ? *id : std::string_view{});
  }

  return result;
}

template <typename Range>
auto collect_attr_names(Range&& range) -> std::vector<std::string> {
  auto result = std::vector<std::string>{};

  for (auto* attr : range) {
    result.emplace_back(lexborpp::to_name_string(attr));
  }

  return result;
}

template <typename Range>
auto collect_attr_values(Range&& range) -> std::vector<std::string> {
  auto result = std::vector<std::string>{};

  for (auto* attr : range) {
    result.emplace_back(lexborpp::to_string(attr));
  }

  return result;
}

template <typename Range>
auto collect_strings(Range&& range) -> std::vector<std::string> {
  auto result = std::vector<std::string>{};

  for (auto value : range) {
    result.emplace_back(value);
  }

  return result;
}

auto find_attr(lxb_dom_node_t* node, std::string_view name) noexcept -> lxb_dom_attr_t* {
  if (node == nullptr || lexborpp::is_non_element_node(node)) {
    return nullptr;
  }

  for (auto* attr = lxb_dom_element_first_attribute(lxb_dom_interface_element(node));
       attr != nullptr; attr = lxb_dom_element_next_attribute(attr)) {
    if (lexborpp::to_name_string(attr) == name) {
      return attr;
    }
  }

  return nullptr;
}

template <lexborpp::detail::fixed_string Selector>
void require_runtime_matches_nttp(lxb_dom_node_t* root) {
  auto runtime_first = lexborpp::query_selector(root, Selector.view());
  REQUIRE(runtime_first.has_value());
  REQUIRE(runtime_first.value() == lexborpp::query_selector<Selector>(root));

  auto runtime_all = lexborpp::query_selector_all(root, Selector.view());
  REQUIRE(runtime_all.has_value());
  REQUIRE(runtime_all.value() == lexborpp::query_selector_all<Selector>(root));
}

}  // namespace

TEST_CASE("parse_html and document_ptr handle lifecycle safely") {
  SECTION("Valid HTML parsing succeeds") {
    auto doc_expected = lexborpp::parse_html(kHtml);
    REQUIRE(doc_expected.has_value());

    auto const& doc = doc_expected.value();
    auto* const root = lexborpp::get_root(doc);
    REQUIRE(root != nullptr);

    // Verify interaction with existing API
    auto* const leaf_b = lexborpp::get_element_by_id(root, "leaf-b");
    REQUIRE(leaf_b != nullptr);
    REQUIRE(lexborpp::get_attr_value(leaf_b, "id") == "leaf-b");
  }

  SECTION("Empty HTML parsing is handled") {
    auto doc_expected = lexborpp::parse_html("");
    REQUIRE(doc_expected.has_value()); // Lexbor usually succeeds with empty input

    auto const& doc = doc_expected.value();
    auto* const root = lexborpp::get_root(doc);
    REQUIRE(root != nullptr);
  }

  SECTION("document_ptr lifecycle") {
    // This is more of a compile-time check for deleter,
    // but ensures no crash on destruction.
    {
      auto doc_expected = lexborpp::parse_html("<div></div>");
      REQUIRE(doc_expected.has_value());
    } // doc destroyed here
    SUCCEED("Destruction completed without crash");
  }
}

TEST_CASE("lexborpp CSS selector and manipulation functions") {
  auto const html = R"HTML(<div id="root"><div id="content" class="entry"><p>First</p><p class="target">Second</p><span><b>Bold</b></span></div></div>)HTML";
  auto doc_expected = lexborpp::parse_html(html);
  REQUIRE(doc_expected.has_value());
  auto* root = lexborpp::get_root(doc_expected.value());

  SECTION("CSS selectors (query_selector)") {
    auto content_result = lexborpp::query_selector(root, "div#content");
    REQUIRE(content_result.has_value());
    auto* content = content_result.value();
    REQUIRE(content != nullptr);
    REQUIRE(lexborpp::get_attr_value(content, "id") == "content");

    auto entry_result = lexborpp::query_selector(root, "div.entry");
    REQUIRE(entry_result.has_value());
    REQUIRE(entry_result.value() == content);

    auto bold_result = lexborpp::query_selector(root, "span > b");
    REQUIRE(bold_result.has_value());
    auto* bold = bold_result.value();
    REQUIRE(bold != nullptr);
    REQUIRE(lexborpp::get_deep_text(bold) == "Bold");

    // 存在しないセレクタは expected に nullptr が入る
    auto not_found = lexborpp::query_selector(root, "non-existent");
    REQUIRE(not_found.has_value());
    REQUIRE(not_found.value() == nullptr);

    // 不正なセレクタは unexpected
    REQUIRE_FALSE(lexborpp::query_selector(root, "invalid[@selector").has_value());
    REQUIRE_FALSE(lexborpp::query_selector(nullptr, "div").has_value());

    auto self_result = lexborpp::query_selector(content, "div#content");
    REQUIRE(self_result.has_value());
    REQUIRE(self_result.value() == content);
  }

  SECTION("CSS selectors (query_selector_all)") {
    auto ps_result = lexborpp::query_selector_all(root, "p");
    REQUIRE(ps_result.has_value());
    auto ps = ps_result.value();
    REQUIRE(ps.size() == 2);
    REQUIRE(lexborpp::get_deep_text(ps[0]) == "First");
    REQUIRE(lexborpp::get_deep_text(ps[1]) == "Second");

    auto h1_result = lexborpp::query_selector_all(root, "h1");
    REQUIRE(h1_result.has_value());
    REQUIRE(h1_result.value().empty());

    auto content_result = lexborpp::query_selector(root, "#content");
    REQUIRE(content_result.has_value());
    auto* content = content_result.value();
    REQUIRE(content != nullptr);
    auto self_result = lexborpp::query_selector_all(content, "div#content");
    REQUIRE(self_result.has_value());
    auto self = self_result.value();
    REQUIRE(self.size() == 1);
    REQUIRE(self[0] == content);
  }

  SECTION("CSS selectors (compile-time query_selector)") {
    auto* content = lexborpp::query_selector<"div#content">(root);
    REQUIRE(content != nullptr);
    REQUIRE(lexborpp::get_attr_value(content, "id") == "content");

    auto* entry = lexborpp::query_selector<"div.entry">(root);
    REQUIRE(entry == content);

    auto* bold = lexborpp::query_selector<"span > b">(root);
    REQUIRE(bold != nullptr);
    REQUIRE(lexborpp::get_deep_text(bold) == "Bold");

    auto* second = lexborpp::query_selector<"p + p.target">(root);
    REQUIRE(second != nullptr);
    REQUIRE(lexborpp::get_deep_text(second) == "Second");

    auto tree_doc_expected = lexborpp::parse_html(kHtml);
    REQUIRE(tree_doc_expected.has_value());
    auto* tree_root = lexborpp::get_root(tree_doc_expected.value());

    auto* descendant = lexborpp::query_selector<"section#tree strong#leaf-b">(tree_root);
    REQUIRE(descendant != nullptr);
    REQUIRE(lexborpp::get_attr_value(descendant, "id") == "leaf-b");

    auto* following = lexborpp::query_selector<"article#branch-a ~ article#branch-b">(tree_root);
    REQUIRE(following != nullptr);
    REQUIRE(lexborpp::get_attr_value(following, "id") == "branch-b");

    auto* mixed = lexborpp::query_selector<"section#tree > article#branch-b strong#leaf-b">(tree_root);
    REQUIRE(mixed != nullptr);
    REQUIRE(lexborpp::get_attr_value(mixed, "id") == "leaf-b");

    auto* self = lexborpp::query_selector<"div#content">(content);
    REQUIRE(self == content);

    REQUIRE(lexborpp::query_selector<"non-existent">(root) == nullptr);
  }

  SECTION("CSS selectors (compile-time query_selector_all)") {
    auto ps = lexborpp::query_selector_all<"p">(root);
    REQUIRE(ps.size() == 2);
    REQUIRE(lexborpp::get_deep_text(ps[0]) == "First");
    REQUIRE(lexborpp::get_deep_text(ps[1]) == "Second");

    auto const grouped = lexborpp::query_selector_all<"p, span > b">(root);
    REQUIRE(grouped.size() == 3);
    REQUIRE(lexborpp::get_deep_text(grouped[0]) == "First");
    REQUIRE(lexborpp::get_deep_text(grouped[1]) == "Second");
    REQUIRE(lexborpp::get_deep_text(grouped[2]) == "Bold");

    auto tree_doc_expected = lexborpp::parse_html(kHtml);
    REQUIRE(tree_doc_expected.has_value());
    auto* tree_root = lexborpp::get_root(tree_doc_expected.value());

    auto const shaped = lexborpp::query_selector_all<
      "section#tree strong#leaf-b, section#tree > article#branch-a, article#branch-a ~ article#branch-b, section#tree > article#branch-b strong#leaf-b">(tree_root);
    REQUIRE(collect_ids(shaped) == std::vector<std::string>{"branch-a", "branch-b", "leaf-b"});

    auto content_result = lexborpp::query_selector(root, "#content");
    REQUIRE(content_result.has_value());
    auto* content = content_result.value();
    REQUIRE(content != nullptr);
    auto self = lexborpp::query_selector_all<"div#content">(content);
    REQUIRE(self.size() == 1);
    REQUIRE(self[0] == content);
  }

  SECTION("DOM manipulation (attributes)") {
    auto content_result = lexborpp::query_selector(root, "#content");
    REQUIRE(content_result.has_value());
    auto* content = content_result.value();
    auto* element = lexborpp::as_element(content);

    REQUIRE(lexborpp::set_attr(element, "data-test", "value"));
    REQUIRE(lexborpp::get_attr_value(content, "data-test") == "value");

    REQUIRE(lexborpp::set_attr(element, "class", "new-class"));
    REQUIRE(lexborpp::has_class(content, "new-class"));

    REQUIRE(lexborpp::remove_attr(element, "data-test"));
    REQUIRE_FALSE(lexborpp::get_attr_value(content, "data-test").has_value());

    REQUIRE_FALSE(lexborpp::remove_attr(nullptr, "id"));
  }

  SECTION("DOM manipulation (text content)") {
    auto p_result = lexborpp::query_selector(root, "p.target");
    REQUIRE(p_result.has_value());
    auto* p = p_result.value();
    REQUIRE(lexborpp::set_text_content(p, "New Text"));
    REQUIRE(lexborpp::get_deep_text(p) == "New Text");

    REQUIRE(lexborpp::set_text_content(p, ""));
    REQUIRE(lexborpp::get_deep_text(p) == "");
  }

  SECTION("Serialization") {
    auto bold_result = lexborpp::query_selector(root, "b");
    REQUIRE(bold_result.has_value());
    auto* bold = bold_result.value();
    REQUIRE(lexborpp::outer_html(bold) == "<b>Bold</b>");
    REQUIRE(lexborpp::inner_html(bold) == "Bold");

    auto content_result = lexborpp::query_selector(root, "#content");
    REQUIRE(content_result.has_value());
    auto* content = content_result.value();
    REQUIRE(lexborpp::set_attr(lexborpp::as_element(content), "title", "hello"));
    auto const html_str = lexborpp::outer_html(content);
    REQUIRE(html_str.find("title=\"hello\"") != std::string::npos);
  }
}

TEST_CASE("runtime CSS selectors match all combinator types") {
  auto fixture = html_document_fixture{kHtml};
  auto* root = fixture.document_node();

  SECTION("type selector") {
    auto result = lexborpp::query_selector(root, "article");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "branch-a");
  }

  SECTION("universal selector") {
    auto result = lexborpp::query_selector_all(root, "*");
    REQUIRE(result.has_value());
    REQUIRE(result.value().size() > 0);
  }

  SECTION("id selector") {
    auto result = lexborpp::query_selector(root, "#leaf-b");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "leaf-b");
  }

  SECTION("class selector") {
    auto result = lexborpp::query_selector(root, ".alpha");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "container");
  }

  SECTION("attribute selector equals") {
    auto result = lexborpp::query_selector(root, "[data-role=main]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "container");
  }

  SECTION("attribute selector exists") {
    auto result = lexborpp::query_selector(root, "[data-role]");
    REQUIRE(result.has_value());
    REQUIRE(result.value() != nullptr);
  }

  SECTION("compound selector") {
    auto result = lexborpp::query_selector(root, "div[data-role=main]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "container");
  }

  SECTION("child combinator") {
    auto result = lexborpp::query_selector(root, "section > article");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "branch-a");
  }

  SECTION("descendant combinator") {
    auto result = lexborpp::query_selector(root, "section strong");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "leaf-b");
  }

  SECTION("adjacent sibling combinator") {
    auto tree_result = lexborpp::query_selector(root, "#tree");
    REQUIRE(tree_result.has_value());
    auto* tree = tree_result.value();
    auto result = lexborpp::query_selector(tree, "article + article");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "branch-b");
  }

  SECTION("following sibling combinator") {
    auto tree_result = lexborpp::query_selector(root, "#tree");
    REQUIRE(tree_result.has_value());
    auto* tree = tree_result.value();
    auto result = lexborpp::query_selector(tree, "#branch-a ~ article");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "branch-b");
  }

  SECTION("comma group") {
    auto result = lexborpp::query_selector_all(root, "em, strong");
    REQUIRE(result.has_value());
    REQUIRE(result.value().size() == 2);
  }

  SECTION("complex mixed selector") {
    auto result = lexborpp::query_selector(root, "section > article#branch-b strong");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "leaf-b");
  }

  SECTION("empty selector returns unexpected") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "").has_value());
  }

  SECTION("nullptr node returns unexpected") {
    REQUIRE_FALSE(lexborpp::query_selector(nullptr, "div").has_value());
  }

  SECTION("non-matching selector returns nullptr in expected") {
    auto result = lexborpp::query_selector(root, "h1");
    REQUIRE(result.has_value());
    REQUIRE(result.value() == nullptr);
  }

  SECTION("self-matching includes root") {
    auto result = lexborpp::query_selector(root, "body");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "body");
  }
}

TEST_CASE("lexborpp compile-time CSS selectors handle attributes and grouping") {
  auto fixture = html_document_fixture{kHtml};
  auto* root = fixture.document_node();

  auto const container = lexborpp::query_selector_all<"div#container[data-role=main]">(root);
  REQUIRE(container.size() == 1);
  REQUIRE(lexborpp::get_attr_value(container[0], "id") == "container");

  auto const matches = lexborpp::query_selector_all<"div[data-role=main], p.match.target-class">(root);
  REQUIRE(matches.size() == 3);
  REQUIRE(lexborpp::get_attr_value(matches[0], "id") == "container");
  REQUIRE(lexborpp::get_attr_value(matches[1], "id") == "class-target");
  REQUIRE(lexborpp::get_attr_value(matches[2], "id") == "attrs");
}

TEST_CASE("empty NTTP selector is rejected by the compile-time parser") {
  static_assert(!lexborpp::detail::parse_selector_spec_impl<1>("").ok);
  static_assert(!lexborpp::detail::parse_selector_spec_impl<1>(" \t\n").ok);
  REQUIRE(true);
}

TEST_CASE("node_prev_sibling_walker traverses backwards") {
  auto const html = "<ul><li id='a'>A</li><li id='b'>B</li><li id='c'>C</li></ul>";
  auto doc_expected = lexborpp::parse_html(html);
  auto* root = lexborpp::get_root(doc_expected.value());

  auto c_result = lexborpp::query_selector(root, "#c");
  REQUIRE(c_result.has_value());
  auto* c = c_result.value();
  REQUIRE(c != nullptr);

  auto walker = lexborpp::node_prev_sibling_walker{c};
  auto ids = std::vector<std::string>{};
  for (auto* node : walker) {
    if (auto id = lexborpp::get_attr_value(node, "id")) {
      ids.push_back(std::string{*id});
    }
  }

  REQUIRE(ids == std::vector<std::string>{"b", "a"});
  REQUIRE(std::ranges::distance(walker) == 2);

  auto a_result = lexborpp::query_selector(root, "#a");
  REQUIRE(a_result.has_value());
  auto* a = a_result.value();
  REQUIRE(std::ranges::distance(lexborpp::node_prev_sibling_walker{a}) == 0);

  // Filter test
  auto filtered = lexborpp::node_prev_sibling_walker{c}
    | std::views::filter([](lxb_dom_node_t* n) {
        return lexborpp::get_attr_value(n, "id") == "a";
      });
  REQUIRE(std::ranges::distance(filtered) == 1);
}

TEST_CASE("lexborpp lookup helpers find expected nodes") {
  auto fixture = html_document_fixture{kHtml};

  auto* document = fixture.document_node();
  auto* container = require_node(fixture, "container");
  auto* text_only = require_node(fixture, "text-only");
  auto* class_target = require_node(fixture, "class-target");
  auto* class_second = require_node(fixture, "class-second");
  auto* leaf_b = require_node(fixture, "leaf-b");

  REQUIRE(lexborpp::is_non_element_node(nullptr));
  REQUIRE(lexborpp::is_non_element_node(document));
  REQUIRE_FALSE(lexborpp::is_non_element_node(container));

  auto* text_node = lxb_dom_node_first_child(text_only);
  REQUIRE(text_node != nullptr);
  REQUIRE(lexborpp::is_non_element_node(text_node));

  auto* comment_node = lxb_dom_node_next(text_node);
  REQUIRE(comment_node != nullptr);
  REQUIRE(lexborpp::is_non_element_node(comment_node));

  auto const cdata_text = std::string_view{"cdata"};
  auto* cdata_node = lxb_dom_interface_node(lxb_dom_document_create_cdata_section(
    lxb_dom_interface_document(document),
    reinterpret_cast<lxb_char_t const*>(cdata_text.data()), cdata_text.size()));
  auto const pi_target = std::string_view{"target"};
  auto const pi_data = std::string_view{"data"};
  auto* pi_node = lxb_dom_interface_node(lxb_dom_document_create_processing_instruction(
    lxb_dom_interface_document(document),
    reinterpret_cast<lxb_char_t const*>(pi_target.data()), pi_target.size(),
    reinterpret_cast<lxb_char_t const*>(pi_data.data()), pi_data.size()));
  auto* fragment_node = lxb_dom_interface_node(
    lxb_dom_document_create_document_fragment(lxb_dom_interface_document(document)));
  REQUIRE(cdata_node != nullptr);
  REQUIRE(pi_node != nullptr);
  REQUIRE(fragment_node != nullptr);
  for (auto* node : {cdata_node, pi_node, fragment_node}) {
    REQUIRE(lexborpp::is_non_element_node(node));
    REQUIRE(lexborpp::as_element(node) == nullptr);
    REQUIRE_FALSE(lexborpp::get_attr_value(node, "id").has_value());
    REQUIRE_FALSE(lexborpp::has_class(node, "x"));
    REQUIRE(std::ranges::distance(lexborpp::attr_walker{node}) == 0);
  }

  REQUIRE(lexborpp::get_element_by_id(document, "leaf-b") == leaf_b);
  REQUIRE(lexborpp::get_element_by_id(document, "missing") == nullptr);
  REQUIRE(lexborpp::get_element_by_id(nullptr, "leaf-b") == nullptr);

  // has_class tests
  REQUIRE(lexborpp::has_class(class_target, "match"));
  REQUIRE(lexborpp::has_class(class_target, "target-class"));
  REQUIRE(lexborpp::has_class(class_target, {"match", "target-class"}));
  REQUIRE_FALSE(lexborpp::has_class(class_target, {"match", "missing"}));
  REQUIRE_FALSE(lexborpp::has_class(class_target, "mat"));         // partial match
  REQUIRE_FALSE(lexborpp::has_class(class_target, "target-clas")); // partial match
  REQUIRE_FALSE(lexborpp::has_class(class_target, ""));            // empty class
  REQUIRE_FALSE(lexborpp::has_class(container, "match"));
  REQUIRE_FALSE(lexborpp::has_class(nullptr, "match"));

  // Multi-class attribute with different whitespaces
  auto* attrs_node = require_node(fixture, "attrs");
  REQUIRE(lexborpp::has_class(attrs_node, "alpha"));
  REQUIRE(lexborpp::has_class(attrs_node, "beta"));

  // get_first_element_by_class tests (EXACT MATCH)
  REQUIRE(lexborpp::get_first_element_by_class(document, "match") == class_second);
  REQUIRE(lexborpp::get_first_element_by_class(document, "target-class") == nullptr);
  REQUIRE(lexborpp::get_first_element_by_class(document, "match target-class") == class_target);
  REQUIRE(lexborpp::get_first_element_by_class(nullptr, "match") == nullptr);

  // get_elements_by_class tests (TOKEN MATCH)
  auto const matches = lexborpp::get_elements_by_class(document, "match");
  REQUIRE(matches.size() == 2);
  REQUIRE(matches[0] == class_target);
  REQUIRE(matches[1] == class_second);

  auto const alpha_matches = lexborpp::get_elements_by_class(document, "alpha");
  REQUIRE(alpha_matches.size() == 2);
  REQUIRE(alpha_matches[0] == container);
  REQUIRE(alpha_matches[1] == attrs_node);

  // Verifying that the search includes the root node itself
  auto const container_alpha = lexborpp::get_elements_by_class(container, "alpha");
  REQUIRE(container_alpha.size() == 2);
  REQUIRE(container_alpha[0] == container);
  REQUIRE(container_alpha[1] == require_node(fixture, "attrs"));

  auto const missing_matches = lexborpp::get_elements_by_class(document, "non-existent");
  REQUIRE(missing_matches.empty());

  auto const null_matches = lexborpp::get_elements_by_class(nullptr, "match");
  REQUIRE(null_matches.empty());
}

TEST_CASE("lexborpp attribute and text helpers return direct content") {
  auto fixture = html_document_fixture{kHtml};

  auto* attrs = require_node(fixture, "attrs");
  auto* mixed = require_node(fixture, "mixed");
  auto* text_only = require_node(fixture, "text-only");
  auto* nested_only = require_node(fixture, "nested-only");

  auto const role = lexborpp::get_attr_value(attrs, "data-role");
  REQUIRE(role.has_value());
  REQUIRE(*role == "main");
  REQUIRE_FALSE(lexborpp::get_attr_value(attrs, "missing").has_value());

  auto* text_node = lxb_dom_node_first_child(text_only);
  REQUIRE(text_node != nullptr);
  REQUIRE_FALSE(lexborpp::get_attr_value(text_node, "id").has_value());
  REQUIRE_FALSE(lexborpp::get_attr_value(nullptr, "id").has_value());

  auto const first_text = lexborpp::get_first_child_text(mixed);
  REQUIRE(first_text.has_value());
  REQUIRE(*first_text == "left");
  REQUIRE_FALSE(lexborpp::get_first_child_text(nested_only).has_value());

  auto const text_only_all = lexborpp::get_all_children_text(text_only);
  REQUIRE(text_only_all.has_value());
  REQUIRE(*text_only_all == "firstsecond");

  auto const mixed_joined = lexborpp::get_all_children_text(mixed, "|");
  REQUIRE(mixed_joined.has_value());
  REQUIRE(*mixed_joined == "left|right");

  REQUIRE_FALSE(lexborpp::get_all_children_text(nested_only).has_value());
  REQUIRE_FALSE(lexborpp::get_all_children_text(nullptr).has_value());

  lxb_dom_node_t const* const mixed_const = mixed;
  lxb_dom_node_t const* const text_only_const = text_only;
  REQUIRE(lexborpp::get_first_child_text(mixed_const) == first_text);
  REQUIRE(lexborpp::get_all_children_text(text_only_const) == text_only_all);
}

TEST_CASE("value-less attributes are present with an empty value") {
  auto fixture = html_document_fixture{
    R"(<input id="input" disabled><div id="flag" data-flag></div><span id class></span>)"};

  auto* input = require_node(fixture, "input");
  auto* flag = require_node(fixture, "flag");
  auto* root = fixture.document_node();
  auto* span = lexborpp::query_selector<"span">(root);
  REQUIRE(span != nullptr);

  auto const disabled = lexborpp::get_attr_value(input, "disabled");
  REQUIRE(disabled.has_value());
  REQUIRE(disabled->empty());
  REQUIRE_FALSE(lexborpp::get_attr_value(input, "missing").has_value());

  auto const flag_attr = lexborpp::get_attr_value(flag, "data-flag");
  REQUIRE(flag_attr.has_value());
  REQUIRE(flag_attr->empty());

  auto const id_attr = lexborpp::get_attr_value(flag, "id");
  REQUIRE(id_attr.has_value());
  REQUIRE(*id_attr == "flag");
  auto const empty_id = lexborpp::get_attr_value(span, "id");
  REQUIRE(empty_id.has_value());
  REQUIRE(empty_id->empty());
  auto const empty_class = lexborpp::get_attr_value(span, "class");
  REQUIRE(empty_class.has_value());
  REQUIRE(empty_class->empty());
  REQUIRE_FALSE(lexborpp::has_class(span, "class"));
  REQUIRE_FALSE(lexborpp::get_attr_value(root, "id").has_value());

  REQUIRE(lexborpp::query_selector(root, "input[disabled]").value() == input);
  REQUIRE(lexborpp::query_selector(root, "input[disabled=\"\"]").value() == input);
  REQUIRE(lexborpp::query_selector<"input[disabled]">(root) == input);
  REQUIRE(lexborpp::query_selector<"input[disabled=\"\"]">(root) == input);
  REQUIRE(lexborpp::query_selector(root, "[data-flag]").value() == flag);
  REQUIRE(lexborpp::query_selector(root, "[data-flag=\"\"]").value() == flag);
}

TEST_CASE("attribute selectors handle ASCII case and includes edge cases") {
  auto fixture = html_document_fixture{
    R"(<div id="target" data-role="main alpha" class="card"></div>)"};
  auto* root = fixture.document_node();
  auto* target = require_node(fixture, "target");

  REQUIRE(lexborpp::query_selector(root, "[DATA-ROLE=\"main alpha\"]").value() == target);
  REQUIRE(lexborpp::query_selector(root, "[ID=\"target\"]").value() == target);
  REQUIRE(lexborpp::query_selector(root, "[CLASS~=\"card\"]").value() == target);
  REQUIRE(lexborpp::query_selector<"[DATA-ROLE=\"main alpha\"]">(root) == target);
  REQUIRE(lexborpp::query_selector<"[ID=\"target\"]">(root) == target);
  REQUIRE(lexborpp::query_selector<"[CLASS~=\"card\"]">(root) == target);

  REQUIRE(lexborpp::query_selector(root, "[data-role~=\"alpha\"]").value() == target);
  REQUIRE(lexborpp::query_selector(root, "[data-role~=\"\"]").value() == nullptr);
  REQUIRE(lexborpp::query_selector(root, "[data-role~=\"main alpha\"]").value() == nullptr);
  REQUIRE(lexborpp::query_selector(root, "[data-role~=\"alpha \"]").value() == nullptr);
  REQUIRE(lexborpp::query_selector<"[data-role~=\"\"]">(root) == nullptr);
  REQUIRE(lexborpp::query_selector<"[data-role~=\"main alpha\"]">(root) == nullptr);
}

TEST_CASE("direct attribute API matches attribute names case-insensitively") {
  auto fixture = html_document_fixture{
    R"(<div id="target" data-role="main" class="card"><input id="input" disabled></div>)"};
  auto* root = fixture.document_node();
  auto* target = require_node(fixture, "target");
  auto* input = require_node(fixture, "input");

  REQUIRE(lexborpp::get_attr_value(target, "ID") == "target");
  REQUIRE(lexborpp::get_attr_value(target, "Id") == "target");
  REQUIRE(lexborpp::get_attr_value(target, "DATA-ROLE") == "main");
  REQUIRE(lexborpp::get_attr_value(target, "Data-Role") == "main");
  REQUIRE(lexborpp::get_attr_value(target, "CLASS") == "card");
  REQUIRE_FALSE(lexborpp::get_attr_value(target, "MISSING").has_value());

  auto const disabled = lexborpp::get_attr_value(input, "DISABLED");
  REQUIRE(disabled.has_value());
  REQUIRE(disabled->empty());

  REQUIRE(collect_ids(lexborpp::node_walker{root} | lexborpp::attr<"DATA-ROLE", "main">)
          == std::vector<std::string>{"target"});
}

TEST_CASE("lexborpp predicate helpers traverse in expected order") {
  auto fixture = html_document_fixture{kHtml};

  auto matcher = [](lxb_dom_node_t* node, std::string_view expected_id) noexcept {
    auto const id = lexborpp::get_attr_value(node, "id");
    return id.has_value() && *id == expected_id;
  };

  auto* leaf_b = require_node(fixture, "leaf-b");
  REQUIRE(lexborpp::get_following_element_by_op(fixture.body_node(), [&](lxb_dom_node_t* node) noexcept {
            return matcher(node, "leaf-b");
          }) == leaf_b);

  auto* branch_a = require_node(fixture, "branch-a");
  auto* branch_b = require_node(fixture, "branch-b");
  REQUIRE(lexborpp::get_sibling_element_by_op(branch_a, [&](lxb_dom_node_t* node) noexcept {
            return matcher(node, "branch-a");
          }) == branch_a);
  REQUIRE(lexborpp::get_sibling_element_by_op(branch_a, [&](lxb_dom_node_t* node) noexcept {
            return matcher(node, "branch-b");
          }) == branch_b);
  REQUIRE(lexborpp::get_sibling_element_by_op(nullptr, [&](lxb_dom_node_t*) noexcept {
            return true;
          }) == nullptr);
  lxb_dom_node_t const* const branch_a_const = branch_a;
  REQUIRE(lexborpp::get_sibling_element_by_op(branch_a_const, [&](lxb_dom_node_t* node) noexcept {
            return matcher(node, "branch-b");
          }) == branch_b);
}

TEST_CASE("lexborpp string helpers expose node and attribute text") {
  auto fixture = html_document_fixture{kHtml};

  auto* text_node = lxb_dom_node_first_child(require_node(fixture, "text-only"));
  REQUIRE(text_node != nullptr);
  REQUIRE(lexborpp::to_string(text_node) == "first");
  REQUIRE(lexborpp::to_string(require_node(fixture, "attrs")).empty());

  auto* attr = find_attr(require_node(fixture, "attrs"), "data-role");
  REQUIRE(attr != nullptr);
  REQUIRE(lexborpp::to_name_string(attr) == "data-role");
  REQUIRE(lexborpp::to_string(attr) == "main");
  REQUIRE(lexborpp::to_name_string(nullptr).empty());
  REQUIRE(lexborpp::to_string(static_cast<lxb_dom_attr_t*>(nullptr)).empty());
}

TEST_CASE("get_deep_text collects all descendant text nodes") {
  SECTION("Direct text node") {
    auto const html = R"HTML(<div id="target">Text</div>)HTML";
    auto fixture = html_document_fixture{html};
    auto* node = fixture.by_id("target");
    auto* text_node = lxb_dom_node_first_child(node);
    REQUIRE(text_node != nullptr);
    REQUIRE(text_node->type == LXB_DOM_NODE_TYPE_TEXT);

    REQUIRE(lexborpp::get_deep_text(text_node) == "Text");
    REQUIRE(lexborpp::get_deep_text(text_node, "|") == "Text");
  }

  SECTION("Complex nested element") {
    auto const html = R"HTML(<p id="target">Hello <b>World</b></p>)HTML";
    auto fixture = html_document_fixture{html};
    auto* node = fixture.by_id("target");
    REQUIRE(node != nullptr);

    // Without separator: default walker path
    REQUIRE(lexborpp::get_deep_text(node) == "Hello World");
    // With separator: walker path
    // In "<p>Hello <b>World</b></p>", nodes are: text("Hello "), b(text("World"))
    // get_deep_text(node, " ") -> "Hello " + " " + "World" = "Hello  World"
    REQUIRE(lexborpp::get_deep_text(node, " ") == "Hello  World");
  }

  SECTION("Separator test with simple nested") {
    auto const html = R"HTML(<p id="target">Hello<b>World</b></p>)HTML";
    auto fixture = html_document_fixture{html};
    auto* node = fixture.by_id("target");
    REQUIRE(lexborpp::get_deep_text(node) == "HelloWorld");
    REQUIRE(lexborpp::get_deep_text(node, " ") == "Hello World");
  }

  SECTION("Element with only text node") {
    auto const html = R"HTML(<div id="target">Only Text</div>)HTML";
    auto fixture = html_document_fixture{html};
    auto* node = fixture.by_id("target");
    REQUIRE(lexborpp::get_deep_text(node) == "Only Text");
    REQUIRE(lexborpp::get_deep_text(node, "-") == "Only Text");
  }

  SECTION("No text nodes") {
    auto const html = R"HTML(<div id="target"><span></span><p></p></div>)HTML";
    auto fixture = html_document_fixture{html};
    auto* node = fixture.by_id("target");
    REQUIRE(lexborpp::get_deep_text(node) == "");
    REQUIRE(lexborpp::get_deep_text(node, " ") == "");
  }

  SECTION("nullptr handling") {
    REQUIRE(lexborpp::get_deep_text(nullptr) == "");
    REQUIRE(lexborpp::get_deep_text(nullptr, " ") == "");
  }

  SECTION("Deeply nested nodes") {
    auto const deep_html = R"HTML(<div id="deep"><span>Hello</span> <span>World</span><p>!</p></div>)HTML";
    auto fixture = html_document_fixture{deep_html};
    auto* node = fixture.by_id("deep");
    REQUIRE(lexborpp::get_deep_text(node) == "Hello World!");
    REQUIRE(lexborpp::get_deep_text(node, "|") == "Hello| |World|!");
  }

  SECTION("Accepts const node pointer without breaking constness contract") {
    auto const html = R"HTML(<p id="target">Hello <b>World</b></p>)HTML";
    auto fixture = html_document_fixture{html};
    auto* node = fixture.by_id("target");
    REQUIRE(node != nullptr);

    // The signature is `lxb_dom_node_t const*`; callers must be able to pass
    // a pointer-to-const without explicit casts. The walker only reads nodes
    // and never mutates the node itself. This test pins the contract.
    auto const* const_node = static_cast<lxb_dom_node_t const*>(node);
    REQUIRE(lexborpp::get_deep_text(const_node) == "Hello World");
  }

  SECTION("Repeated calls on the same node yield stable results") {
    auto const html = R"HTML(<div id="target">Repeatable</div>)HTML";
    auto fixture = html_document_fixture{html};
    auto* node = fixture.by_id("target");
    REQUIRE(node != nullptr);

    // Calling repeatedly must return the same result without corrupting state
    // or introducing a use-after-free.
    constexpr auto kRepeatCalls = 32;
    for (auto i = 0; i < kRepeatCalls; ++i) {
      REQUIRE(lexborpp::get_deep_text(node) == "Repeatable");
    }
  }

  SECTION("Document root returns descendant text in both modes") {
    auto const html = R"HTML(<!--comment--><div>Hello <b>World</b></div>)HTML";
    auto fixture = html_document_fixture{html};
    auto* root = fixture.document_node();
    REQUIRE(root != nullptr);

    REQUIRE(lexborpp::get_deep_text(root) == "Hello World");
    REQUIRE(lexborpp::get_deep_text(root, "|") == "Hello |World");
  }

  SECTION("Comment node returns empty text in both modes") {
    auto const html = R"HTML(<!--comment-->)HTML";
    auto fixture = html_document_fixture{html};
    auto* comment = lxb_dom_node_first_child(fixture.document_node());
    REQUIRE(comment != nullptr);
    REQUIRE(comment->type == LXB_DOM_NODE_TYPE_COMMENT);

    REQUIRE(lexborpp::get_deep_text(comment).empty());
    REQUIRE(lexborpp::get_deep_text(comment, "|").empty());
  }
}

TEST_CASE("node_walker traverses descendants depth first") {
  auto fixture = html_document_fixture{kHtml};

  auto* tree = require_node(fixture, "tree");
  REQUIRE(collect_ids(lexborpp::node_walker{tree}) ==
          std::vector<std::string>{"tree", "branch-a", "leaf-a", "branch-b", "leaf-b"});
  REQUIRE(collect_ids(lexborpp::node_walker{}) == std::vector<std::string>{});
}

TEST_CASE("sibling and attribute walkers preserve parser order") {
  auto fixture = html_document_fixture{kHtml};

  auto* tree = require_node(fixture, "tree");
  auto* first_child = lxb_dom_node_first_child(tree);
  REQUIRE(first_child != nullptr);
  REQUIRE(collect_ids(lexborpp::node_sibling_walker{first_child}) == std::vector<std::string>{"branch-a", "branch-b"});

  auto* attrs = require_node(fixture, "attrs");
  REQUIRE(collect_attr_names(lexborpp::attr_walker{attrs}) == std::vector<std::string>{"id", "class", "data-role", "title"});
  REQUIRE(collect_attr_values(lexborpp::attr_walker{attrs}) == std::vector<std::string>{"attrs", "alpha beta", "main", "Title"});

  auto* class_attr = find_attr(attrs, "class");
  REQUIRE(class_attr != nullptr);
  REQUIRE(collect_attr_names(lexborpp::attr_walker{class_attr}) == std::vector<std::string>{"class", "data-role", "title"});

  auto* text_node = lxb_dom_node_first_child(require_node(fixture, "text-only"));
  REQUIRE(text_node != nullptr);
  REQUIRE(collect_attr_names(lexborpp::attr_walker{text_node}) == std::vector<std::string>{});
}

TEST_CASE("tag_name returns representative tag names") {
  REQUIRE(lexborpp::tag_name(LXB_TAG_DIV) == "DIV");
  REQUIRE(lexborpp::tag_name(LXB_TAG__TEXT) == "TEXT");
  REQUIRE(lexborpp::tag_name(LXB_TAG_SEARCH) == "SEARCH");
  REQUIRE(lexborpp::tag_name(LXB_TAG_SELECTEDCONTENT) == "SELECTEDCONTENT");
  REQUIRE(lexborpp::tag_name(static_cast<lxb_tag_id_t>(999999)).empty());
}

TEST_CASE("Search and SelectedContent tags are available in selectors") {
  auto fixture = html_document_fixture{
    R"(<search id="search"><selectedcontent id="selected"></selectedcontent></search>)"};
  auto* root = fixture.document_node();
  auto* search = fixture.by_id("search");
  auto* selected = fixture.by_id("selected");
  REQUIRE(search != nullptr);
  REQUIRE(selected != nullptr);
  REQUIRE(lxb_dom_node_tag_id(search) == LXB_TAG_SEARCH);
  REQUIRE(lxb_dom_node_tag_id(selected) == LXB_TAG_SELECTEDCONTENT);

  REQUIRE(lexborpp::detail::lookup_tag_id("search") == LXB_TAG_SEARCH);
  REQUIRE(lexborpp::detail::lookup_tag_id("SEARCH") == LXB_TAG_SEARCH);
  REQUIRE(lexborpp::detail::lookup_tag_id("selectedcontent") == LXB_TAG_SELECTEDCONTENT);
  REQUIRE(lexborpp::detail::lookup_tag_id("SelectedContent") == LXB_TAG_SELECTEDCONTENT);
  REQUIRE(lexborpp::detail::lookup_tag_id("text") == LXB_TAG__UNDEF);

  for (auto const& entry : lexborpp::detail::kTagNameEntries) {
    CAPTURE(entry.name);
    REQUIRE(lexborpp::detail::lookup_tag_id(entry.name) == entry.id);
    REQUIRE(lexborpp::tag_name(entry.id) == entry.name);
  }

  auto search_result = lexborpp::query_selector(root, "search");
  REQUIRE(search_result.has_value());
  REQUIRE(search_result.value() == search);
  REQUIRE(lexborpp::query_selector<"selectedcontent">(root) == selected);
}

TEST_CASE("walkers compose with std ranges adaptors") {
  auto fixture = html_document_fixture{kHtml};

  auto* tree = require_node(fixture, "tree");
  auto const descendants = lexborpp::node_walker{tree};
  auto const descendant_ids =
      collect_ids(descendants
                  | std::views::filter([](lxb_dom_node_t* node) noexcept {
                      return lxb_dom_node_tag_id(node) == LXB_TAG_ARTICLE;
                    }));
  REQUIRE(descendant_ids == std::vector<std::string>{"branch-a", "branch-b"});

  auto* first_child = lxb_dom_node_first_child(tree);
  REQUIRE(first_child != nullptr);

  auto const sibling_ids =
      collect_ids(lexborpp::node_sibling_walker{first_child}
                  | std::views::drop(1)
                  | std::views::take(1));
  REQUIRE(sibling_ids == std::vector<std::string>{"branch-b"});

  auto const attr_names = lexborpp::attr_walker{require_node(fixture, "attrs")};
  auto const attrs =
      collect_strings(attr_names
                      | std::views::drop(1)
                      | std::views::take(2)
                      | std::views::transform([](lxb_dom_attr_t* attr) noexcept {
                          return std::string_view{lexborpp::to_name_string(attr)};
                        }));
  REQUIRE(attrs == std::vector<std::string>{"class", "data-role"});

  auto const found = std::ranges::find_if(
      lexborpp::node_sibling_walker{first_child},
      [](lxb_dom_node_t* node) noexcept {
        auto const id = lexborpp::get_attr_value(node, "id");
        return id.has_value() && *id == "branch-b";
      });
  REQUIRE(found != std::ranges::end(lexborpp::node_sibling_walker{first_child}));
  REQUIRE(*found == require_node(fixture, "branch-b"));
}

TEST_CASE("range adapters tag id clazz attr filter expected nodes") {
  auto fixture = html_document_fixture{kHtml};
  auto* body = fixture.body_node();
  REQUIRE(body != nullptr);

  SECTION("tag filters by tag id") {
    auto ids = collect_ids(lexborpp::node_walker{body} | lexborpp::tag<LXB_TAG_ARTICLE>);
    REQUIRE(ids == std::vector<std::string>{"branch-a", "branch-b"});
  }

  SECTION("tag accepts multiple tag ids with any-match semantics") {
    auto ids = collect_ids(lexborpp::node_walker{body} | lexborpp::tag<LXB_TAG_ARTICLE, LXB_TAG_P>);
    REQUIRE(ids == std::vector<std::string>{"branch-a", "branch-b", "class-target", "class-second"});
  }

  SECTION("tag ignores nullptr entries in arbitrary pointer ranges") {
    auto const nodes = std::array<lxb_dom_node_t*, 3>{nullptr, body, nullptr};
    auto ids = collect_ids(nodes | lexborpp::tag<LXB_TAG_BODY>);
    REQUIRE(ids == std::vector<std::string>{"body"});
  }

  SECTION("id filters by exact id attribute") {
    auto ids = collect_ids(lexborpp::node_walker{body} | lexborpp::id<"leaf-b">);
    REQUIRE(ids == std::vector<std::string>{"leaf-b"});

    auto missing = collect_ids(lexborpp::node_walker{body} | lexborpp::id<"missing-id">);
    REQUIRE(missing.empty());
  }

  SECTION("clazz filters by exact class attribute string") {
    auto exact_multi = collect_ids(lexborpp::node_walker{body} | lexborpp::clazz<"match target-class">);
    REQUIRE(exact_multi == std::vector<std::string>{"class-target"});

    auto exact_single = collect_ids(lexborpp::node_walker{body} | lexborpp::clazz<"match">);
    REQUIRE(exact_single == std::vector<std::string>{"class-second"});
  }

  SECTION("clazz accepts multiple class strings with any-match semantics") {
    auto ids =
        collect_ids(lexborpp::node_walker{body} | lexborpp::clazz<"match target-class", "match">);
    REQUIRE(ids == std::vector<std::string>{"class-target", "class-second"});
  }

  SECTION("attr filters by attribute name and value") {
    auto role_nodes = collect_ids(lexborpp::node_walker{body} | lexborpp::attr<"data-role", "main">);
    REQUIRE(role_nodes == std::vector<std::string>{"container", "attrs"});

    auto title_nodes = collect_ids(lexborpp::node_walker{body} | lexborpp::attr<"title", "Title">);
    REQUIRE(title_nodes == std::vector<std::string>{"attrs"});

    auto none = collect_ids(lexborpp::node_walker{body} | lexborpp::attr<"data-role", "sub">);
    REQUIRE(none.empty());
  }
}

TEST_CASE("attribute selector match types work correctly") {
  auto const html = R"HTML(
    <div id="container">
      <div id="lang-en" lang="en"></div>
      <div id="lang-en-us" lang="en-US"></div>
      <div id="title-main" title="main item"></div>
      <div id="href-prefix" href="https://example.com/page"></div>
      <div id="src-suffix" src="/images/photo.png"></div>
      <div id="text-contains" data-text="hello world"></div>
      <div id="dash-match" lang="en"></div>
      <div id="equals" data-val="exact"></div>
      <div id="exists-only" custom-attr=""></div>
    </div>
  )HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();

  SECTION("attribute equals (=)") {
    auto result = lexborpp::query_selector(root, "[data-val=exact]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "equals");

    // NTTP version
    auto node_nttp = lexborpp::query_selector<"[data-val=exact]">(root);
    REQUIRE(node_nttp != nullptr);
    REQUIRE(lexborpp::get_attr_value(node_nttp, "id") == "equals");
  }

  SECTION("attribute includes (~=)") {
    // "main item" should match "main" via whitespace token
    auto result = lexborpp::query_selector(root, "[title~=main]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "title-main");

    auto node_nttp = lexborpp::query_selector<"[title~=main]">(root);
    REQUIRE(node_nttp != nullptr);
    REQUIRE(lexborpp::get_attr_value(node_nttp, "id") == "title-main");

    // "main item" should also match "item"
    auto result2 = lexborpp::query_selector(root, "[title~=item]");
    REQUIRE(result2.has_value());
    auto* node2 = result2.value();
    REQUIRE(node2 != nullptr);
    REQUIRE(lexborpp::get_attr_value(node2, "id") == "title-main");
  }

  SECTION("attribute dash-prefix (|=)") {
    // "en" matches both "lang-en" (id=lang-en, lang=en) and "dash-match" (id=dash-match, lang=en)
    // via exact match, plus "lang-en-us" (lang=en-US) via dash-prefix.
    auto result = lexborpp::query_selector_all(root, "[lang|=en]");
    REQUIRE(result.has_value());
    auto results = result.value();
    REQUIRE(results.size() == 3);

    // First match in DOM order is "lang-en"
    REQUIRE(lexborpp::get_attr_value(results[0], "id") == "lang-en");

    auto results_nttp = lexborpp::query_selector_all<"[lang|=en]">(root);
    REQUIRE(results_nttp.size() == 3);
  }

  SECTION("attribute prefix (^=)") {
    auto result = lexborpp::query_selector(root, "[href^=https]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "href-prefix");

    auto node_nttp = lexborpp::query_selector<"[href^=https]">(root);
    REQUIRE(node_nttp != nullptr);
    REQUIRE(lexborpp::get_attr_value(node_nttp, "id") == "href-prefix");
  }

  SECTION("attribute suffix ($=)") {
    auto result = lexborpp::query_selector(root, "[src$=\".png\"]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "src-suffix");

    auto node_nttp = lexborpp::query_selector<"[src$=\".png\"]">(root);
    REQUIRE(node_nttp != nullptr);
    REQUIRE(lexborpp::get_attr_value(node_nttp, "id") == "src-suffix");
  }

  SECTION("attribute substring (*=)") {
    auto result = lexborpp::query_selector(root, "[data-text*=world]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "text-contains");

    auto node_nttp = lexborpp::query_selector<"[data-text*=world]">(root);
    REQUIRE(node_nttp != nullptr);
    REQUIRE(lexborpp::get_attr_value(node_nttp, "id") == "text-contains");
  }

  SECTION("attribute exists (no operator)") {
    auto result = lexborpp::query_selector(root, "[custom-attr]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "exists-only");

    auto node_nttp = lexborpp::query_selector<"[custom-attr]">(root);
    REQUIRE(node_nttp != nullptr);
    REQUIRE(lexborpp::get_attr_value(node_nttp, "id") == "exists-only");
  }

  SECTION("quoted attribute value with space") {
    auto result = lexborpp::query_selector(root, "[data-text=\"hello world\"]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "text-contains");

    auto node_nttp = lexborpp::query_selector<"[data-text=\"hello world\"]">(root);
    REQUIRE(node_nttp != nullptr);
    REQUIRE(lexborpp::get_attr_value(node_nttp, "id") == "text-contains");

    // Single-quoted version
    auto result2 = lexborpp::query_selector(root, "[data-text='hello world']");
    REQUIRE(result2.has_value());
    auto* node2 = result2.value();
    REQUIRE(node2 != nullptr);
    REQUIRE(lexborpp::get_attr_value(node2, "id") == "text-contains");
  }
}

TEST_CASE("runtime CSS parser rejects invalid selectors gracefully") {
  auto const html = R"HTML(<div id="a"><span></span></div>)HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();

  SECTION("pseudo-class returns unexpected") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "div:not(.foo)").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "div:not(.foo)").has_value());

    REQUIRE_FALSE(lexborpp::query_selector(root, ":first-child").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, ":first-child").has_value());
  }

  SECTION("pseudo-class with parentheses") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "div:nth-child(2)").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "div:nth-child(2)").has_value());
  }

  SECTION("malformed attribute selector") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "[id").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "[id").has_value());
  }

  SECTION("empty id selector") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "div#").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "div#").has_value());
  }

  SECTION("empty class selector") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "div.").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "div.").has_value());
  }

  SECTION("selector with unsupported operator after equals") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "[id!=x]").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "[id!=x]").has_value());
  }

  SECTION("valid selectors should still work") {
    auto result = lexborpp::query_selector(root, "div#a span");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
  }
}

TEST_CASE("CSS selector parser rejects malformed compounds and identifiers") {
  auto fixture = html_document_fixture{
    R"(<div id="target" class="a" data-x="y"></div>)"};
  auto* root = fixture.document_node();
  auto* target = fixture.by_id("target");
  REQUIRE(target != nullptr);

  SECTION("malformed compounds are rejected") {
    for (auto const* selector : {
           "div*", "*div", "[data-x=y]div", "div / span", "div/span",
           "#123", ".123", "1div", "[data-x=123]"}) {
      CAPTURE(selector);
      REQUIRE_FALSE(lexborpp::query_selector(root, selector).has_value());
      REQUIRE_FALSE(lexborpp::query_selector_all(root, selector).has_value());
    }
  }

  SECTION("valid compound selectors still match") {
    for (auto const* selector : {
           "div#target.a[data-x=y]", "*#target", "*.a#target"}) {
      CAPTURE(selector);
      auto result = lexborpp::query_selector(root, selector);
      REQUIRE(result.has_value());
      REQUIRE(result.value() == target);
    }
  }

  SECTION("NTTP valid compound selectors still match") {
    REQUIRE(lexborpp::query_selector<"div#target.a[data-x=y]">(root) == target);
    REQUIRE(lexborpp::query_selector<"*#target">(root) == target);
    REQUIRE(lexborpp::query_selector<"*.a#target">(root) == target);
  }
}

TEST_CASE("NTTP and runtime selectors produce identical results") {
  auto const html = R"HTML(
    <div id="root" class="alpha beta">
      <section id="s">
        <article id="a" class="card" data-role="main">
          <span class="x:y">A</span>
        </article>
        <article id="b" class="card"><em>B</em></article>
      </section>
      <p id="p" title='a"b' data-x="a\b">text</p>
    </div>
  )HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();

  require_runtime_matches_nttp<"div">(root);
  require_runtime_matches_nttp<"#root">(root);
  require_runtime_matches_nttp<".alpha">(root);
  require_runtime_matches_nttp<"div#root.alpha.beta">(root);
  require_runtime_matches_nttp<"*">(root);
  require_runtime_matches_nttp<"section > article">(root);
  require_runtime_matches_nttp<"section article.card">(root);
  require_runtime_matches_nttp<"article + article">(root);
  require_runtime_matches_nttp<"article ~ article">(root);
  require_runtime_matches_nttp<"article.card, p">(root);
  require_runtime_matches_nttp<"article[data-role=main] > span">(root);
  require_runtime_matches_nttp<R"(span.x\:y)">(root);
  require_runtime_matches_nttp<R"([title="a\"b"])">(root);
  require_runtime_matches_nttp<R"([data-x="a\\b"])">(root);
  require_runtime_matches_nttp<R"(#\72 oot)">(root);
  require_runtime_matches_nttp<"[data-role]">(root);
  require_runtime_matches_nttp<"[data-role~=main]">(root);
  require_runtime_matches_nttp<"[data-role|=main]">(root);
  require_runtime_matches_nttp<"[data-role^=ma]">(root);
  require_runtime_matches_nttp<"[data-role$=ain]">(root);
  require_runtime_matches_nttp<"[data-role*=ai]">(root);
  require_runtime_matches_nttp<"#missing">(root);

  auto index = lexborpp::document_id_index{root};
  for (auto const* selector : {"#root", "article.card", "#missing"}) {
    CAPTURE(selector);
    auto runtime_indexed = lexborpp::query_selector(root, selector, index);
    REQUIRE(runtime_indexed.has_value());
    REQUIRE(runtime_indexed.value() ==
            lexborpp::query_selector(root, selector));
  }
  REQUIRE(lexborpp::query_selector<"#root">(root, index) ==
          lexborpp::query_selector<"#root">(root));
  REQUIRE(lexborpp::query_selector<"#missing">(root, index) == nullptr);
}

TEST_CASE("indexed queries respect the search scope") {
  // インデックスが文書全体で構築されていても、サブツリー起点の検索は
  // サブツリー外のノードを返してはならない。
  auto const html = R"HTML(
    <div id="outer">
      <div id="inner"></div>
    </div>
    <div id="else"></div>
  )HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();
  auto index = lexborpp::document_id_index{root};

  auto subtree_result = lexborpp::query_selector(root, "#outer");
  REQUIRE(subtree_result.has_value());
  auto* subtree = subtree_result.value();
  REQUIRE(subtree != nullptr);

  SECTION("runtime query_selector does not leak outside the subtree") {
    // サブツリー外のノードは見つからない（expected に nullptr が入る）
    auto not_found = lexborpp::query_selector(subtree, "#else");
    REQUIRE(not_found.has_value());
    REQUIRE(not_found.value() == nullptr);

    auto not_found_indexed = lexborpp::query_selector(subtree, "#else", index);
    REQUIRE(not_found_indexed.has_value());
    REQUIRE(not_found_indexed.value() == nullptr);

    auto inner_result = lexborpp::query_selector(subtree, "#inner", index);
    REQUIRE(inner_result.has_value());
    auto* inner = inner_result.value();
    REQUIRE(inner != nullptr);
    REQUIRE(lexborpp::get_attr_value(inner, "id") == "inner");
  }

  SECTION("runtime query_selector_all does not leak outside the subtree") {
    auto empty_result = lexborpp::query_selector_all(subtree, "#else", index);
    REQUIRE(empty_result.has_value());
    REQUIRE(empty_result.value().empty());

    auto results_result = lexborpp::query_selector_all(subtree, "#inner", index);
    REQUIRE(results_result.has_value());
    auto results = results_result.value();
    REQUIRE(results.size() == 1);
    REQUIRE(lexborpp::get_attr_value(results[0], "id") == "inner");
  }

  SECTION("NTTP query_selector does not leak outside the subtree") {
    REQUIRE(lexborpp::query_selector<"#else">(subtree) == nullptr);
    REQUIRE(lexborpp::query_selector<"#else">(subtree, index) == nullptr);

    auto* inner = lexborpp::query_selector<"#inner">(subtree, index);
    REQUIRE(inner != nullptr);
    REQUIRE(lexborpp::get_attr_value(inner, "id") == "inner");
  }

  SECTION("NTTP query_selector_all does not leak outside the subtree") {
    REQUIRE(lexborpp::query_selector_all<"#else">(subtree, index).empty());

    auto results = lexborpp::query_selector_all<"#inner">(subtree, index);
    REQUIRE(results.size() == 1);
    REQUIRE(lexborpp::get_attr_value(results[0], "id") == "inner");
  }

  SECTION("descendant id outside subtree is not matched via ancestor chain") {
    // サブツリー内のノードを右端 id で検索するケース。インデックスは
    // 全体で構築されているのでスコープチェックが機能していることの確認。
    auto nested_result = lexborpp::query_selector(root, "#inner");
    REQUIRE(nested_result.has_value());
    auto* nested = nested_result.value();
    REQUIRE(nested != nullptr);

    auto via_index_result = lexborpp::query_selector(root, "div#outer #inner", index);
    REQUIRE(via_index_result.has_value());
    REQUIRE(via_index_result.value() == nested);

    auto via_subtree_index_result = lexborpp::query_selector(subtree, "#inner", index);
    REQUIRE(via_subtree_index_result.has_value());
    REQUIRE(via_subtree_index_result.value() == nested);
  }
}

TEST_CASE("set_text_content destroys nested descendants") {
  auto const html = R"HTML(<div id="a">old <b>nested <i>deep</i></b> tail</div>)HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();
  auto node_result = lexborpp::query_selector(root, "#a");
  REQUIRE(node_result.has_value());
  auto* node = node_result.value();
  REQUIRE(node != nullptr);

  REQUIRE(lexborpp::set_text_content(node, "NEW"));
  REQUIRE(lexborpp::get_deep_text(node) == "NEW");
  REQUIRE(lexborpp::outer_html(node) == R"(<div id="a">NEW</div>)");
}

TEST_CASE("empty quoted attribute values are valid selectors") {
  auto const html = R"HTML(
    <div id="empty" custom-attr=""></div>
    <div id="spaced" custom-attr=" "></div>
    <div id="missing"></div>
  )HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();

  SECTION("runtime parser accepts [attr=\"\"]") {
    auto result = lexborpp::query_selector(root, "[custom-attr=\"\"]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "empty");
  }

  SECTION("runtime parser rejects [attr=] without quotes") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "[custom-attr=]").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "[custom-attr=]").has_value());
  }

  SECTION("NTTP parser accepts [attr=\"\"]") {
    auto* node = lexborpp::query_selector<"[custom-attr=\"\"]">(root);
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "empty");
  }

  SECTION("quoted value with space") {
    auto result = lexborpp::query_selector(root, "[custom-attr=\" \"]");
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "spaced");
  }
}

TEST_CASE("CSS selector escapes are decoded in runtime and NTTP selectors") {
  auto const html = R"HTML(
    <div id="a:b" class="sm:flex" title='a"b' data-x="a\b"></div>
  )HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();
  auto* expected = fixture.by_id("a:b");
  REQUIRE(expected != nullptr);

  SECTION("runtime escaped colon in id and class") {
    auto id_result = lexborpp::query_selector(root, R"(#a\:b)");
    REQUIRE(id_result.has_value());
    REQUIRE(id_result.value() == expected);

    auto class_result = lexborpp::query_selector(root, R"(.sm\:flex)");
    REQUIRE(class_result.has_value());
    REQUIRE(class_result.value() == expected);
  }

  SECTION("runtime escaped quote and backslash in quoted attribute values") {
    auto quote_result = lexborpp::query_selector(root, R"([title="a\"b"])");
    REQUIRE(quote_result.has_value());
    REQUIRE(quote_result.value() == expected);

    auto backslash_result = lexborpp::query_selector(root, R"([data-x="a\\b"])");
    REQUIRE(backslash_result.has_value());
    REQUIRE(backslash_result.value() == expected);
  }

  SECTION("runtime hexadecimal escape") {
    auto result = lexborpp::query_selector(root, R"(#a\3A b)");
    REQUIRE(result.has_value());
    REQUIRE(result.value() == expected);
  }

  SECTION("runtime unquoted escaped attribute value") {
    auto result = lexborpp::query_selector(root, R"([data-x=a\\b])");
    REQUIRE(result.has_value());
    REQUIRE(result.value() == expected);
  }

  SECTION("runtime dangling escape is rejected") {
    auto result = lexborpp::query_selector(root, "#a\\");
    REQUIRE_FALSE(result.has_value());
  }

  SECTION("NTTP escaped colon in id and class") {
    REQUIRE(lexborpp::query_selector<R"(#a\:b)">(root) == expected);
    REQUIRE(lexborpp::query_selector<R"(.sm\:flex)">(root) == expected);
  }

  SECTION("NTTP escaped quote and backslash in quoted attribute values") {
    REQUIRE(lexborpp::query_selector<R"([title="a\"b"])">(root) == expected);
    REQUIRE(lexborpp::query_selector<R"([data-x="a\\b"])">(root) == expected);
  }

  SECTION("NTTP hexadecimal escape") {
    REQUIRE(lexborpp::query_selector<R"(#a\3A b)">(root) == expected);
  }

  SECTION("NTTP unquoted escaped attribute value") {
    REQUIRE(lexborpp::query_selector<R"([data-x=a\\b])">(root) == expected);
  }
}

TEST_CASE("document_id_index") {
  auto fixture = html_document_fixture{kHtml};
  auto* root = fixture.document_node();

  SECTION("build index from root node") {
    auto index = lexborpp::document_id_index{root};
    REQUIRE_FALSE(index.empty());
    REQUIRE(index.size() > 0);
  }

  SECTION("find by id") {
    auto index = lexborpp::document_id_index{root};
    auto* node = index.find("leaf-b");
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "leaf-b");
  }

  SECTION("find non-existent id returns nullptr") {
    auto index = lexborpp::document_id_index{root};
    REQUIRE(index.find("non-existent") == nullptr);
  }

  SECTION("contains checks") {
    auto index = lexborpp::document_id_index{root};
    REQUIRE(index.contains("leaf-b"));
    REQUIRE(index.contains("branch-a"));
    REQUIRE(index.contains("container"));
    REQUIRE_FALSE(index.contains("non-existent"));
  }

  SECTION("build from body node includes subtree ids") {
    auto index = lexborpp::document_id_index{fixture.body_node()};
    REQUIRE_FALSE(index.empty());
    REQUIRE(index.contains("body"));
  }

  SECTION("rebuild updates index") {
    auto index = lexborpp::document_id_index{root};
    auto const old_size = index.size();
    index.rebuild(root);
    REQUIRE(index.size() == old_size);
  }
}

TEST_CASE("document_id_index with NTTP query_selector") {
  auto fixture = html_document_fixture{kHtml};
  auto* root = fixture.document_node();
  auto index = lexborpp::document_id_index{root};

  SECTION("single id selector finds correct node") {
    auto* expected = lexborpp::get_element_by_id(root, "leaf-b");
    REQUIRE(expected != nullptr);

    auto* node = lexborpp::query_selector<"#leaf-b">(root, index);
    REQUIRE(node != nullptr);
    REQUIRE(node == expected);
  }

  SECTION("complex selector with id on rightmost compound") {
    auto* expected = lexborpp::get_element_by_id(root, "leaf-b");
    REQUIRE(expected != nullptr);

    auto* node = lexborpp::query_selector<"section#tree strong#leaf-b">(root, index);
    REQUIRE(node != nullptr);
    REQUIRE(node == expected);
  }

  SECTION("non-id selector falls back to walker") {
    auto* node = lexborpp::query_selector<"div.alpha">(root, index);
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "container");
  }

  SECTION("non-matching id returns nullptr") {
    auto* node = lexborpp::query_selector<"#non-existent-id">(root, index);
    REQUIRE(node == nullptr);
  }

  SECTION("query_selector_all with single id selector") {
    auto results = lexborpp::query_selector_all<"#leaf-b">(root, index);
    REQUIRE(results.size() == 1);
    REQUIRE(lexborpp::get_attr_value(results[0], "id") == "leaf-b");
  }

  SECTION("query_selector_all with complex selector falls back to walker") {
    auto results = lexborpp::query_selector_all<"p">(root, index);
    REQUIRE(results.size() >= 2);
  }
}

TEST_CASE("document_id_index with runtime query_selector") {
  auto fixture = html_document_fixture{kHtml};
  auto* root = fixture.document_node();
  auto index = lexborpp::document_id_index{root};

  SECTION("single id selector") {
    auto result = lexborpp::query_selector(root, "#leaf-b", index);
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "leaf-b");
  }

  SECTION("complex selector with id") {
    auto result = lexborpp::query_selector(root, "section#tree strong#leaf-b", index);
    REQUIRE(result.has_value());
    auto* node = result.value();
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "leaf-b");
  }

  SECTION("non-matching id returns nullptr in expected") {
    auto result = lexborpp::query_selector(root, "#non-existent", index);
    REQUIRE(result.has_value());
    REQUIRE(result.value() == nullptr);
  }

  SECTION("empty selector returns unexpected") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "", index).has_value());
  }

  SECTION("nullptr node returns unexpected") {
    REQUIRE_FALSE(lexborpp::query_selector(nullptr, "#leaf-b", index).has_value());
  }

  SECTION("query_selector_all with single id") {
    auto result = lexborpp::query_selector_all(root, "#leaf-b", index);
    REQUIRE(result.has_value());
    auto results = result.value();
    REQUIRE(results.size() == 1);
    REQUIRE(lexborpp::get_attr_value(results[0], "id") == "leaf-b");
  }

  SECTION("query_selector_all with complex selector") {
    auto result = lexborpp::query_selector_all(root, "p", index);
    REQUIRE(result.has_value());
    REQUIRE(result.value().size() >= 2);
  }

  SECTION("results match between indexed and non-indexed queries") {
    auto with_index_result = lexborpp::query_selector(root, "section#tree strong#leaf-b", index);
    auto without_result = lexborpp::query_selector(root, "section#tree strong#leaf-b");
    REQUIRE(with_index_result.has_value());
    REQUIRE(without_result.has_value());
    REQUIRE(with_index_result.value() == without_result.value());
  }
}

TEST_CASE("document_id_index registers only the first duplicate id") {
  auto fixture = html_document_fixture{
    R"(<div><p id="dup">first</p><p id="dup">second</p><span id="solo">x</span></div>)"};
  auto* root = fixture.document_node();

  auto index = lexborpp::document_id_index{root};
  // 重複 id は最初に見つかった (DFS 順) ノードのみ登録する。
  auto first_dup_result = lexborpp::query_selector(root, "p");
  REQUIRE(first_dup_result.has_value());
  auto* first_dup = first_dup_result.value();
  REQUIRE(first_dup != nullptr);
  REQUIRE(index.size() == 2);
  REQUIRE(index.find("dup") == first_dup);
  REQUIRE(lexborpp::get_attr_value(index.find("dup"), "id") == "dup");

  SECTION("indexed query also resolves to the first node") {
    auto node_result = lexborpp::query_selector(root, "#dup", index);
    REQUIRE(node_result.has_value());
    REQUIRE(node_result.value() == first_dup);
  }

  SECTION("rebuild keeps first-wins semantics") {
    index.rebuild(root);
    REQUIRE(index.find("dup") == first_dup);
  }
}

TEST_CASE("indexed queries fall back for ambiguous ids") {
  auto fixture = html_document_fixture{
    R"(<div><i id="dup"></i><i id="dup" class="wanted"></i></div>)"};
  auto* root = fixture.document_node();
  auto index = lexborpp::document_id_index{root};

  auto first_dup = lexborpp::query_selector(root, "#dup");
  REQUIRE(first_dup.has_value());
  REQUIRE(first_dup.value() != nullptr);
  REQUIRE(index.find("dup") == first_dup.value());
  REQUIRE(index.is_ambiguous("dup"));

  for (auto const* selector : {"#dup", "#dup.wanted"}) {
    CAPTURE(selector);

    auto plain_first = lexborpp::query_selector(root, selector);
    auto indexed_first = lexborpp::query_selector(root, selector, index);
    REQUIRE(plain_first.has_value());
    REQUIRE(indexed_first.has_value());
    REQUIRE(indexed_first.value() == plain_first.value());

    auto plain_all = lexborpp::query_selector_all(root, selector);
    auto indexed_all = lexborpp::query_selector_all(root, selector, index);
    REQUIRE(plain_all.has_value());
    REQUIRE(indexed_all.has_value());
    REQUIRE(indexed_all.value() == plain_all.value());
  }

  REQUIRE(lexborpp::query_selector_all<"#dup">(root).size() == 2);
  REQUIRE(lexborpp::has_class(
    lexborpp::query_selector<"#dup.wanted">(root), "wanted"));
  REQUIRE(lexborpp::query_selector<"#dup">(root, index)
    == lexborpp::query_selector<"#dup">(root));
  REQUIRE(lexborpp::query_selector<"#dup.wanted">(root, index)
    == lexborpp::query_selector<"#dup.wanted">(root));
  REQUIRE(lexborpp::query_selector_all<"#dup">(root, index)
    == lexborpp::query_selector_all<"#dup">(root));
  REQUIRE(lexborpp::query_selector_all<"#dup.wanted">(root, index)
    == lexborpp::query_selector_all<"#dup.wanted">(root));
}

TEST_CASE("indexed queries require the index root to cover the query scope") {
  auto fixture = html_document_fixture{
    R"(<section id="outside"><i id="dup"></i></section>
       <section id="inside"><i id="dup" class="wanted"></i></section>)"};
  auto* root = fixture.document_node();
  auto* inside = fixture.by_id("inside");
  auto* outside = fixture.by_id("outside");
  auto document_index = lexborpp::document_id_index{root};
  auto inside_index = lexborpp::document_id_index{inside};

  REQUIRE(document_index.covers_scope(inside));
  REQUIRE_FALSE(inside_index.covers_scope(root));
  REQUIRE_FALSE(inside_index.covers_scope(outside));

  for (auto const* selector : {"#dup", "#dup.wanted"}) {
    CAPTURE(selector);

    auto runtime_plain = lexborpp::query_selector(inside, selector);
    auto runtime_indexed =
      lexborpp::query_selector(inside, selector, document_index);
    REQUIRE(runtime_plain.has_value());
    REQUIRE(runtime_indexed.has_value());
    REQUIRE(runtime_indexed.value() == runtime_plain.value());

    auto runtime_all_plain =
      lexborpp::query_selector_all(inside, selector);
    auto runtime_all_indexed =
      lexborpp::query_selector_all(inside, selector, document_index);
    REQUIRE(runtime_all_plain.has_value());
    REQUIRE(runtime_all_indexed.has_value());
    REQUIRE(runtime_all_indexed.value() == runtime_all_plain.value());

    auto reverse_plain = lexborpp::query_selector(root, selector);
    auto reverse_indexed =
      lexborpp::query_selector(root, selector, inside_index);
    REQUIRE(reverse_plain.has_value());
    REQUIRE(reverse_indexed.has_value());
    REQUIRE(reverse_indexed.value() == reverse_plain.value());

    auto reverse_all_plain =
      lexborpp::query_selector_all(root, selector);
    auto reverse_all_indexed =
      lexborpp::query_selector_all(root, selector, inside_index);
    REQUIRE(reverse_all_plain.has_value());
    REQUIRE(reverse_all_indexed.has_value());
    REQUIRE(reverse_all_indexed.value() == reverse_all_plain.value());
  }

  REQUIRE(lexborpp::query_selector<"#dup">(inside, document_index)
    == lexborpp::query_selector<"#dup">(inside));
  REQUIRE(lexborpp::query_selector<"#dup.wanted">(inside, document_index)
    == lexborpp::query_selector<"#dup.wanted">(inside));
  REQUIRE(lexborpp::query_selector_all<"#dup">(inside, document_index)
    == lexborpp::query_selector_all<"#dup">(inside));
  REQUIRE(lexborpp::query_selector_all<"#dup.wanted">(
      inside, document_index)
    == lexborpp::query_selector_all<"#dup.wanted">(inside));
  REQUIRE(lexborpp::query_selector<"#dup">(root, inside_index)
    == lexborpp::query_selector<"#dup">(root));
  REQUIRE(lexborpp::query_selector<"#dup.wanted">(root, inside_index)
    == lexborpp::query_selector<"#dup.wanted">(root));
  REQUIRE(lexborpp::query_selector_all<"#dup">(root, inside_index)
    == lexborpp::query_selector_all<"#dup">(root));
  REQUIRE(lexborpp::query_selector_all<"#dup.wanted">(root, inside_index)
    == lexborpp::query_selector_all<"#dup.wanted">(root));
}

TEST_CASE("document_id_index goes stale after DOM edits until rebuild") {
  auto fixture = html_document_fixture{R"(<div id="target"><b>hi</b></div>)"};
  auto* root = fixture.document_node();
  auto index = lexborpp::document_id_index{root};

  auto* target = index.find("target");
  REQUIRE(target != nullptr);

  // id を書き換えてもスナップショットは追従しない。
  REQUIRE(lexborpp::set_attr(lexborpp::as_element(target), "id", "renamed"));
  SECTION("stale snapshot still serves the old key and misses the new one") {
    REQUIRE(index.find("target") == target);
    REQUIRE(index.find("renamed") == nullptr);
  }

  SECTION("rebuild picks up the new id") {
    index.rebuild(root);
    REQUIRE(index.find("target") == nullptr);
    REQUIRE(index.find("renamed") == target);

    auto found_result = lexborpp::query_selector(root, "#renamed", index);
    REQUIRE(found_result.has_value());
    REQUIRE(found_result.value() == target);
  }
}

TEST_CASE("serialize and attribute helpers tolerate null nodes") {
  SECTION("outer_html(nullptr) returns empty string") {
    REQUIRE(lexborpp::outer_html(nullptr).empty());
  }

  SECTION("inner_html(nullptr) returns empty string") {
    REQUIRE(lexborpp::inner_html(nullptr).empty());
  }

  SECTION("set_attr(nullptr) returns false") {
    REQUIRE_FALSE(lexborpp::set_attr(nullptr, "id", "x"));
  }
}

TEST_CASE("non-element nodes fail safely on element-only operations") {
  auto fixture = html_document_fixture{R"(<div id="host"><p>old</p><!--note--></div>)"};
  auto* root = fixture.document_node();

  auto p_result = lexborpp::query_selector(root, "p");
  REQUIRE(p_result.has_value());
  auto* p = p_result.value();
  REQUIRE(p != nullptr);

  auto* text = lxb_dom_node_first_child(p);
  REQUIRE(text != nullptr);
  REQUIRE(text->type == LXB_DOM_NODE_TYPE_TEXT);

  lxb_dom_node_t* comment = nullptr;
  for (auto* node : lexborpp::node_walker{root}) {
    if (node->type == LXB_DOM_NODE_TYPE_COMMENT) {
      comment = node;
      break;
    }
  }
  REQUIRE(comment != nullptr);

  SECTION("as_element returns nullptr for non-element nodes") {
    REQUIRE(lexborpp::as_element(text) == nullptr);
    REQUIRE(lexborpp::as_element(comment) == nullptr);

    lxb_dom_node_t const* const_text = text;
    REQUIRE(lexborpp::as_element(const_text) == nullptr);
  }

  SECTION("set_attr via a text node cast fails") {
    REQUIRE_FALSE(lexborpp::set_attr(lexborpp::as_element(text), "data-x", "1"));
  }

  SECTION("set_text_content on a text node fails and keeps the DOM intact") {
    REQUIRE_FALSE(lexborpp::set_text_content(text, "new"));
    REQUIRE(lexborpp::outer_html(p) == "<p>old</p>");
  }

  SECTION("set_text_content on a comment node fails") {
    REQUIRE_FALSE(lexborpp::set_text_content(comment, "new"));
  }
}

TEST_CASE("SVG text elements are found by type selectors") {
  auto fixture = html_document_fixture{R"(<svg><text id="svg-text">hi</text></svg>)"};
  auto* root = fixture.document_node();

  SECTION("runtime type selector") {
    auto result = lexborpp::query_selector(root, "text");
    REQUIRE(result.has_value());
    REQUIRE(result.value() != nullptr);
    REQUIRE(lexborpp::get_attr_value(result.value(), "id") == "svg-text");

    auto nested = lexborpp::query_selector(root, "svg text");
    REQUIRE(nested.has_value());
    REQUIRE(nested.value() == result.value());
  }

  SECTION("NTTP type selector") {
    auto* node = lexborpp::query_selector<"text">(root);
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "svg-text");
    REQUIRE(lexborpp::query_selector<"svg text">(root) == node);
  }
}

TEST_CASE("empty expected values never match for substring-like operators") {
  auto fixture = html_document_fixture{
    R"(<p id="empty" data-x=""></p><p id="full" data-x="abc"></p>)"};
  auto* root = fixture.document_node();

  SECTION("runtime ^= $= *= with empty value match nothing") {
    for (auto const* sel : {"[data-x^=\"\"]", "[data-x$=\"\"]", "[data-x*=\"\"]"}) {
      auto result = lexborpp::query_selector(root, sel);
      REQUIRE(result.has_value());
      REQUIRE(result.value() == nullptr);
    }
  }

  SECTION("runtime = with empty value still matches") {
    auto result = lexborpp::query_selector(root, "[data-x=\"\"]");
    REQUIRE(result.has_value());
    REQUIRE(lexborpp::get_attr_value(result.value(), "id") == "empty");
  }

  SECTION("NTTP ^= $= *= with empty value match nothing") {
    REQUIRE(lexborpp::query_selector<"[data-x^=\"\"]">(root) == nullptr);
    REQUIRE(lexborpp::query_selector<"[data-x$=\"\"]">(root) == nullptr);
    REQUIRE(lexborpp::query_selector<"[data-x*=\"\"]">(root) == nullptr);
  }

  SECTION("NTTP = with empty value still matches") {
    auto* node = lexborpp::query_selector<"[data-x=\"\"]">(root);
    REQUIRE(node != nullptr);
    REQUIRE(lexborpp::get_attr_value(node, "id") == "empty");
  }
}

TEST_CASE("runtime parser rejects trailing commas like the NTTP parser") {
  auto fixture = html_document_fixture{R"(<div id="a"><span></span></div>)"};
  auto* root = fixture.document_node();

  SECTION("trailing comma is invalid") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "div,").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "div,").has_value());
  }

  SECTION("trailing comma with spaces is invalid") {
    REQUIRE_FALSE(lexborpp::query_selector(root, "div,   ").has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, "div,   ").has_value());
  }

  SECTION("comma between groups stays valid") {
    auto result = lexborpp::query_selector(root, "div, span");
    REQUIRE(result.has_value());
    REQUIRE(result.value() != nullptr);
  }
}

TEST_CASE("runtime selector limits are rejected with invalid_argument") {
  auto fixture = html_document_fixture{R"(<div id="a"></div>)"};
  auto* root = fixture.document_node();

  SECTION("selector longer than 256 bytes is rejected") {
    auto const too_long = std::string(257, 'a');
    REQUIRE_FALSE(lexborpp::query_selector(root, too_long).has_value());
    REQUIRE_FALSE(lexborpp::query_selector_all(root, too_long).has_value());
  }

  SECTION("a 256-byte selector is accepted") {
    auto const ok = std::string(256, 'a');
    auto result = lexborpp::query_selector(root, ok);
    REQUIRE(result.has_value());
    REQUIRE(result.value() == nullptr);
  }

  SECTION("more than 32 groups is rejected") {
    auto too_many = std::string{};
    for (auto i = 0; i < 33; ++i) {
      too_many += "a,";
    }
    too_many.pop_back();
    REQUIRE_FALSE(lexborpp::query_selector(root, too_many).has_value());
  }
}

#ifndef __EMSCRIPTEN__
TEST_CASE("indexed query_selector_all converts OOM into not_enough_memory") {
  auto fixture = html_document_fixture{R"(<span id="s1">x</span>)"};
  auto* root = fixture.document_node();
  auto index = lexborpp::document_id_index{root};

  SECTION("fast path (id in the rightmost compound)") {
    // インデックス fast path の要素 1 つ分の vector 確保も
    // noexcept 境界から terminate せず expected のエラーに変換されること。
    auto result = [&] {
      auto const fail = allocation_failure_scope{};
      return lexborpp::query_selector_all(root, "#s1", index);
    }();
    REQUIRE_FALSE(result.has_value());
    REQUIRE(result.error() == std::errc::not_enough_memory);
  }

  SECTION("slow path (scan)") {
    auto result = [&] {
      auto const fail = allocation_failure_scope{};
      return lexborpp::query_selector_all(root, "span", index);
    }();
    REQUIRE_FALSE(result.has_value());
    REQUIRE(result.error() == std::errc::not_enough_memory);
  }
}

TEST_CASE("predicate helpers only declare noexcept for nothrow predicates") {
  auto fixture = html_document_fixture{R"(<div id="a"><span id="b">x</span></div>)"};
  auto* root = fixture.document_node();

  auto nothrow_op = [](lxb_dom_node_t*) noexcept { return false; };
  auto throwing_op = [](lxb_dom_node_t*) -> bool { throw std::runtime_error{"predicate failed"}; };

  static_assert(noexcept(lexborpp::get_following_element_by_op(root, nothrow_op)));
  static_assert(!noexcept(lexborpp::get_following_element_by_op(root, throwing_op)));
  static_assert(noexcept(lexborpp::get_sibling_element_by_op(root, nothrow_op)));
  static_assert(!noexcept(lexborpp::get_sibling_element_by_op(root, throwing_op)));

  REQUIRE_THROWS_AS(
    lexborpp::get_following_element_by_op(root, throwing_op), std::runtime_error);
  REQUIRE_THROWS_AS(
    lexborpp::get_sibling_element_by_op(root, throwing_op), std::runtime_error);
}

TEST_CASE("serialization propagates OOM instead of returning partial output") {
  auto html = std::string{R"(<div id="target">)"};
  html.append(600, 'x');
  html += R"(<span>second</span>third</div>)";
  auto fixture = html_document_fixture{html};
  auto* target = fixture.by_id("target");
  REQUIRE(target != nullptr);

  auto propagated_bad_alloc = false;

  SECTION("outer_html") {
    {
      auto const fail = allocation_failure_scope{true};
      try {
        std::ignore = lexborpp::outer_html(target);
      } catch (std::bad_alloc const&) {
        propagated_bad_alloc = true;
      }
    }
    REQUIRE(propagated_bad_alloc);
  }

  SECTION("inner_html") {
    {
      auto const fail = allocation_failure_scope{true};
      try {
        std::ignore = lexborpp::inner_html(target);
      } catch (std::bad_alloc const&) {
        propagated_bad_alloc = true;
      }
    }
    REQUIRE(propagated_bad_alloc);
  }
}

TEST_CASE("document_id_index::rebuild preserves previous snapshot on OOM") {
  auto fixture_a = html_document_fixture{R"(<div id="orig"><span id="child">a</span></div>)"};
  auto fixture_b = html_document_fixture{R"(<div id="b1"><span id="b2">b</span></div>)"};
  auto* const root_a = fixture_a.document_node();
  auto* const root_b = fixture_b.document_node();
  auto* const orig = fixture_a.by_id("orig");
  auto* const b1 = fixture_b.by_id("b1");
  REQUIRE(orig != nullptr);
  REQUIRE(b1 != nullptr);

  auto index = lexborpp::document_id_index{root_a};
  REQUIRE(index.size() == 2);
  REQUIRE(index.covers_scope(root_a));
  REQUIRE_FALSE(index.covers_scope(root_b));

  for (auto const after_first : {false, true}) {
    CAPTURE(after_first);
    auto threw_bad_alloc = false;
    {
      auto const fail = allocation_failure_scope{after_first};
      try {
        index.rebuild(root_b);
      } catch (std::bad_alloc const&) {
        threw_bad_alloc = true;
      }
    }
    REQUIRE(threw_bad_alloc);
    REQUIRE(index.size() == 2);
    REQUIRE(index.find("orig") == orig);
    REQUIRE(index.find("b1") == nullptr);
    REQUIRE(index.covers_scope(root_a));
    REQUIRE_FALSE(index.covers_scope(root_b));

    auto const fallback = lexborpp::query_selector(root_b, "#b1", index);
    REQUIRE(fallback.has_value());
    REQUIRE(fallback.value() == b1);
  }
}
#endif

TEST_CASE("indexed queries match normal scans for every combinator") {
  auto const html = R"HTML(
    <div id="wrap">
      <i id="a"></i><span id="s1"></span><span id="s2"></span>
      <em id="e"><span id="s3"></span></em>
    </div>
    <section id="sec"><p id="deep">x</p></section>
  )HTML";
  auto fixture = html_document_fixture{html};
  auto* root = fixture.document_node();
  auto index = lexborpp::document_id_index{root};

  auto collect_ids = [](std::vector<lxb_dom_node_t*> const& nodes) {
    auto ids = std::vector<std::string>{};
    for (auto* node : nodes) {
      ids.push_back(std::string{lexborpp::get_attr_value(node, "id").value_or("")});
    }
    return ids;
  };

  SECTION("runtime adjacent sibling (#a + span)") {
    auto plain = lexborpp::query_selector(root, "#a + span");
    auto indexed = lexborpp::query_selector(root, "#a + span", index);
    REQUIRE(plain.has_value());
    REQUIRE(indexed.has_value());
    REQUIRE(plain.value() != nullptr);
    REQUIRE(indexed.value() == plain.value());
    REQUIRE(lexborpp::get_attr_value(indexed.value(), "id") == "s1");

    auto all_plain = lexborpp::query_selector_all(root, "#a + span");
    auto all_indexed = lexborpp::query_selector_all(root, "#a + span", index);
    REQUIRE(all_plain.has_value());
    REQUIRE(all_indexed.has_value());
    REQUIRE(collect_ids(all_indexed.value()) == collect_ids(all_plain.value()));
    REQUIRE(collect_ids(all_indexed.value()) == std::vector<std::string>{"s1"});
  }

  SECTION("runtime following sibling (#a ~ span)") {
    auto plain = lexborpp::query_selector(root, "#a ~ span");
    auto indexed = lexborpp::query_selector(root, "#a ~ span", index);
    REQUIRE(plain.has_value());
    REQUIRE(indexed.has_value());
    REQUIRE(indexed.value() == plain.value());
    REQUIRE(lexborpp::get_attr_value(indexed.value(), "id") == "s1");

    auto all_indexed = lexborpp::query_selector_all(root, "#a ~ span", index);
    REQUIRE(all_indexed.has_value());
    REQUIRE(collect_ids(all_indexed.value()) == std::vector<std::string>{"s1", "s2"});
  }

  SECTION("runtime descendant with id in a non-rightmost compound (#wrap span)") {
    auto plain = lexborpp::query_selector(root, "#wrap span");
    auto indexed = lexborpp::query_selector(root, "#wrap span", index);
    REQUIRE(plain.has_value());
    REQUIRE(indexed.has_value());
    REQUIRE(indexed.value() == plain.value());
    REQUIRE(lexborpp::get_attr_value(indexed.value(), "id") == "s1");

    auto all_indexed = lexborpp::query_selector_all(root, "#wrap span", index);
    REQUIRE(all_indexed.has_value());
    REQUIRE(collect_ids(all_indexed.value()) == std::vector<std::string>{"s1", "s2", "s3"});
  }

  SECTION("runtime id in the rightmost compound keeps the fast path") {
    auto plain = lexborpp::query_selector(root, "section > p#deep");
    auto indexed = lexborpp::query_selector(root, "section > p#deep", index);
    REQUIRE(plain.has_value());
    REQUIRE(indexed.has_value());
    REQUIRE(plain.value() != nullptr);
    REQUIRE(indexed.value() == plain.value());
    REQUIRE(lexborpp::get_attr_value(indexed.value(), "id") == "deep");
  }

  SECTION("NTTP matches normal scans for every combinator") {
    REQUIRE(lexborpp::query_selector<"#a + span">(root, index)
      == lexborpp::query_selector<"#a + span">(root));
    REQUIRE(lexborpp::get_attr_value(lexborpp::query_selector<"#a + span">(root), "id") == "s1");

    REQUIRE(lexborpp::query_selector<"#a ~ span">(root, index)
      == lexborpp::query_selector<"#a ~ span">(root));

    REQUIRE(lexborpp::query_selector<"#wrap span">(root, index)
      == lexborpp::query_selector<"#wrap span">(root));

    auto all_siblings = lexborpp::query_selector_all<"#a ~ span">(root, index);
    REQUIRE(collect_ids(all_siblings) == std::vector<std::string>{"s1", "s2"});

    auto all_wrap = lexborpp::query_selector_all<"#wrap span">(root, index);
    REQUIRE(collect_ids(all_wrap) == std::vector<std::string>{"s1", "s2", "s3"});

    REQUIRE(lexborpp::query_selector<"section > p#deep">(root, index)
      == lexborpp::query_selector<"section > p#deep">(root));
  }
}

