#include "equal_steps.h"

#include <cstring>
#include <map>

#include "palladion/eval/expr_graph.h"

namespace palladion::eval {

namespace S = palladion::schema;

bool EqualSteps::read_free(std::uint32_t node) const {
  std::call_once(filled_, [&] {
    if (!expr_ || !expr_->nodes()) return;
    // The graph is topologically ordered: operands come first. An operand out of
    // order or range counts as a read, so a malformed graph is never equal.
    const Graph g = from_schema(expr_);
    reads_.assign(g.nodes.size(), 0);
    for (std::uint32_t i = 0; i < g.nodes.size(); ++i) {
      bool r = g.nodes[i].op == ExprOp::Read;
      for (std::uint32_t k : g.nodes[i].operands()) r = r || k >= i || reads_[k];
      reads_[i] = r;
    }
  });
  return node < reads_.size() && !reads_[node];
}

bool EqualSteps::same(S::Value ta, const void* a, S::Value tb, const void* b) const {
  if (ta != tb || !a || !b) return false;
  if (ta == S::Value::Constant) {
    const auto* x = static_cast<const S::Constant*>(a)->values();
    const auto* y = static_cast<const S::Constant*>(b)->values();
    if (!x || !y || x->size() != y->size()) return false;
    return std::memcmp(x->data(), y->data(), x->size() * sizeof(double)) == 0;  // bytes: -0 != +0, NaN payloads
  }
  if (ta == S::Value::ExprRef) {
    const auto* x = static_cast<const S::ExprRef*>(a)->outputs();
    const auto* y = static_cast<const S::ExprRef*>(b)->outputs();
    if (!x || !y || x->size() != y->size()) return false;
    for (std::uint32_t k = 0; k < x->size(); ++k)
      if (x->Get(k) != y->Get(k) || !read_free(x->Get(k))) return false;
    return true;
  }
  return false;
}

bool EqualSteps::operator()(const S::Clip& a, const S::Clip& b) const {
  if (a.release() || b.release() || a.content_type() != b.content_type()) return false;
  switch (a.content_type()) {
    case S::ClipContent::Tween: {
      const S::Tween& x = *a.content_as_Tween();
      const S::Tween& y = *b.content_as_Tween();
      if (x.from_type() == S::Value::FromCurrent || y.from_type() == S::Value::FromCurrent) return false;
      if (x.rate() != y.rate() || (x.rate() != kNone && !read_free(x.rate()))) return false;
      return same(x.from_type(), x.from(), y.from_type(), y.from()) && same(x.to_type(), x.to(), y.to_type(), y.to());
    }
    case S::ClipContent::ExprClip:
      return same(S::Value::ExprRef, a.content_as_ExprClip()->value(), S::Value::ExprRef,
                  b.content_as_ExprClip()->value());
    default: return false;
  }
}

std::vector<std::int32_t> equal_step_ids(const EqualSteps& equal, const S::Track& track,
                                         std::span<const std::int64_t> start, std::span<const std::int64_t> end) {
  const std::uint32_t n = track.clips() ? track.clips()->size() : 0;
  std::vector<std::int32_t> out(n, -1);
  std::map<std::int64_t, std::vector<std::uint32_t>> firsts;  // by instant: the first clip of each value
  for (std::uint32_t c = 0; c < n; ++c) {
    const S::Clip& clip = *track.clips()->Get(c);
    if (clip.mode() != S::ClipMode::Absolute || start[c] != end[c]) continue;
    std::vector<std::uint32_t>& seen = firsts[start[c]];
    out[c] = std::int32_t(c);
    for (std::uint32_t f : seen)
      if (equal(*track.clips()->Get(f), clip)) {
        out[c] = std::int32_t(f);
        break;
      }
    if (out[c] == std::int32_t(c)) seen.push_back(c);
  }
  return out;
}

}  // namespace palladion::eval
