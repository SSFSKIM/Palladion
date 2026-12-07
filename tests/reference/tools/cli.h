// Small helpers shared by the harness's commands: a JSON writer and argument parsing.
#pragma once
#include <cmath>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace palladion::reference::cli {

// Builds one JSON document in order. Numbers that are not finite are written as null.
class Json {
 public:
  Json& obj() { return open('{'); }
  Json& arr() { return open('['); }
  Json& end() {
    char c = stack_.back() == '{' ? '}' : ']';
    stack_.pop_back();
    s_ += '\n';
    s_.append(stack_.size(), ' ');
    s_ += c;
    first_ = false;
    return *this;
  }
  Json& key(const std::string& k) {
    sep();
    str(k);
    s_ += ": ";
    after_key_ = true;
    return *this;
  }
  Json& val(double v) {
    sep();
    if (!std::isfinite(v)) {
      s_ += "null";
    } else {
      char b[40];
      std::snprintf(b, sizeof b, "%.17g", v);
      s_ += b;
    }
    return *this;
  }
  Json& val(long long v) { return raw(std::to_string(v)); }
  Json& val(unsigned long long v) { return raw(std::to_string(v)); }
  Json& val(int v) { return val((long long)v); }
  Json& val(size_t v) { return val((unsigned long long)v); }
  Json& val(bool v) { return raw(v ? "true" : "false"); }
  Json& val(const char* v) { return val(std::string(v)); }
  Json& val(const std::string& v) {
    sep();
    str(v);
    return *this;
  }
  Json& val(const std::optional<double>& v) { return v ? val(*v) : raw("null"); }
  Json& null() { return raw("null"); }
  template <class T>
  Json& kv(const std::string& k, const T& v) {
    key(k);
    return val(v);
  }
  const std::string& text() const { return s_; }

 private:
  Json& open(char c) {
    sep();
    s_ += c;
    stack_.push_back(c);
    first_ = true;
    return *this;
  }
  Json& raw(const std::string& v) {
    sep();
    s_ += v;
    return *this;
  }
  void sep() {
    if (after_key_) {
      after_key_ = false;
      return;
    }
    if (stack_.empty()) return;
    if (!first_) s_ += ',';
    s_ += '\n';
    s_.append(stack_.size(), ' ');
    first_ = false;
  }
  void str(const std::string& v) {
    s_ += '"';
    for (char c : v) {
      if (c == '"' || c == '\\') {
        s_ += '\\';
        s_ += c;
      } else if ((unsigned char)c < 0x20) {
        char b[8];
        std::snprintf(b, sizeof b, "\\u%04x", c);
        s_ += b;
      } else {
        s_ += c;
      }
    }
    s_ += '"';
  }
  std::string s_;
  std::vector<char> stack_;
  bool first_ = true, after_key_ = false;
};

inline void write_text(const std::string& path, const std::string& text) {
  std::string tmp = path + ".tmp";
  FILE* f = std::fopen(tmp.c_str(), "w");
  if (!f) throw std::runtime_error("cannot write " + path);
  bool ok = std::fputs(text.c_str(), f) >= 0 && std::fputc('\n', f) != EOF;
  ok = std::fclose(f) == 0 && ok;
  if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) throw std::runtime_error("cannot write " + path);
}

// "WxH" -> (W, H)
inline std::pair<int, int> parse_size(const std::string& s) {
  size_t x = s.find('x');
  if (x == std::string::npos) throw std::runtime_error("bad size '" + s + "', expected WxH");
  int w = std::stoi(s.substr(0, x)), h = std::stoi(s.substr(x + 1));
  if (w <= 0 || h <= 0) throw std::runtime_error("bad size '" + s + "'");
  return {w, h};
}

struct Args {
  std::vector<std::string> v;
  size_t i = 0;
  bool more() const { return i < v.size(); }
  const std::string& peek() const { return v[i]; }
  std::string next(const std::string& what) {
    if (i >= v.size()) throw std::runtime_error("missing " + what);
    return v[i++];
  }
};

}  // namespace palladion::reference::cli
