// What the targets that write text share (codegen.h): straight-line statements, one a value, loops as `for`. C's infix operators, which MSL
// and Slang both have.
#pragma once
#include <string>

#include "codegen.h"

namespace palladion::render::expr::detail {

class TextTarget : public Target {
 public:
  TextTarget() { text_.push_back(""); }

  V ulit(std::uint32_t x) override { return lit(std::to_string(x) + "u", Ty::U); }
  V blit(bool x) override { return lit(x ? "true" : "false", Ty::B); }

  V bin(Bin op, V a, V b) override {
    const std::string &x = text_[a.id], &y = text_[b.id];
    auto infix = [&](Ty t, const char* o) { return def(t, x + " " + o + " " + y); };
    switch (op) {
      case Bin::FAdd: return infix(Ty::F, "+");
      case Bin::FSub: return infix(Ty::F, "-");
      case Bin::FMul: return infix(Ty::F, "*");
      case Bin::FDiv: return infix(Ty::F, "/");
      case Bin::FLt: return infix(Ty::B, "<");
      case Bin::FLe: return infix(Ty::B, "<=");
      case Bin::FEq: return infix(Ty::B, "==");
      case Bin::FMax: return def(Ty::F, most(x, y));
      case Bin::And: return infix(Ty::B, "&&");
      case Bin::Or: return infix(Ty::B, "||");
      case Bin::IAdd: return infix(Ty::U, "+");
      case Bin::IMul: return infix(Ty::U, "*");
      case Bin::UDiv: return infix(Ty::U, "/");
      case Bin::UMod: return infix(Ty::U, "%");
      case Bin::ULt: return infix(Ty::B, "<");
      case Bin::UEq: return infix(Ty::B, "==");
      case Bin::Xor: return infix(Ty::U, "^");
      case Bin::Shr: return infix(Ty::U, ">>");
    }
    return {};
  }

  std::vector<V> loop_begin(std::uint32_t trips, std::span<const V> init, V& index) override {
    const std::uint32_t n = loops_++;
    std::vector<V> st;
    for (std::size_t j = 0; j < init.size(); ++j) {
      const std::string name = "s" + std::to_string(n) + "_" + std::to_string(j);
      line(std::string(type(init[j].ty)) + " " + name + " = " + text_[init[j].id] + ";");
      st.push_back(lit(name, init[j].ty));
    }
    const std::string k = "k" + std::to_string(n);
    line("for (uint " + k + " = 0u; " + k + " < " + std::to_string(trips) + "u; ++" + k + ") {");
    ++indent_;
    open_.push_back(st);
    index = def(Ty::F, "float(" + k + ")");
    return st;
  }

  std::vector<V> loop_end(std::span<const V> updates) override {
    std::vector<V> st = open_.back();
    open_.pop_back();
    // Updates are taken from the states at the iteration's start: copy, then assign.
    std::vector<std::string> tmp;
    for (std::size_t j = 0; j < updates.size(); ++j) tmp.push_back(text_[def(st[j].ty, text_[updates[j].id]).id]);
    for (std::size_t j = 0; j < updates.size(); ++j) line(text_[st[j].id] + " = " + tmp[j] + ";");
    --indent_;
    line("}");
    return st;
  }

 protected:
  virtual std::string most(const std::string& x, const std::string& y) const = 0;
  static const char* type(Ty t) { return t == Ty::F ? "float" : t == Ty::B ? "bool" : "uint"; }
  V lit(const std::string& s, Ty t) {
    text_.push_back(s);
    return {static_cast<std::uint32_t>(text_.size() - 1), t};
  }
  V def(Ty t, const std::string& expr) {
    const std::string name = "t" + std::to_string(text_.size());
    line(std::string(type(t)) + " " + name + " = " + expr + ";");
    return lit(name, t);
  }
  void line(const std::string& s) {
    body_.append(4 * (indent_ + 1), ' ');
    body_ += s;
    body_ += '\n';
  }

  std::vector<std::string> text_;  // by a value's id, how it is written
  std::string body_;

 private:
  int indent_ = 0;
  std::uint32_t loops_ = 0;
  std::vector<std::vector<V>> open_;
};

}  // namespace palladion::render::expr::detail
