// A minimal JSON reader for the parity goldens (tests/parity/goldens): objects, arrays, numbers
// (read with strtod, so a float64 written by Python's repr comes back exact), strings without
// escapes beyond \" and \\, true, false, null. Test-only.
#pragma once
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace json_lite {

struct Value {
  enum class Kind { Null, Bool, Number, String, Array, Object } kind = Kind::Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Value> a;
  std::map<std::string, Value> o;

  const Value& operator[](const std::string& k) const {
    auto it = o.find(k);
    if (it == o.end()) throw std::out_of_range("json: no key " + k);
    return it->second;
  }
  const Value& operator[](std::size_t i) const { return a.at(i); }
  bool has(const std::string& k) const { return o.count(k) != 0; }
  std::vector<double> numbers() const {
    std::vector<double> v;
    for (const Value& x : a) v.push_back(x.n);
    return v;
  }
};

class Parser {
 public:
  explicit Parser(const std::string& text) : t_(text) {}
  Value parse() {
    Value v = value();
    ws();
    if (i_ != t_.size()) throw std::runtime_error("json: trailing text");
    return v;
  }

 private:
  void ws() {
    while (i_ < t_.size() && (t_[i_] == ' ' || t_[i_] == '\n' || t_[i_] == '\r' || t_[i_] == '\t')) ++i_;
  }
  void expect(char c) {
    ws();
    if (i_ >= t_.size() || t_[i_] != c) throw std::runtime_error(std::string("json: expected ") + c);
    ++i_;
  }
  std::string str() {
    expect('"');
    std::string s;
    while (t_.at(i_) != '"') {
      if (t_[i_] == '\\') ++i_;
      s.push_back(t_.at(i_++));
    }
    ++i_;
    return s;
  }
  Value value() {
    ws();
    Value v;
    const char c = t_.at(i_);
    if (c == '{') {
      v.kind = Value::Kind::Object;
      ++i_;
      ws();
      if (t_.at(i_) == '}') return ++i_, v;
      for (;;) {
        std::string k = str();
        expect(':');
        v.o[k] = value();
        ws();
        if (t_.at(i_++) == '}') break;
      }
    } else if (c == '[') {
      v.kind = Value::Kind::Array;
      ++i_;
      ws();
      if (t_.at(i_) == ']') return ++i_, v;
      for (;;) {
        v.a.push_back(value());
        ws();
        if (t_.at(i_++) == ']') break;
      }
    } else if (c == '"') {
      v.kind = Value::Kind::String;
      v.s = str();
    } else if (t_.compare(i_, 4, "true") == 0) {
      v.kind = Value::Kind::Bool, v.b = true, i_ += 4;
    } else if (t_.compare(i_, 5, "false") == 0) {
      v.kind = Value::Kind::Bool, i_ += 5;
    } else if (t_.compare(i_, 4, "null") == 0) {
      i_ += 4;
    } else {
      v.kind = Value::Kind::Number;
      char* end = nullptr;
      v.n = std::strtod(t_.c_str() + i_, &end);
      if (end == t_.c_str() + i_) throw std::runtime_error("json: bad value");
      i_ = std::size_t(end - t_.c_str());
    }
    return v;
  }
  const std::string& t_;
  std::size_t i_ = 0;
};

inline Value read_file(const std::string& path) {
  std::ifstream f(path);
  if (!f) throw std::runtime_error("json: cannot open " + path);
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string text = ss.str();
  return Parser(text).parse();
}

}  // namespace json_lite
