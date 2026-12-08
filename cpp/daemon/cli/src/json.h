// A small JSON reader for the command line's inputs (frame descriptors, C1 FD14).
#pragma once
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace palladion::daemon::cli::json {

struct Value {
  enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
  bool boolean = false;
  double number = 0;
  std::string text;  // String; for Number, the literal as written
  std::vector<Value> items;
  std::map<std::string, Value> fields;
  const Value* get(const std::string& k) const {
    auto it = fields.find(k);
    return it == fields.end() ? nullptr : &it->second;
  }
};

/// Parses one JSON document; nothing, with `error` set, when it is not one.
std::optional<Value> parse(std::string_view text, std::string& error);

}  // namespace palladion::daemon::cli::json
