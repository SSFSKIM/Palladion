#include "json.h"

#include <cctype>
#include <cstdlib>

namespace palladion::daemon::cli::json {

namespace {

struct Parser {
  std::string_view s;
  std::size_t i = 0;
  std::string error;
  int depth = 0;

  void ws() {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\t' || s[i] == '\r')) ++i;
  }
  bool fail(const std::string& why) {
    if (error.empty()) error = why + " at byte " + std::to_string(i);
    return false;
  }
  bool lit(std::string_view w) {
    if (s.substr(i, w.size()) != w) return fail("expected " + std::string(w));
    i += w.size();
    return true;
  }
  // Four hex digits at i, consumed.
  bool hex4(unsigned& v) {
    if (i + 4 > s.size()) return false;
    v = 0;
    for (std::size_t k = 0; k < 4; ++k) {
      const char c = s[i + k];
      const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      if (d < 0) return false;
      v = v * 16 + unsigned(d);
    }
    i += 4;
    return true;
  }
  bool string(std::string& out) {
    if (i >= s.size() || s[i] != '"') return fail("expected a string");
    ++i;
    while (i < s.size() && s[i] != '"') {
      char c = s[i++];
      if (static_cast<unsigned char>(c) < 0x20) return fail("a control character in a string");
      if (c == '\\') {
        if (i >= s.size()) return fail("an unterminated escape");
        const char e = s[i++];
        switch (e) {
          case '"': case '\\': case '/': out += e; break;
          case 'b': out += '\b'; break;
          case 'f': out += '\f'; break;
          case 'n': out += '\n'; break;
          case 'r': out += '\r'; break;
          case 't': out += '\t'; break;
          case 'u': {
            unsigned cp = 0;
            if (!hex4(cp)) return fail("a \\u escape takes four hex digits");
            if (cp >= 0xDC00 && cp <= 0xDFFF) return fail("a lone low surrogate");
            if (cp >= 0xD800 && cp <= 0xDBFF) {  // a high surrogate: its low half follows
              unsigned lo = 0;
              if (s.substr(i, 2) != "\\u") return fail("a lone high surrogate");
              i += 2;
              if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return fail("a high surrogate without its low half");
              cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            }
            if (cp < 0x80) out += char(cp);
            else if (cp < 0x800) out += char(0xC0 | (cp >> 6)), out += char(0x80 | (cp & 0x3F));
            else if (cp < 0x10000)
              out += char(0xE0 | (cp >> 12)), out += char(0x80 | ((cp >> 6) & 0x3F)), out += char(0x80 | (cp & 0x3F));
            else
              out += char(0xF0 | (cp >> 18)), out += char(0x80 | ((cp >> 12) & 0x3F)),
                  out += char(0x80 | ((cp >> 6) & 0x3F)), out += char(0x80 | (cp & 0x3F));
            break;
          }
          default: return fail("an unknown escape");
        }
      } else {
        out += c;
      }
    }
    if (i >= s.size()) return fail("an unterminated string");
    ++i;
    return true;
  }
  bool value(Value& v) {
    if (++depth > 64) return fail("nesting too deep");
    ws();
    if (i >= s.size()) return fail("unexpected end");
    const char c = s[i];
    bool ok = true;
    if (c == '{') {
      v.type = Value::Type::Object;
      ++i;
      ws();
      if (i < s.size() && s[i] == '}') ++i;
      else
        for (;;) {
          ws();
          std::string k;
          if (!string(k)) return false;
          ws();
          if (!lit(":")) return false;
          Value x;
          if (!value(x)) return false;
          v.fields[k] = std::move(x);
          ws();
          if (i < s.size() && s[i] == ',') { ++i; continue; }
          if (!lit("}")) return false;
          break;
        }
    } else if (c == '[') {
      v.type = Value::Type::Array;
      ++i;
      ws();
      if (i < s.size() && s[i] == ']') ++i;
      else
        for (;;) {
          Value x;
          if (!value(x)) return false;
          v.items.push_back(std::move(x));
          ws();
          if (i < s.size() && s[i] == ',') { ++i; continue; }
          if (!lit("]")) return false;
          break;
        }
    } else if (c == '"') {
      v.type = Value::Type::String;
      ok = string(v.text);
    } else if (c == 't') {
      v.type = Value::Type::Bool, v.boolean = true, ok = lit("true");
    } else if (c == 'f') {
      v.type = Value::Type::Bool, ok = lit("false");
    } else if (c == 'n') {
      ok = lit("null");
    } else {
      const std::size_t start = i;
      while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' ||
                              s[i] == '.' || s[i] == 'e' || s[i] == 'E'))
        ++i;
      if (start == i) return fail("unexpected character");
      v.type = Value::Type::Number;
      v.text = std::string(s.substr(start, i - start));
      char* end = nullptr;
      v.number = std::strtod(v.text.c_str(), &end);
      if (end != v.text.c_str() + v.text.size()) return fail("a malformed number");
    }
    --depth;
    return ok;
  }
};

}  // namespace

std::optional<Value> parse(std::string_view text, std::string& error) {
  Parser p;
  p.s = text;
  Value v;
  if (!p.value(v)) {
    error = p.error;
    return std::nullopt;
  }
  p.ws();
  if (p.i != text.size()) {
    error = "trailing characters at byte " + std::to_string(p.i);
    return std::nullopt;
  }
  return v;
}

}  // namespace palladion::daemon::cli::json
