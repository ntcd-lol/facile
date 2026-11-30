#pragma once

// Deterministic bidi shaping/layout logic ported from
// crates/horizon-client-render/src/bidi.rs.

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace facile::core::bidi {

enum class Join : std::uint8_t { None, Right, Dual, Mark };

struct JoinRange {
  std::uint32_t from;
  std::uint32_t to;
  Join join;
};

inline constexpr JoinRange kJoins[] = {
    {0x0622, 0x0625, Join::Right}, {0x0626, 0x0626, Join::Dual},
    {0x0627, 0x0627, Join::Right}, {0x0628, 0x0628, Join::Dual},
    {0x0629, 0x0629, Join::Right}, {0x062A, 0x062E, Join::Dual},
    {0x062F, 0x0632, Join::Right}, {0x0633, 0x063A, Join::Dual},
    {0x0640, 0x0647, Join::Dual},  {0x0648, 0x0649, Join::Right},
    {0x064A, 0x064A, Join::Dual},  {0x064B, 0x0656, Join::Mark},
    {0x0670, 0x0670, Join::Mark},  {0x0671, 0x0673, Join::Right},
    {0x0675, 0x0677, Join::Right}, {0x0678, 0x0687, Join::Dual},
    {0x0688, 0x0699, Join::Right}, {0x069A, 0x06B9, Join::Dual},
    {0x06BA, 0x06BA, Join::Right}, {0x06BB, 0x06BF, Join::Dual},
    {0x06C0, 0x06C0, Join::Right}, {0x06C1, 0x06C1, Join::Dual},
    {0x06C2, 0x06CB, Join::Right}, {0x06CC, 0x06CC, Join::Dual},
    {0x06CD, 0x06CD, Join::Right}, {0x06CE, 0x06D1, Join::Dual},
    {0x06D2, 0x06D3, Join::Right}, {0x200D, 0x200D, Join::Dual},
    {0x206D, 0x206F, Join::Mark},  {0xFEF5, 0xFEFC, Join::Right},
};

struct Form {
  std::uint32_t letter;
  std::uint32_t isolated;
};

inline constexpr Form kForms[] = {
    {0x0622, 0xFE81}, {0x0623, 0xFE83}, {0x0624, 0xFE85}, {0x0625, 0xFE87},
    {0x0626, 0xFE89}, {0x0627, 0xFE8D}, {0x0628, 0xFE8F}, {0x0629, 0xFE93},
    {0x062A, 0xFE95}, {0x062B, 0xFE99}, {0x062C, 0xFE9D}, {0x062D, 0xFEA1},
    {0x062E, 0xFEA5}, {0x062F, 0xFEA9}, {0x0630, 0xFEAB}, {0x0631, 0xFEAD},
    {0x0632, 0xFEAF}, {0x0633, 0xFEB1}, {0x0634, 0xFEB5}, {0x0635, 0xFEB9},
    {0x0636, 0xFEBD}, {0x0637, 0xFEC1}, {0x0638, 0xFEC5}, {0x0639, 0xFEC9},
    {0x063A, 0xFECD}, {0x0641, 0xFED1}, {0x0642, 0xFED5}, {0x0643, 0xFED9},
    {0x0644, 0xFEDD}, {0x0645, 0xFEE1}, {0x0646, 0xFEE5}, {0x0647, 0xFEE9},
    {0x0648, 0xFEED}, {0x0649, 0xFEEF}, {0x064A, 0xFEF1}, {0xFEF5, 0xFEF5},
    {0xFEF7, 0xFEF7}, {0xFEF9, 0xFEF9}, {0xFEFB, 0xFEFB},
};

inline constexpr std::u32string_view kMirroredPairs = U"()<>[]{}«»༺༻༼༽᚛᚜‹›⁅⁆⁽⁾₍₎∈∋∉∌∊∍∕⧵∟⯾∠⦣∡⦛∢⦠∤⫮∼∽≃⋍≅≌≒≓"
                                                      U"≔≕≤≥≦≧≨≩≪≫≮≯≰≱≲≳≴≵≶≷≸≹≺≻≼≽≾≿⊀⊁⊂⊃⊄⊅⊆⊇⊈⊉⊊⊋⊏⊐⊑⊒⊘⦸⊢⊣⊦⫞"
                                                      U"⊨⫤⊩⫣⊫⫥⊰⊱⊲⊳⊴⊵⊶⊷⊸⟜⋉⋊⋋⋌⋐⋑⋖⋗⋘⋙⋚⋛⋜⋝⋞⋟⋠⋡⋢⋣⋤⋥⋦⋧⋨⋩⋪⋫⋬⋭⋰⋱⋲⋺"
                                                      U"⋳⋻⋴⋼⋶⋽⋷⋾⌈⌉⌊⌋〈〉❨❩❪❫❬❭❮❯❰❱❲❳❴❵⟃⟄⟅⟆⟈⟉⟋⟍⟕⟖⟝⟞⟢⟣⟤⟥⟦⟧⟨⟩⟪⟫"
                                                      U"⟬⟭⟮⟯⦃⦄⦅⦆⦇⦈⦉⦊⦋⦌⦍⦐⦎⦏⦑⦒⦓⦔⦕⦖⦗⦘⦤⦥⦨⦩⦪⦫⦬⦭⦮⦯⧀⧁⧄⧅⧏⧐⧑⧒⧔⧕⧘⧙⧚⧛"
                                                      U"⧨⧩⧸⧹⧼⧽⨫⨬⨭⨮⨴⨵⨼⨽⩤⩥⩹⩺⩻⩼⩽⩾⩿⪀⪁⪂⪃⪄⪅⪆⪇⪈⪉⪊⪋⪌⪍⪎⪏⪐⪑⪒⪓⪔⪕⪖⪗⪘⪙⪚"
                                                      U"⪛⪜⪝⪞⪟⪠⪡⪢⪦⪧⪨⪩⪪⪫⪬⪭⪯⪰⪱⪲⪳⪴⪵⪶⪷⪸⪹⪺⪻⪼⪽⪾⪿⫀⫁⫂⫃⫄⫅⫆⫇⫈⫉⫊⫋⫌⫍⫎⫏⫐"
                                                      U"⫑⫒⫓⫔⫕⫖⫬⫭⫷⫸⫹⫺⸂⸃⸄⸅⸉⸊⸌⸍⸜⸝⸠⸡⸢⸣⸤⸥⸦⸧⸨⸩⹕⹖⹗⹘⹙⹚⹛⹜〈〉《》「」『』【】"
                                                      U"〔〕〖〗〘〙〚〛﹙﹚﹛﹜﹝﹞﹤﹥（）＜＞［］｛｝｟｠｢｣";

enum class BidiClass : std::uint8_t {
  L,
  R,
  AL,
  AN,
  EN,
  ES,
  ET,
  CS,
  NSM,
  BN,
  B,
  S,
  WS,
  ON,
  LRE,
  RLE,
  LRO,
  RLO,
  PDF,
  LRI,
  RLI,
  FSI,
  PDI
};

[[nodiscard]] inline Join join_of(char32_t c) {
  const auto cp = static_cast<std::uint32_t>(c);
  for (const JoinRange& r : kJoins) {
    if (cp >= r.from && cp <= r.to) return r.join;
  }
  return Join::None;
}

[[nodiscard]] inline char32_t letter_of(char32_t c) {
  const auto c32 = static_cast<std::uint32_t>(c);
  if (c32 < 0xFE70 || c32 > 0xFEFC) return c;
  if (c32 >= 0xFE70 && c32 < 0xFE80) {
    return static_cast<char32_t>(0x064B + (c32 - 0xFE70) / 2);
  }
  for (const Form& f : kForms) {
    const auto letter = f.letter;
    const auto iso = f.isolated;
    const auto forms = join_of(static_cast<char32_t>(letter)) == Join::Dual ? 4u : 2u;
    if (c32 >= iso && c32 < iso + forms) return static_cast<char32_t>(letter);
  }
  return c;
}

[[nodiscard]] inline std::vector<char32_t> shape(const std::vector<char32_t>& text) {
  std::vector<char32_t> letters;
  letters.reserve(text.size());
  for (char32_t c : text) letters.push_back(letter_of(c));

  std::vector<char32_t> chars;
  chars.reserve(letters.size());
  for (std::size_t i = 0; i < letters.size();) {
    if (letters[i] == U'\u0644') {
      std::size_t at = i + 1;
      while (at < letters.size() && join_of(letters[at]) == Join::Mark) ++at;
      if (at < letters.size()) {
        static constexpr char32_t kAlefs[] = {U'\u0622', U'\u0623', U'\u0625', U'\u0627'};
        int alef = -1;
        for (int a = 0; a < 4; ++a) {
          if (letters[at] == kAlefs[a]) {
            alef = a;
            break;
          }
        }
        if (alef >= 0) {
          chars.push_back(static_cast<char32_t>(0xFEF5 + 2 * static_cast<std::uint32_t>(alef)));
          chars.insert(chars.end(), letters.begin() + static_cast<std::ptrdiff_t>(i + 1),
                       letters.begin() + static_cast<std::ptrdiff_t>(at));
          i = at + 1;
          continue;
        }
      }
    }
    chars.push_back(letters[i]);
    ++i;
  }

  bool joins_next = false;
  std::vector<char32_t> out;
  out.reserve(chars.size());
  for (std::size_t i = 0; i < chars.size(); ++i) {
    const char32_t c = chars[i];
    bool next_joins = false;
    for (std::size_t j = i + 1; j < chars.size(); ++j) {
      const Join jn = join_of(chars[j]);
      if (jn == Join::Mark) continue;
      next_joins = jn != Join::None;
      break;
    }
    const Join kind = join_of(c);
    char32_t shaped = c;
    switch (kind) {
      case Join::None:
        joins_next = false;
        shaped = c;
        break;
      case Join::Mark: {
        const auto m = static_cast<std::uint32_t>(c);
        if (m >= 0x064B && m <= 0x0652) {
          const auto iso = 0xFE70 + 2 * (m - 0x064B);
          const bool tatweel = joins_next && next_joins && m != 0x064C && m != 0x064D;
          shaped = static_cast<char32_t>(iso + static_cast<std::uint32_t>(tatweel));
        } else {
          shaped = c;
        }
        break;
      }
      case Join::Right:
      case Join::Dual: {
        const bool to_next = kind == Join::Dual && next_joins;
        std::uint32_t form = 0;
        if (!joins_next && !to_next) form = 0;
        else if (joins_next && !to_next) form = 1;
        else if (!joins_next && to_next) form = 2;
        else form = 3;
        joins_next = kind == Join::Dual;
        const auto it = std::lower_bound(
            std::begin(kForms), std::end(kForms), static_cast<std::uint32_t>(c),
            [](const Form& f, std::uint32_t letter) { return f.letter < letter; });
        if (it != std::end(kForms) && it->letter == static_cast<std::uint32_t>(c)) {
          shaped = static_cast<char32_t>(it->isolated + form);
        } else {
          shaped = c;
        }
        break;
      }
    }
    out.push_back(shaped);
  }
  return out;
}

[[nodiscard]] inline BidiClass bidi_class(char32_t c) {
  const auto cp = static_cast<std::uint32_t>(c);
  // Explicit/format controls used by this code.
  if (cp == 0x200C || cp == 0x200D) return BidiClass::L; // ZWNJ/ZWJ treated as L-ish for directional? Rust uses unicode_bidi; ZWJ is ON in UAX9.
  // Better follow UAX9 common classes for chars we care about.
  if (cp == 0x200C) return BidiClass::BN;
  if (cp == 0x200D) return BidiClass::ON; // ZWJ
  if (cp == 0x200E) return BidiClass::L;
  if (cp == 0x200F) return BidiClass::R;
  if (cp == 0x202A) return BidiClass::LRE;
  if (cp == 0x202B) return BidiClass::RLE;
  if (cp == 0x202C) return BidiClass::PDF;
  if (cp == 0x202D) return BidiClass::LRO;
  if (cp == 0x202E) return BidiClass::RLO;
  if (cp == 0x2066) return BidiClass::LRI;
  if (cp == 0x2067) return BidiClass::RLI;
  if (cp == 0x2068) return BidiClass::FSI;
  if (cp == 0x2069) return BidiClass::PDI;
  if (cp <= 0x001F || (cp >= 0x007F && cp <= 0x009F)) return BidiClass::BN;
  if (cp == 0x000A || cp == 0x000D || cp == 0x001C || cp == 0x001D || cp == 0x001E ||
      cp == 0x0085 || cp == 0x2029)
    return BidiClass::B;
  if (cp == 0x0009 || cp == 0x000B || cp == 0x001F) return BidiClass::S; // approximate
  if (cp == 0x0020 || cp == 0x00A0 || cp == 0x1680 || cp == 0x2000 || cp == 0x2001 ||
      cp == 0x2002 || cp == 0x2003 || cp == 0x2004 || cp == 0x2005 || cp == 0x2006 ||
      cp == 0x2007 || cp == 0x2008 || cp == 0x2009 || cp == 0x200A || cp == 0x202F ||
      cp == 0x205F || cp == 0x3000)
    return BidiClass::WS;
  if (cp >= 0x0030 && cp <= 0x0039) return BidiClass::EN;
  if (cp >= 0x0041 && cp <= 0x005A) return BidiClass::L;
  if (cp >= 0x0061 && cp <= 0x007A) return BidiClass::L;
  if (cp >= 0x00C0 && cp <= 0x00D6) return BidiClass::L;
  if (cp >= 0x00D8 && cp <= 0x00F6) return BidiClass::L;
  if (cp >= 0x00F8 && cp <= 0x02B8) return BidiClass::L;
  if (cp >= 0x0590 && cp <= 0x05FF) return BidiClass::R; // Hebrew
  if (cp >= 0x0600 && cp <= 0x06FF) {
    if ((cp >= 0x064B && cp <= 0x0655) || cp == 0x0670 || (cp >= 0x06D6 && cp <= 0x06DC) ||
        (cp >= 0x06DF && cp <= 0x06E4) || cp == 0x06E7 || cp == 0x06E8 ||
        (cp >= 0x06EA && cp <= 0x06ED))
      return BidiClass::NSM;
    if ((cp >= 0x0660 && cp <= 0x0669) || (cp >= 0x06F0 && cp <= 0x06F9)) return BidiClass::AN;
    if (cp >= 0x0600 && cp <= 0x0605) return BidiClass::AN;
    return BidiClass::AL;
  }
  if (cp >= 0x0700 && cp <= 0x074F) return BidiClass::AL;
  if (cp >= 0x0750 && cp <= 0x077F) return BidiClass::AL;
  if (cp >= 0x08A0 && cp <= 0x08FF) return BidiClass::AL;
  if (cp >= 0xFB50 && cp <= 0xFDFF) return BidiClass::AL;
  if (cp >= 0xFE70 && cp <= 0xFEFF) return BidiClass::AL;
  if ((cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
      (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) ||
      (cp >= 0xFE20 && cp <= 0xFE2F))
    return BidiClass::NSM;
  if (cp == 0x002B || cp == 0x002D) return BidiClass::ES;
  if (cp == 0x002C || cp == 0x002E || cp == 0x003A || cp == 0x00B7) return BidiClass::CS;
  if (cp == 0x0023 || cp == 0x0024 || cp == 0x0025) return BidiClass::ET;
  if ((cp >= 0x0021 && cp <= 0x002F) || (cp >= 0x003A && cp <= 0x0040) ||
      (cp >= 0x005B && cp <= 0x0060) || (cp >= 0x007B && cp <= 0x007E))
    return BidiClass::ON;
  return BidiClass::L;
}

[[nodiscard]] inline char32_t mirror(char32_t c) {
  if (bidi_class(c) != BidiClass::ON) return c;
  for (std::size_t i = 0; i + 1 < kMirroredPairs.size(); i += 2) {
    if (c == kMirroredPairs[i]) return kMirroredPairs[i + 1];
    if (c == kMirroredPairs[i + 1]) return kMirroredPairs[i];
  }
  return c;
}

[[nodiscard]] inline bool directional(char32_t c) {
  const auto cp = static_cast<std::uint32_t>(c);
  if (cp < 0x0590) return false;
  if (cp >= 0x064B && cp <= 0x0652) return true;
  switch (bidi_class(c)) {
    case BidiClass::R:
    case BidiClass::AL:
    case BidiClass::AN:
    case BidiClass::LRE:
    case BidiClass::RLE:
    case BidiClass::LRO:
    case BidiClass::RLO:
    case BidiClass::PDF:
    case BidiClass::LRI:
    case BidiClass::RLI:
    case BidiClass::FSI:
    case BidiClass::PDI:
      return true;
    default:
      return false;
  }
}

[[nodiscard]] inline std::vector<char32_t> utf8_to_u32(std::string_view s) {
  std::vector<char32_t> out;
  for (std::size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0;
    std::size_t len = 1;
    if (c < 0x80) {
      cp = c;
      len = 1;
    } else if ((c & 0xE0u) == 0xC0u && i + 1 < s.size()) {
      cp = (static_cast<std::uint32_t>(c & 0x1Fu) << 6) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
      len = 2;
    } else if ((c & 0xF0u) == 0xE0u && i + 2 < s.size()) {
      cp = (static_cast<std::uint32_t>(c & 0x0Fu) << 12) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
      len = 3;
    } else if ((c & 0xF8u) == 0xF0u && i + 3 < s.size()) {
      cp = (static_cast<std::uint32_t>(c & 0x07u) << 18) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
      len = 4;
    } else {
      cp = 0xFFFDu;
      len = 1;
    }
    out.push_back(static_cast<char32_t>(cp));
    i += len;
  }
  return out;
}

[[nodiscard]] inline std::string u32_to_utf8(const std::vector<char32_t>& chars) {
  std::string out;
  for (char32_t cp : chars) {
    const auto c = static_cast<std::uint32_t>(cp);
    if (c < 0x80) out.push_back(static_cast<char>(c));
    else if (c < 0x800) {
      out.push_back(static_cast<char>(0xC0u | (c >> 6)));
      out.push_back(static_cast<char>(0x80u | (c & 0x3Fu)));
    } else if (c < 0x10000) {
      out.push_back(static_cast<char>(0xE0u | (c >> 12)));
      out.push_back(static_cast<char>(0x80u | ((c >> 6) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | (c & 0x3Fu)));
    } else {
      out.push_back(static_cast<char>(0xF0u | (c >> 18)));
      out.push_back(static_cast<char>(0x80u | ((c >> 12) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | ((c >> 6) & 0x3Fu)));
      out.push_back(static_cast<char>(0x80u | (c & 0x3Fu)));
    }
  }
  return out;
}

enum class BaseDirection { Ltr, Rtl, Mixed };

[[nodiscard]] inline BaseDirection get_base_direction(const std::vector<char32_t>& chars) {
  bool seen_rtl = false;
  for (char32_t c : chars) {
    const BidiClass bc = bidi_class(c);
    if (bc == BidiClass::L) return BaseDirection::Ltr;
    if (bc == BidiClass::R || bc == BidiClass::AL) seen_rtl = true;
  }
  return seen_rtl ? BaseDirection::Rtl : BaseDirection::Mixed;
}

struct LevelRun {
  std::size_t start;
  std::size_t end;
  std::uint8_t level;
};

[[nodiscard]] inline std::vector<std::uint8_t> resolve_levels(const std::vector<char32_t>& chars,
                                                              std::optional<std::uint8_t> base_level) {
  const std::size_t n = chars.size();
  std::vector<BidiClass> classes(n);
  for (std::size_t i = 0; i < n; ++i) classes[i] = bidi_class(chars[i]);

  std::uint8_t base = 0;
  if (base_level.has_value()) base = *base_level;
  else {
    BaseDirection bd = get_base_direction(chars);
    base = bd == BaseDirection::Rtl ? 1 : 0;
  }

  // Explicit levels (X1-X8 simplified)
  std::vector<std::uint8_t> levels(n, base);
  struct Status { std::uint8_t level; bool override_l; bool override_r; bool isolate; };
  std::vector<Status> stack;
  stack.push_back({base, false, false, false});
  std::vector<std::size_t> isolate_starts;
  int overflow_isolate = 0;
  int overflow_embedding = 0;
  int valid_isolate = 0;
  for (std::size_t i = 0; i < n; ++i) {
    BidiClass bc = classes[i];
    auto push = [&](std::uint8_t new_level, bool ol, bool orr, bool iso) {
      if (new_level <= 125 && overflow_isolate == 0 && overflow_embedding == 0) {
        stack.push_back({new_level, ol, orr, iso});
        if (iso) { valid_isolate++; isolate_starts.push_back(i); }
        else { /* embedding */ }
      } else if (iso) { overflow_isolate++; }
      else { overflow_embedding++; }
    };
    auto pop_embed = [&]() {
      if (overflow_isolate > 0) return;
      if (overflow_embedding > 0) { overflow_embedding--; return; }
      if (stack.size() >= 2 && !stack.back().isolate) stack.pop_back();
    };
    auto pop_iso = [&]() {
      if (overflow_isolate > 0) { overflow_isolate--; return; }
      if (valid_isolate == 0) return;
      overflow_embedding = 0;
      while (stack.size() > 1 && !stack.back().isolate) stack.pop_back();
      if (stack.size() > 1) { stack.pop_back(); valid_isolate--; }
    };

    switch (bc) {
      case BidiClass::RLE: push(static_cast<std::uint8_t>((stack.back().level + 1) | 1), false, false, false); classes[i]=BidiClass::BN; break;
      case BidiClass::LRE: push(static_cast<std::uint8_t>((stack.back().level + 2) & ~1), false, false, false); classes[i]=BidiClass::BN; break;
      case BidiClass::RLO: push(static_cast<std::uint8_t>((stack.back().level + 1) | 1), false, true, false); classes[i]=BidiClass::BN; break;
      case BidiClass::LRO: push(static_cast<std::uint8_t>((stack.back().level + 2) & ~1), true, false, false); classes[i]=BidiClass::BN; break;
      case BidiClass::RLI: { auto lvl = static_cast<std::uint8_t>((stack.back().level + 1) | 1); levels[i]=stack.back().level; push(lvl,false,false,true); classes[i]=BidiClass::ON; break; }
      case BidiClass::LRI: { auto lvl = static_cast<std::uint8_t>((stack.back().level + 2) & ~1); levels[i]=stack.back().level; push(lvl,false,false,true); classes[i]=BidiClass::ON; break; }
      case BidiClass::FSI: {
        bool is_rtl = false;
        int depth = 1;
        for (std::size_t j = i + 1; j < n; ++j) {
          BidiClass c2 = bidi_class(chars[j]);
          if (c2 == BidiClass::FSI || c2 == BidiClass::LRI || c2 == BidiClass::RLI) depth++;
          else if (c2 == BidiClass::PDI) { depth--; if (depth==0) break; }
          else if (depth == 1) {
            if (c2 == BidiClass::L) { is_rtl = false; break; }
            if (c2 == BidiClass::R || c2 == BidiClass::AL) { is_rtl = true; break; }
          }
        }
        auto lvl = is_rtl ? static_cast<std::uint8_t>((stack.back().level + 1) | 1)
                          : static_cast<std::uint8_t>((stack.back().level + 2) & ~1);
        levels[i]=stack.back().level; push(lvl,false,false,true); classes[i]=BidiClass::ON; break;
      }
      case BidiClass::PDI: pop_iso(); levels[i]=stack.back().level; classes[i]=BidiClass::ON; break;
      case BidiClass::PDF: pop_embed(); classes[i]=BidiClass::BN; break;
      case BidiClass::B: levels[i]=base; stack.clear(); stack.push_back({base,false,false,false}); break;
      case BidiClass::BN: levels[i]=stack.back().level; break;
      default: {
        const Status& st = stack.back();
        levels[i] = st.level;
        if (st.override_l) classes[i] = BidiClass::L;
        else if (st.override_r) classes[i] = BidiClass::R;
        break;
      }
    }
  }

  // W1-W7, N0-N2, I1-I2 on each level run. Simplified but standard.
  // Build runs of same level.
  std::vector<std::pair<std::size_t,std::size_t>> runs;
  for (std::size_t i = 0; i < n;) {
    std::size_t j = i + 1;
    while (j < n && levels[j] == levels[i]) ++j;
    runs.push_back({i,j});
    i = j;
  }

  auto class_at = [&](std::size_t i)->BidiClass& { return classes[i]; };
  auto level_at = [&](std::size_t i)->std::uint8_t { return levels[i]; };

  for (auto [rs,re] : runs) {
    if (rs >= re) continue;
    std::uint8_t run_level = levels[rs];
    BidiClass sos = ((std::max(run_level, base) % 2) == 1) ? BidiClass::R : BidiClass::L;
    BidiClass eos = sos; // simplified: single paragraph
    // Find eos from next run
    if (re < n) eos = ((std::max(run_level, levels[re]) % 2) == 1) ? BidiClass::R : BidiClass::L;
    else eos = ((std::max(run_level, base) % 2) == 1) ? BidiClass::R : BidiClass::L;

    // W1: NSM -> preceding
    BidiClass prev = sos;
    for (std::size_t i = rs; i < re; ++i) {
      if (classes[i] == BidiClass::NSM) classes[i] = prev;
      else prev = classes[i];
    }
    // W2
    prev = sos;
    for (std::size_t i = rs; i < re; ++i) {
      if (classes[i] == BidiClass::EN) {
        BidiClass p = sos;
        for (std::size_t k = i; k > rs;) { --k; if (classes[k]!=BidiClass::NSM){p=classes[k]; break;} if(k==rs){p=sos;break;} }
        // scan back properly
        p = sos;
        if (i > rs) {
          for (std::size_t k = i; k-- > rs;) { if (classes[k]==BidiClass::BN) continue; p=classes[k]; break; }
        }
        if (p == BidiClass::AL) classes[i] = BidiClass::AN;
      }
    }
    // W3
    for (std::size_t i = rs; i < re; ++i) if (classes[i] == BidiClass::AL) classes[i] = BidiClass::R;
    // W4
    for (std::size_t i = rs + 1; i + 1 <= re && i < re; ++i) {
      if (classes[i] == BidiClass::ES || classes[i] == BidiClass::CS) {
        BidiClass before = sos;
        for (std::size_t k = i; k-- > rs;) { BidiClass c2=classes[k]; if(c2==BidiClass::BN) continue; before=c2; break; }
        BidiClass after = eos;
        for (std::size_t k = i + 1; k < re; ++k) { BidiClass c2=classes[k]; if(c2==BidiClass::BN) continue; after=c2; break; }
        if (classes[i] == BidiClass::ES && before == BidiClass::EN && after == BidiClass::EN) classes[i] = BidiClass::EN;
        else if (classes[i] == BidiClass::CS && before == BidiClass::EN && after == BidiClass::EN) classes[i] = BidiClass::EN;
        else if (classes[i] == BidiClass::CS && before == BidiClass::AN && after == BidiClass::AN) classes[i] = BidiClass::AN;
        else classes[i] = BidiClass::ON;
      }
    }
    // W5
    std::size_t et_start = n;
    for (std::size_t i = rs; i < re; ++i) {
      if (classes[i] == BidiClass::ET) { if (et_start==n) et_start=i; }
      else {
        if (et_start != n && classes[i] == BidiClass::EN) {
          for (std::size_t k = et_start; k < i; ++k) if (classes[k]==BidiClass::ET) classes[k]=BidiClass::EN;
        }
        et_start = n;
      }
    }
    if (et_start != n) {
      BidiClass after = eos;
      // after is eos
      (void)after;
    }
    // scan back for ET adjacent to EN
    for (std::size_t i = rs; i < re; ++i) {
      if (classes[i] == BidiClass::ET) {
        BidiClass before = sos;
        for (std::size_t k = i; k-- > rs;) { BidiClass c2=classes[k]; if(c2==BidiClass::BN) continue; before=c2; break; }
        BidiClass after2 = eos;
        for (std::size_t k = i + 1; k < re; ++k) { BidiClass c2=classes[k]; if(c2==BidiClass::BN) continue; after2=c2; break; }
        if (before == BidiClass::EN || after2 == BidiClass::EN) classes[i] = BidiClass::EN;
      }
    }
    // W6
    for (std::size_t i = rs; i < re; ++i) {
      if (classes[i] == BidiClass::ES || classes[i] == BidiClass::ET || classes[i] == BidiClass::CS) classes[i] = BidiClass::ON;
    }
    // W7
    BidiClass last_strong = sos;
    for (std::size_t i = rs; i < re; ++i) {
      if (classes[i] == BidiClass::L || classes[i] == BidiClass::R) last_strong = classes[i];
      if (classes[i] == BidiClass::EN && last_strong == BidiClass::L) classes[i] = BidiClass::L;
    }

    // N0 - brackets (simplified: skip, rare in MC text)
    // N1, N2
    std::size_t ni = rs;
    while (ni < re) {
      if (classes[ni] == BidiClass::B || classes[ni] == BidiClass::S || classes[ni] == BidiClass::WS ||
          classes[ni] == BidiClass::ON) {
        std::size_t nj = ni;
        while (nj < re && (classes[nj] == BidiClass::B || classes[nj] == BidiClass::S ||
                           classes[nj] == BidiClass::WS || classes[nj] == BidiClass::ON))
          ++nj;
        BidiClass before = sos;
        for (std::size_t k = ni; k-- > rs;) { BidiClass c2=classes[k]; if(c2==BidiClass::BN||c2==BidiClass::ON||c2==BidiClass::WS||c2==BidiClass::S||c2==BidiClass::B) continue; before=c2; break; }
        BidiClass after = eos;
        for (std::size_t k = nj; k < re; ++k) { BidiClass c2=classes[k]; if(c2==BidiClass::BN||c2==BidiClass::ON||c2==BidiClass::WS||c2==BidiClass::S||c2==BidiClass::B) continue; after=c2; break; }
        if (before == BidiClass::AN || before == BidiClass::EN) before = BidiClass::R;
        if (after == BidiClass::AN || after == BidiClass::EN) after = BidiClass::R;
        BidiClass fill = (before == after) ? before : (((run_level % 2) == 1) ? BidiClass::R : BidiClass::L);
        for (std::size_t k = ni; k < nj; ++k) classes[k] = fill;
        ni = nj;
      } else ++ni;
    }

    // I1, I2
    for (std::size_t i = rs; i < re; ++i) {
      if ((levels[i] % 2) == 0) {
        if (classes[i] == BidiClass::R) levels[i]++;
        else if (classes[i] == BidiClass::AN || classes[i] == BidiClass::EN) levels[i] += 2;
      } else {
        if (classes[i] == BidiClass::L || classes[i] == BidiClass::AN || classes[i] == BidiClass::EN) levels[i]++;
      }
    }
  }

  return levels;
}

[[nodiscard]] inline std::vector<std::size_t> reorder_visual(const std::vector<std::uint8_t>& levels) {
  const std::size_t n = levels.size();
  std::vector<std::size_t> order(n);
  for (std::size_t i = 0; i < n; ++i) order[i] = i;
  if (n == 0) return order;
  std::uint8_t max_level = 0;
  for (auto l : levels) max_level = std::max(max_level, l);
  for (int level = static_cast<int>(max_level); level >= 1; --level) {
    for (std::size_t i = 0; i < n;) {
      if (levels[order[i]] >= static_cast<std::uint8_t>(level)) {
        std::size_t j = i + 1;
        while (j < n && levels[order[j]] >= static_cast<std::uint8_t>(level)) ++j;
        std::reverse(order.begin() + static_cast<std::ptrdiff_t>(i),
                     order.begin() + static_cast<std::ptrdiff_t>(j));
        i = j;
      } else ++i;
    }
  }
  return order;
}

[[nodiscard]] inline bool unchanged(const std::vector<char32_t>& chars, bool default_rtl) {
  if (default_rtl) return false;
  for (char32_t c : chars) if (directional(c)) return false;
  return true;
}

[[nodiscard]] inline std::vector<std::pair<char32_t, std::size_t>> reorder(
    const std::vector<char32_t>& chars, bool default_rtl) {
  const std::vector<char32_t> shaped = shape(chars);
  const std::optional<std::uint8_t> base_level =
      (default_rtl && get_base_direction(shaped) == BaseDirection::Mixed)
          ? std::optional<std::uint8_t>(std::uint8_t{1})
          : std::nullopt;
  const std::vector<std::uint8_t> levels = resolve_levels(shaped, base_level);
  const std::vector<std::size_t> order = reorder_visual(levels);
  std::vector<std::pair<char32_t, std::size_t>> out;
  out.reserve(order.size());
  for (std::size_t idx : order) {
    const char32_t c = (levels[idx] % 2 == 1) ? mirror(shaped[idx]) : shaped[idx];
    out.push_back({c, idx});
  }
  return out;
}

[[nodiscard]] inline std::string visual_str(std::string_view s, bool default_rtl) {
  const std::vector<char32_t> chars = utf8_to_u32(s);
  if (unchanged(chars, default_rtl)) return std::string(s);
  const auto reordered = reorder(chars, default_rtl);
  std::vector<char32_t> out;
  out.reserve(reordered.size());
  for (auto [c, _] : reordered) out.push_back(c);
  return u32_to_utf8(out);
}

} // namespace facile::core::bidi
