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

namespace {

void put(std::string& out, const void* bytes, std::size_t size) {
  out.append(static_cast<const char*>(bytes), size);
}

}  // namespace

bool EqualSteps::value_key(S::Value type, const void* value, std::string& out) const {
  if (!value) return false;
  const std::uint8_t tag = std::uint8_t(type);
  put(out, &tag, 1);
  if (type == S::Value::Constant) {
    const auto* v = static_cast<const S::Constant*>(value)->values();
    const std::uint32_t size = v ? v->size() : 0;
    put(out, &size, 4);
    if (size) put(out, v->data(), size * sizeof(double));  // bytes: -0 != +0, NaN payloads
    return true;
  }
  if (type == S::Value::ExprRef) {
    const auto* o = static_cast<const S::ExprRef*>(value)->outputs();
    const std::uint32_t size = o ? o->size() : 0;
    put(out, &size, 4);
    for (std::uint32_t k = 0; k < size; ++k) {
      const std::uint32_t node = o->Get(k);
      if (!read_free(node)) return false;
      put(out, &node, 4);
    }
    return true;
  }
  return false;
}

std::optional<std::string> EqualSteps::key(const S::Clip& c) const {
  if (c.release()) return std::nullopt;
  std::string out;
  const std::uint8_t kind = std::uint8_t(c.content_type());
  put(out, &kind, 1);
  switch (c.content_type()) {
    case S::ClipContent::Tween: {
      const S::Tween& t = *c.content_as_Tween();
      if (t.from_type() == S::Value::FromCurrent) return std::nullopt;
      const std::uint32_t rate = t.rate();
      if (rate != kNone && !read_free(rate)) return std::nullopt;
      put(out, &rate, 4);
      if (!value_key(t.from_type(), t.from(), out) || !value_key(t.to_type(), t.to(), out)) return std::nullopt;
      return out;
    }
    case S::ClipContent::ExprClip:
      if (!value_key(S::Value::ExprRef, c.content_as_ExprClip()->value(), out)) return std::nullopt;
      return out;
    default: return std::nullopt;
  }
}

bool EqualSteps::operator()(const S::Clip& a, const S::Clip& b) const {
  const auto ka = key(a);
  return ka && ka == key(b);
}

std::vector<std::int32_t> equal_step_ids(const EqualSteps& equal, const S::Track& track,
                                         std::span<const std::int64_t> start, std::span<const std::int64_t> end) {
  const std::uint32_t n = track.clips() ? track.clips()->size() : 0;
  std::vector<std::int32_t> out(n, -1);
  std::map<std::pair<std::int64_t, std::string>, std::int32_t> first;  // (instant, value) -> its first clip
  for (std::uint32_t c = 0; c < n; ++c) {
    const S::Clip& clip = *track.clips()->Get(c);
    if (clip.mode() != S::ClipMode::Absolute || start[c] != end[c]) continue;
    out[c] = std::int32_t(c);
    if (auto k = equal.key(clip)) out[c] = first.try_emplace({start[c], std::move(*k)}, std::int32_t(c)).first->second;
  }
  return out;
}

}  // namespace palladion::eval
