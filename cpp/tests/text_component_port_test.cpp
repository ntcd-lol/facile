#include "facile/core/text_component.hpp"

#include <iostream>
#include <string>
#include <string_view>

int main() {
  using namespace facile::core;

  // Literal rendering (Component.getString / protocol text.rs plain).
  if (TextComponent::literal("hello").plain() != "hello") {
    std::cerr << "literal plain\n";
    return 1;
  }

  // ChatFormatting names and packed colours; unknown colours get #RRGGBB.
  if (named_color("dark_blue") != kColorDarkBlue || named_color("nope").has_value() ||
      color_name(kColorRed) != "red" || color_name(0x123456u) != "#123456") {
    std::cerr << "colours\n";
    return 1;
  }

  // Style.applyTo: explicit false overrides inheritance, other fields fill in.
  TextStyle base;
  base.color = kColorGold;
  base.bold = true;
  base.italic = false;
  TextStyle own;
  own.bold = false;
  own.inherit(base);
  if (own.color != kColorGold || own.bold != false || own.italic != false || own.is_bold()) {
    std::cerr << "style inherit\n";
    return 1;
  }

  // MutableComponent.append: siblings concatenate in plain text.
  auto appended = TextComponent::literal("A").append(TextComponent::literal("B"));
  appended.append(TextComponent::literal("C"));
  if (appended.plain() != "ABC" || appended.siblings().size() != 2) {
    std::cerr << "append siblings\n";
    return 1;
  }

  // withStyle reaches siblings already appended, not ones appended later.
  auto styled = TextComponent::literal("A").append(TextComponent::literal("B"));
  styled.with_style(TextStyle::with_color(kColorGreen));
  if (styled.style().color != kColorGreen ||
      styled.siblings().at(0).style().color != kColorGreen) {
    std::cerr << "with_style siblings\n";
    return 1;
  }
  auto early = TextComponent::literal("A").with_style(TextStyle::with_color(kColorRed));
  early.append(TextComponent::literal("B"));
  if (early.siblings().at(0).style().color.has_value()) {
    std::cerr << "with_style later sibling\n";
    return 1;
  }

  // %s takes the next argument, %1$s reuses the first, %% is a percent.
  Language lang{{"greet", "Hi %s, %1$s! %% done"}};
  auto greet = TextComponent::translatable(
      "greet", {TextComponent::literal("Ada"), TextComponent::literal("Bob")});
  if (greet.plain(lang) != "Hi Ada, Ada! % done") {
    std::cerr << "translatable args\n";
    return 1;
  }

  // Fallback is a template; without one an untranslated key is shown verbatim.
  auto fallback = TextComponent::translatable(
      "x.unknown", "%s: %s", {TextComponent::literal("HP"), TextComponent::literal("7")});
  if (fallback.plain(lang) != "HP: 7" || TextComponent::translatable("x.missing").plain(lang) != "x.missing") {
    std::cerr << "translation fallback\n";
    return 1;
  }

  // Malformed format specifiers follow DecomposeTemplate's string handling.
  if (format_java("%2", {}) != "%" || format_java("50% off", {}) != "50% off") {
    std::cerr << "malformed format\n";
    return 1;
  }

  // Score shows its resolved value, or the holder name when unresolved.
  if (TextComponent::score("Alex", "kills").plain() != "Alex" ||
      TextComponent::score("Alex", "kills", std::string("12")).plain() != "12") {
    std::cerr << "score\n";
    return 1;
  }

  // Selector is shown verbatim unless a resolver supplies the display text.
  auto sel = TextComponent::selector("@a");
  SelectorResolver resolve = [](std::string_view s) -> std::string {
    return s == "@a" ? "Alex" : "?";
  };
  if (sel.plain() != "@a" || sel.plain(lang, resolve) != "Alex") {
    std::cerr << "selector\n";
    return 1;
  }

  std::cout << "ok\n";
  return 0;
}
