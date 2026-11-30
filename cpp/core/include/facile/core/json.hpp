#pragma once

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace facile::core::json {

// Minimal JSON value for deterministic parity ports. Supports null, bool,
// number (stored as double with integer helpers), string, array, object.
struct Value;
using Array = std::vector<Value>;
using Object = std::map<std::string, Value>;

struct Value {
  using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
  Storage storage = nullptr;

  Value() = default;
  Value(std::nullptr_t) : storage(nullptr) {}
  Value(bool b) : storage(b) {}
  Value(int v) : storage(static_cast<double>(v)) {}
  Value(unsigned v) : storage(static_cast<double>(v)) {}
  Value(std::int64_t v) : storage(static_cast<double>(v)) {}
  Value(std::uint64_t v) : storage(static_cast<double>(v)) {}
  Value(double v) : storage(v) {}
  Value(const char* s) : storage(std::string(s)) {}
  Value(std::string s) : storage(std::move(s)) {}
  Value(Array a) : storage(std::move(a)) {}
  Value(Object o) : storage(std::move(o)) {}

  [[nodiscard]] bool is_null() const { return std::holds_alternative<std::nullptr_t>(storage); }
  [[nodiscard]] bool is_bool() const { return std::holds_alternative<bool>(storage); }
  [[nodiscard]] bool is_number() const { return std::holds_alternative<double>(storage); }
  [[nodiscard]] bool is_string() const { return std::holds_alternative<std::string>(storage); }
  [[nodiscard]] bool is_array() const { return std::holds_alternative<Array>(storage); }
  [[nodiscard]] bool is_object() const { return std::holds_alternative<Object>(storage); }

  [[nodiscard]] const std::string* as_string() const { return std::get_if<std::string>(&storage); }
  [[nodiscard]] const Array* as_array() const { return std::get_if<Array>(&storage); }
  [[nodiscard]] const Object* as_object() const { return std::get_if<Object>(&storage); }
  [[nodiscard]] std::string* as_string() { return std::get_if<std::string>(&storage); }
  [[nodiscard]] Array* as_array() { return std::get_if<Array>(&storage); }
  [[nodiscard]] Object* as_object() { return std::get_if<Object>(&storage); }

  [[nodiscard]] std::optional<bool> as_bool() const {
    if (auto* b = std::get_if<bool>(&storage)) return *b;
    return std::nullopt;
  }
  [[nodiscard]] std::optional<double> as_f64() const {
    if (auto* n = std::get_if<double>(&storage)) return *n;
    return std::nullopt;
  }
  [[nodiscard]] std::optional<std::int64_t> as_i64() const {
    if (auto* n = std::get_if<double>(&storage)) {
      double v = *n;
      if (v >= static_cast<double>(INT64_MIN) && v <= static_cast<double>(INT64_MAX)) {
        auto i = static_cast<std::int64_t>(v);
        if (static_cast<double>(i) == v) return i;
      }
      // Accept integer-valued doubles even if not exact round-trip for large values;
      // serde_json as_i64() accepts integer JSON numbers.
      if (v == v && v >= -9007199254740992.0 && v <= 9007199254740992.0) {
        auto i = static_cast<std::int64_t>(v);
        if (static_cast<double>(i) == v) return i;
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] const Value& operator[](std::string_view key) const {
    static const Value kNull;
    auto* o = as_object();
    if (!o) return kNull;
    auto it = o->find(std::string(key));
    return it == o->end() ? kNull : it->second;
  }
  [[nodiscard]] const Value& operator[](std::size_t index) const {
    static const Value kNull;
    auto* a = as_array();
    if (!a || index >= a->size()) return kNull;
    return (*a)[index];
  }

  [[nodiscard]] bool contains(std::string_view key) const {
    auto* o = as_object();
    return o && o->find(std::string(key)) != o->end();
  }
};

class Parser {
 public:
  explicit Parser(std::string_view s) : s_(s) {}

  Value parse() {
    skip_ws();
    Value v = parse_value();
    skip_ws();
    if (p_ != s_.size()) throw std::runtime_error("json: trailing characters");
    return v;
  }

  // Parse first value, allowing trailing content (Gson-style lenient read).
  Value parse_first() {
    skip_ws();
    Value v = parse_value();
    return v;
  }

 private:
  std::string_view s_;
  std::size_t p_ = 0;

  [[noreturn]] void fail(const char* msg) { throw std::runtime_error(std::string("json: ") + msg); }

  void skip_ws() {
    while (p_ < s_.size()) {
      char c = s_[p_];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++p_; continue; }
      break;
    }
  }

  char peek() const { return p_ < s_.size() ? s_[p_] : '\0'; }
  char get() {
    if (p_ >= s_.size()) fail("unexpected end");
    return s_[p_++];
  }
  void expect(char c) {
    if (get() != c) fail("unexpected character");
  }

  Value parse_value() {
    skip_ws();
    char c = peek();
    if (c == '{') return parse_object();
    if (c == '[') return parse_array();
    if (c == '"') return Value(parse_string());
    if (c == 't') { expect('t'); expect('r'); expect('u'); expect('e'); return Value(true); }
    if (c == 'f') { expect('f'); expect('a'); expect('l'); expect('s'); expect('e'); return Value(false); }
    if (c == 'n') { expect('n'); expect('u'); expect('l'); expect('l'); return Value(nullptr); }
    if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
    fail("unexpected value");
  }

  Value parse_object() {
    expect('{');
    skip_ws();
    Object o;
    if (peek() == '}') { ++p_; return Value(std::move(o)); }
    while (true) {
      skip_ws();
      if (peek() != '"') fail("expected string key");
      std::string key = parse_string();
      skip_ws();
      expect(':');
      skip_ws();
      o[std::move(key)] = parse_value();
      skip_ws();
      char c = get();
      if (c == '}') break;
      if (c != ',') fail("expected ',' or '}'");
    }
    return Value(std::move(o));
  }

  Value parse_array() {
    expect('[');
    skip_ws();
    Array a;
    if (peek() == ']') { ++p_; return Value(std::move(a)); }
    while (true) {
      skip_ws();
      a.push_back(parse_value());
      skip_ws();
      char c = get();
      if (c == ']') break;
      if (c != ',') fail("expected ',' or ']'");
    }
    return Value(std::move(a));
  }

  static void append_utf8(std::string& out, unsigned codepoint) {
    if (codepoint <= 0x7F) out.push_back(static_cast<char>(codepoint));
    else if (codepoint <= 0x7FF) {
      out.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
      out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else if (codepoint <= 0xFFFF) {
      out.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
      out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
      out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
  }

  unsigned parse_hex4() {
    unsigned v = 0;
    for (int i = 0; i < 4; ++i) {
      char c = get();
      v <<= 4;
      if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
      else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
      else fail("bad unicode escape");
    }
    return v;
  }

  std::string parse_string() {
    expect('"');
    std::string out;
    while (true) {
      if (p_ >= s_.size()) fail("unterminated string");
      char c = get();
      if (c == '"') break;
      if (static_cast<unsigned char>(c) < 0x20) fail("control char in string");
      if (c != '\\') { out.push_back(c); continue; }
      char e = get();
      switch (e) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          unsigned cp = parse_hex4();
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            // surrogate pair
            if (p_ + 2 <= s_.size() && s_[p_] == '\\' && s_[p_ + 1] == 'u') {
              p_ += 2;
              unsigned lo = parse_hex4();
              if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
              } else {
                append_utf8(out, 0xFFFD);
                cp = lo;
                if (cp >= 0xD800 && cp <= 0xDBFF) { append_utf8(out, 0xFFFD); break; }
              }
            } else {
              append_utf8(out, 0xFFFD);
              break;
            }
          } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            append_utf8(out, 0xFFFD);
            break;
          }
          append_utf8(out, cp);
          break;
        }
        default: fail("bad escape");
      }
    }
    return out;
  }

  Value parse_number() {
    std::size_t start = p_;
    if (peek() == '-') ++p_;
    if (p_ >= s_.size()) fail("bad number");
    if (s_[p_] == '0') { ++p_; }
    else if (s_[p_] >= '1' && s_[p_] <= '9') { while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') ++p_; }
    else fail("bad number");
    if (p_ < s_.size() && s_[p_] == '.') {
      ++p_;
      if (p_ >= s_.size() || s_[p_] < '0' || s_[p_] > '9') fail("bad number");
      while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') ++p_;
    }
    if (p_ < s_.size() && (s_[p_] == 'e' || s_[p_] == 'E')) {
      ++p_;
      if (p_ < s_.size() && (s_[p_] == '+' || s_[p_] == '-')) ++p_;
      if (p_ >= s_.size() || s_[p_] < '0' || s_[p_] > '9') fail("bad number");
      while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') ++p_;
    }
    std::string num(s_.substr(start, p_ - start));
    char* end = nullptr;
    double v = std::strtod(num.c_str(), &end);
    if (end != num.c_str() + num.size()) fail("bad number");
    return Value(v);
  }
};

inline Value parse(std::string_view s) { return Parser(s).parse(); }
inline Value parse_first(std::string_view s) { return Parser(s).parse_first(); }

} // namespace facile::core::json
