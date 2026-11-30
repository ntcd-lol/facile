#include "facile/core/font_layout.hpp"

#include <iostream>
#include <string>
#include <vector>

static facile::core::font_layout::Font make_font() {
  using namespace facile::core::font_layout;
  // Simple monospace-ish glyphs: most chars 6 wide, space 4 wide.
  return Font([](char32_t c, const Style&) -> Glyph {
    Glyph g;
    g.rect = std::nullopt;
    g.left = 0.0f; g.top = 0.0f; g.right = 5.0f; g.bottom = 8.0f;
    g.offset = 1.0f;
    if (c == U' ') { g.advance = 4.0f; g.right = 0.0f; g.bottom = 0.0f; }
    else if (c == U'a') g.advance = 3.0f;
    else if (c == U'b') g.advance = 7.0f;
    else g.advance = 6.0f;
    return g;
  });
}

int main() {
  using namespace facile::core::font_layout;
  auto font = make_font();

  if (font.width("a b") != 14.0f) { std::cerr << "width\n"; return 1; }
  if (font.width_text(Text::literal("ab")) != 10.0f) { std::cerr << "width_text\n"; return 1; }

  Style bold;
  bold.bold = true;
  // bold adds offset to advance
  if (font.advance(U'a', bold) != 4.0f) { std::cerr << "bold advance\n"; return 1; }

  // fit
  if (font.fit("aaaa", 7.0f) != 2) { std::cerr << "fit " << font.fit("aaaa", 7.0f) << "\n"; return 1; }
  if (font.fit_reverse("aaaa", 7.0f) != 2) { std::cerr << "fit_reverse\n"; return 1; }

  // split_lines
  auto lines = font.split_lines(Text::literal("ab ab"), 10.0f);
  if (lines.size() != 2 || lines[0].first.plain() != "ab" || lines[0].second != false ||
      lines[1].first.plain() != "ab" || lines[1].second != true) {
    std::cerr << "split_lines\n";
    return 1;
  }

  // wrap_components indents wrapped lines
  auto wrapped = font.wrap_components(Text::literal("ab ab"), 10);
  if (wrapped.size() != 2 || wrapped[0].plain() != "ab" || wrapped[1].plain() != " ab") {
    std::cerr << "wrap_components\n";
    return 1;
  }

  // split preserves explicit newlines
  auto s = font.split(Text::literal("a\nb"), 100.0f);
  if (s.size() != 2 || s[0].plain() != "a" || s[1].plain() != "b") {
    std::cerr << "split newline\n";
    return 1;
  }

  // legacy text parsing
  auto lt = Font::legacy_text(std::string("A\xC2\xA7lB", 5));
  if (lt.plain() != "AB") { std::cerr << "legacy plain\n"; return 1; }
  if (lt.spans.size() != 2 || lt.spans[1].style.is_bold() != true) { std::cerr << "legacy bold\n"; return 1; }

  // split_formatted handles § codes and breaks
  Text fmt;
  fmt.spans.push_back(Span{"a\xC2\xA7", Style{}});
  fmt.spans.push_back(Span{"a a", Style{}});
  auto fl = font.split_formatted(fmt, 12.0f);
  std::vector<std::string> plains;
  for (auto& l : fl) plains.push_back(l.plain());
  if (plains.size() != 2 || plains[0] != (std::string("a\xC2\xA7") + "a") || plains[1] != "a") {
    std::cerr << "split_formatted\n";
    return 1;
  }

  // visual / bidi: LTR unchanged
  auto vis = visual(Text::literal("hello"), false);
  if (vis.plain() != "hello") { std::cerr << "visual ltr\n"; return 1; }

  // fishy_advance
  if (!fishy_advance(-1.0f) || !fishy_advance(33.0f) || fishy_advance(0.0f) || fishy_advance(32.0f)) {
    std::cerr << "fishy\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
