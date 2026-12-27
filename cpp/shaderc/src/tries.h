// What the checker's tries have in common (check.cpp, check_rows.cpp): the numbers that a field's range allows, and what is told.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "shader_run.h"

namespace palladion::shaderc {

inline std::string shown(double v) {
  char s[32];
  std::snprintf(s, sizeof s, "%.4g", v);
  return s;
}

/// Every ranged field somewhere in its range: all at the low end, all at the high, then each at either or between.
inline std::string ranged(const wire::CheckT& q, std::vector<std::uint32_t>& words, std::uint32_t round, Random& random) {
  std::string with;
  std::uint32_t at = 0;
  for (const auto& f : q.fields) {
    if (f->type > kBool) continue;
    const std::uint32_t n = std::uint32_t(f->size) * f->elements;
    for (std::uint32_t k = 0; f->ranged && k < n; ++k) {
      const std::uint32_t pick = round < 2 ? round : random.below(4);
      const double v = pick == 0 ? f->low : pick == 1 ? f->high : f->low + (f->high - f->low) * double(random.unit());
      const double whole = std::nearbyint(std::clamp(v, std::ceil(f->low), std::max(std::ceil(f->low), std::floor(f->high))));
      words[at + k] = f->type == kFloat ? bits(float(v)) : f->type == kInt ? std::uint32_t(std::int32_t(whole)) : std::uint32_t(whole);
      if (k < 4) with += (with.empty() ? "" : ", ") + f->name + (n > 1 ? "[" + std::to_string(k) + "]" : "") + " = " + shown(f->type == kFloat ? v : whole);
    }
    at += n;
  }
  return with;
}

/// The first example of each; a refusal takes the place of the advice on the same.
inline void tell(wire::CheckedT& out, const wire::CheckT& q, const Fault& f, const std::string& where, bool error) {
  const auto same = std::find_if(out.messages.begin(), out.messages.end(), [&](const auto& m) {
    return m->line == (f.at.line ? f.at.line : q.type_line) && m->text.starts_with(f.what.substr(0, f.what.find_first_of("0123456789")));
  });
  if (same != out.messages.end()) {
    if ((*same)->error || !error) return;
    out.messages.erase(same);
  }
  auto m = std::make_unique<wire::MessageT>();
  m->error = error;
  m->file = f.at.line ? f.at.file : q.type_file;
  m->line = f.at.line ? f.at.line : q.type_line;
  m->text = f.what + (where.empty() ? "" : " (" + where + ")");
  out.messages.push_back(std::move(m));
}

}  // namespace palladion::shaderc
