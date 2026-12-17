#ifndef LEXBORPP_TAG_NAME_HPP_
#define LEXBORPP_TAG_NAME_HPP_

#include <array>
#include <cstddef>
#include <string_view>

#include "lexbor/dom/dom.h"

namespace lexborpp {
namespace detail {

/**
 * @brief Lexbor のタグ ID と大文字の代表名の対応表です。
 *
 * `tag_name()` と NTTP / runtime の型 selector 最適化で共有します。
 */
struct tag_name_entry {
  std::string_view name;
  lxb_tag_id_t id;
};

constexpr auto ascii_lower(char const c) noexcept -> char {
  if (c >= 'A' && c <= 'Z') {
    return static_cast<char>(c - 'A' + 'a');
  }
  return c;
}

constexpr auto compare_tag_name_ci(
  std::string_view const lhs, std::string_view const rhs) noexcept -> int {
  auto const length = lhs.size() < rhs.size() ? lhs.size() : rhs.size();
  for (auto i = std::size_t{0}; i < length; ++i) {
    auto const l = ascii_lower(lhs[i]);
    auto const r = ascii_lower(rhs[i]);
    if (l < r) return -1;
    if (l > r) return 1;
  }
  if (lhs.size() < rhs.size()) return -1;
  if (lhs.size() > rhs.size()) return 1;
  return 0;
}

inline constexpr std::array<tag_name_entry, 192> kTagNameEntries{{
    {"A", LXB_TAG_A},
    {"ABBR", LXB_TAG_ABBR},
    {"ACRONYM", LXB_TAG_ACRONYM},
    {"ADDRESS", LXB_TAG_ADDRESS},
    {"ALTGLYPH", LXB_TAG_ALTGLYPH},
    {"ALTGLYPHDEF", LXB_TAG_ALTGLYPHDEF},
    {"ALTGLYPHITEM", LXB_TAG_ALTGLYPHITEM},
    {"ANIMATECOLOR", LXB_TAG_ANIMATECOLOR},
    {"ANIMATEMOTION", LXB_TAG_ANIMATEMOTION},
    {"ANIMATETRANSFORM", LXB_TAG_ANIMATETRANSFORM},
    {"ANNOTATION_XML", LXB_TAG_ANNOTATION_XML},
    {"APPLET", LXB_TAG_APPLET},
    {"AREA", LXB_TAG_AREA},
    {"ARTICLE", LXB_TAG_ARTICLE},
    {"ASIDE", LXB_TAG_ASIDE},
    {"AUDIO", LXB_TAG_AUDIO},
    {"B", LXB_TAG_B},
    {"BASE", LXB_TAG_BASE},
    {"BASEFONT", LXB_TAG_BASEFONT},
    {"BDI", LXB_TAG_BDI},
    {"BDO", LXB_TAG_BDO},
    {"BGSOUND", LXB_TAG_BGSOUND},
    {"BIG", LXB_TAG_BIG},
    {"BLINK", LXB_TAG_BLINK},
    {"BLOCKQUOTE", LXB_TAG_BLOCKQUOTE},
    {"BODY", LXB_TAG_BODY},
    {"BR", LXB_TAG_BR},
    {"BUTTON", LXB_TAG_BUTTON},
    {"CANVAS", LXB_TAG_CANVAS},
    {"CAPTION", LXB_TAG_CAPTION},
    {"CENTER", LXB_TAG_CENTER},
    {"CITE", LXB_TAG_CITE},
    {"CLIPPATH", LXB_TAG_CLIPPATH},
    {"CODE", LXB_TAG_CODE},
    {"COL", LXB_TAG_COL},
    {"COLGROUP", LXB_TAG_COLGROUP},
    {"DATA", LXB_TAG_DATA},
    {"DATALIST", LXB_TAG_DATALIST},
    {"DD", LXB_TAG_DD},
    {"DEL", LXB_TAG_DEL},
    {"DESC", LXB_TAG_DESC},
    {"DETAILS", LXB_TAG_DETAILS},
    {"DFN", LXB_TAG_DFN},
    {"DIALOG", LXB_TAG_DIALOG},
    {"DIR", LXB_TAG_DIR},
    {"DIV", LXB_TAG_DIV},
    {"DL", LXB_TAG_DL},
    {"DT", LXB_TAG_DT},
    {"EM", LXB_TAG_EM},
    {"EMBED", LXB_TAG_EMBED},
    {"FEBLEND", LXB_TAG_FEBLEND},
    {"FECOLORMATRIX", LXB_TAG_FECOLORMATRIX},
    {"FECOMPONENTTRANSFER", LXB_TAG_FECOMPONENTTRANSFER},
    {"FECOMPOSITE", LXB_TAG_FECOMPOSITE},
    {"FECONVOLVEMATRIX", LXB_TAG_FECONVOLVEMATRIX},
    {"FEDIFFUSELIGHTING", LXB_TAG_FEDIFFUSELIGHTING},
    {"FEDISPLACEMENTMAP", LXB_TAG_FEDISPLACEMENTMAP},
    {"FEDISTANTLIGHT", LXB_TAG_FEDISTANTLIGHT},
    {"FEDROPSHADOW", LXB_TAG_FEDROPSHADOW},
    {"FEFLOOD", LXB_TAG_FEFLOOD},
    {"FEFUNCA", LXB_TAG_FEFUNCA},
    {"FEFUNCB", LXB_TAG_FEFUNCB},
    {"FEFUNCG", LXB_TAG_FEFUNCG},
    {"FEFUNCR", LXB_TAG_FEFUNCR},
    {"FEGAUSSIANBLUR", LXB_TAG_FEGAUSSIANBLUR},
    {"FEIMAGE", LXB_TAG_FEIMAGE},
    {"FEMERGE", LXB_TAG_FEMERGE},
    {"FEMERGENODE", LXB_TAG_FEMERGENODE},
    {"FEMORPHOLOGY", LXB_TAG_FEMORPHOLOGY},
    {"FEOFFSET", LXB_TAG_FEOFFSET},
    {"FEPOINTLIGHT", LXB_TAG_FEPOINTLIGHT},
    {"FESPECULARLIGHTING", LXB_TAG_FESPECULARLIGHTING},
    {"FESPOTLIGHT", LXB_TAG_FESPOTLIGHT},
    {"FETILE", LXB_TAG_FETILE},
    {"FETURBULENCE", LXB_TAG_FETURBULENCE},
    {"FIELDSET", LXB_TAG_FIELDSET},
    {"FIGCAPTION", LXB_TAG_FIGCAPTION},
    {"FIGURE", LXB_TAG_FIGURE},
    {"FONT", LXB_TAG_FONT},
    {"FOOTER", LXB_TAG_FOOTER},
    {"FOREIGNOBJECT", LXB_TAG_FOREIGNOBJECT},
    {"FORM", LXB_TAG_FORM},
    {"FRAME", LXB_TAG_FRAME},
    {"FRAMESET", LXB_TAG_FRAMESET},
    {"GLYPHREF", LXB_TAG_GLYPHREF},
    {"H1", LXB_TAG_H1},
    {"H2", LXB_TAG_H2},
    {"H3", LXB_TAG_H3},
    {"H4", LXB_TAG_H4},
    {"H5", LXB_TAG_H5},
    {"H6", LXB_TAG_H6},
    {"HEAD", LXB_TAG_HEAD},
    {"HEADER", LXB_TAG_HEADER},
    {"HGROUP", LXB_TAG_HGROUP},
    {"HR", LXB_TAG_HR},
    {"HTML", LXB_TAG_HTML},
    {"I", LXB_TAG_I},
    {"IFRAME", LXB_TAG_IFRAME},
    {"IMAGE", LXB_TAG_IMAGE},
    {"IMG", LXB_TAG_IMG},
    {"INPUT", LXB_TAG_INPUT},
    {"INS", LXB_TAG_INS},
    {"ISINDEX", LXB_TAG_ISINDEX},
    {"KBD", LXB_TAG_KBD},
    {"KEYGEN", LXB_TAG_KEYGEN},
    {"LABEL", LXB_TAG_LABEL},
    {"LEGEND", LXB_TAG_LEGEND},
    {"LI", LXB_TAG_LI},
    {"LINEARGRADIENT", LXB_TAG_LINEARGRADIENT},
    {"LINK", LXB_TAG_LINK},
    {"LISTING", LXB_TAG_LISTING},
    {"MAIN", LXB_TAG_MAIN},
    {"MALIGNMARK", LXB_TAG_MALIGNMARK},
    {"MAP", LXB_TAG_MAP},
    {"MARK", LXB_TAG_MARK},
    {"MARQUEE", LXB_TAG_MARQUEE},
    {"MATH", LXB_TAG_MATH},
    {"MENU", LXB_TAG_MENU},
    {"META", LXB_TAG_META},
    {"METER", LXB_TAG_METER},
    {"MFENCED", LXB_TAG_MFENCED},
    {"MGLYPH", LXB_TAG_MGLYPH},
    {"MI", LXB_TAG_MI},
    {"MN", LXB_TAG_MN},
    {"MO", LXB_TAG_MO},
    {"MS", LXB_TAG_MS},
    {"MTEXT", LXB_TAG_MTEXT},
    {"MULTICOL", LXB_TAG_MULTICOL},
    {"NAV", LXB_TAG_NAV},
    {"NEXTID", LXB_TAG_NEXTID},
    {"NOBR", LXB_TAG_NOBR},
    {"NOEMBED", LXB_TAG_NOEMBED},
    {"NOFRAMES", LXB_TAG_NOFRAMES},
    {"NOSCRIPT", LXB_TAG_NOSCRIPT},
    {"OBJECT", LXB_TAG_OBJECT},
    {"OL", LXB_TAG_OL},
    {"OPTGROUP", LXB_TAG_OPTGROUP},
    {"OPTION", LXB_TAG_OPTION},
    {"OUTPUT", LXB_TAG_OUTPUT},
    {"P", LXB_TAG_P},
    {"PARAM", LXB_TAG_PARAM},
    {"PATH", LXB_TAG_PATH},
    {"PICTURE", LXB_TAG_PICTURE},
    {"PLAINTEXT", LXB_TAG_PLAINTEXT},
    {"PRE", LXB_TAG_PRE},
    {"PROGRESS", LXB_TAG_PROGRESS},
    {"Q", LXB_TAG_Q},
    {"RADIALGRADIENT", LXB_TAG_RADIALGRADIENT},
    {"RB", LXB_TAG_RB},
    {"RP", LXB_TAG_RP},
    {"RT", LXB_TAG_RT},
    {"RTC", LXB_TAG_RTC},
    {"RUBY", LXB_TAG_RUBY},
    {"S", LXB_TAG_S},
    {"SAMP", LXB_TAG_SAMP},
    {"SCRIPT", LXB_TAG_SCRIPT},
    {"SEARCH", LXB_TAG_SEARCH},
    {"SECTION", LXB_TAG_SECTION},
    {"SELECT", LXB_TAG_SELECT},
    {"SELECTEDCONTENT", LXB_TAG_SELECTEDCONTENT},
    {"SLOT", LXB_TAG_SLOT},
    {"SMALL", LXB_TAG_SMALL},
    {"SOURCE", LXB_TAG_SOURCE},
    {"SPACER", LXB_TAG_SPACER},
    {"SPAN", LXB_TAG_SPAN},
    {"STRIKE", LXB_TAG_STRIKE},
    {"STRONG", LXB_TAG_STRONG},
    {"STYLE", LXB_TAG_STYLE},
    {"SUB", LXB_TAG_SUB},
    {"SUMMARY", LXB_TAG_SUMMARY},
    {"SUP", LXB_TAG_SUP},
    {"SVG", LXB_TAG_SVG},
    {"TABLE", LXB_TAG_TABLE},
    {"TBODY", LXB_TAG_TBODY},
    {"TD", LXB_TAG_TD},
    {"TEMPLATE", LXB_TAG_TEMPLATE},
    {"TEXTAREA", LXB_TAG_TEXTAREA},
    {"TEXTPATH", LXB_TAG_TEXTPATH},
    {"TFOOT", LXB_TAG_TFOOT},
    {"TH", LXB_TAG_TH},
    {"THEAD", LXB_TAG_THEAD},
    {"TIME", LXB_TAG_TIME},
    {"TITLE", LXB_TAG_TITLE},
    {"TR", LXB_TAG_TR},
    {"TRACK", LXB_TAG_TRACK},
    {"TT", LXB_TAG_TT},
    {"U", LXB_TAG_U},
    {"UL", LXB_TAG_UL},
    {"VAR", LXB_TAG_VAR},
    {"VIDEO", LXB_TAG_VIDEO},
    {"WBR", LXB_TAG_WBR},
    {"XMP", LXB_TAG_XMP},
}};

constexpr auto tag_name_entries_are_sorted() noexcept -> bool {
  for (auto i = std::size_t{1}; i < kTagNameEntries.size(); ++i) {
    if (kTagNameEntries[i - 1].id >= kTagNameEntries[i].id) {
      return false;
    }
    if (compare_tag_name_ci(kTagNameEntries[i - 1].name,
                            kTagNameEntries[i].name) >= 0) {
      return false;
    }
  }
  return true;
}

static_assert(tag_name_entries_are_sorted(),
  "kTagNameEntries must be sorted by tag id and case-insensitive name");

}  // namespace detail

/**
 * @brief Lexbor のタグ ID を可読なタグ名へ変換します。
 *
 * @param tag_id 変換対象のタグ ID です。
 * @return auto 対応するタグ名を返します。未知の場合は空文字列ビューを返します。
 */
auto inline tag_name(lxb_tag_id_t const tag_id) noexcept {
  using namespace std::string_view_literals;
  switch(tag_id) {
  case LXB_TAG__UNDEF: return "UNDEF"sv;
  case LXB_TAG__END_OF_FILE: return "END_OF_FILE"sv;
  case LXB_TAG__TEXT: return "TEXT"sv;
  case LXB_TAG__DOCUMENT: return "DOCUMENT"sv;
  case LXB_TAG__EM_COMMENT: return "EM_COMMENT"sv;
  case LXB_TAG__EM_DOCTYPE: return "EM_DOCTYPE"sv;
  default: break;
  }
  auto low = std::size_t{0};
  auto high = detail::kTagNameEntries.size();
  while (low < high) {
    auto const mid = low + (high - low) / 2;
    if (detail::kTagNameEntries[mid].id < tag_id) {
      low = mid + 1;
    } else {
      high = mid;
    }
  }
  if (low < detail::kTagNameEntries.size() &&
      detail::kTagNameEntries[low].id == tag_id) {
    return detail::kTagNameEntries[low].name;
  }
  return ""sv;
}
}  // namespace lexborpp

#endif  // LEXBORPP_TAG_NAME_HPP_
