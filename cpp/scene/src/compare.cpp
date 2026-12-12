#include "compare.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/schema.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/compose.h"

namespace palladion::scene::detail {

namespace {

namespace S = palladion::schema;

/// The bound on one composed value: 2^-23 of the larger magnitude, and 2^-40 of the largest term.
bool within(float a, float b, double terms, double& ratio) {
  if (std::memcmp(&a, &b, sizeof a) == 0) return true;
  if (!std::isfinite(a) || !std::isfinite(b)) return false;
  const double bound = std::ldexp(std::max(std::fabs(double(a)), std::fabs(double(b))), -23) + std::ldexp(terms, -40);
  const double d = std::fabs(double(a) - double(b));
  if (bound > 0) ratio = std::max(ratio, d / bound);
  return d <= bound;
}

/// The largest magnitude among the terms of each component of the composed affine.
std::array<double, 6> terms_of(const Affine2d& h, const Affine2d& p) {
  const auto m = [](std::initializer_list<double> v) {
    double out = 0;
    for (double x : v) out = std::max(out, std::fabs(x));
    return out;
  };
  return {m({h[0] * p[0], h[2] * p[1]}),        m({h[1] * p[0], h[3] * p[1]}),
          m({h[0] * p[2], h[2] * p[3]}),        m({h[1] * p[2], h[3] * p[3]}),
          m({h[0] * p[4], h[2] * p[5], h[4]}), m({h[1] * p[4], h[3] * p[5], h[5]})};
}

std::vector<std::uint8_t> pack_step(const S::OverlayStepT& step) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(S::OverlayStep::Pack(b, &step));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

}  // namespace

Comparison compare_with_production(const FrameDescription& got, std::span<const std::uint8_t> want,
                                   std::uint32_t steps) {
  Comparison out;
  const std::vector<std::uint8_t> mine = to_snapshot(got);
  const bool in_view = std::any_of(got.overlay.begin(), got.overlay.end(), [](const auto& s) {
    return s && std::any_of(s->draws.begin(), s->draws.end(), [](const Draw2* d) { return d->place == Place::InView; });
  });
  if (!in_view) {  // nothing composed: byte for byte
    if (!std::equal(mine.begin(), mine.end(), want.begin(), want.end()))
      out.difference = "the description's bytes differ from the snapshot's";
    return out;
  }
  std::unique_ptr<S::FrameSnapshotT> a(flatbuffers::GetRoot<S::FrameSnapshot>(mine.data())->UnPack());
  std::unique_ptr<S::FrameSnapshotT> b(flatbuffers::GetRoot<S::FrameSnapshot>(want.data())->UnPack());
  const std::size_t na = a->overlay ? a->overlay->steps.size() : 0, nb = b->overlay ? b->overlay->steps.size() : 0;
  if (na == 0 || nb == 0 || (na != 1 && na != steps) || (nb != 1 && nb != steps) || na != got.overlay.size()) {
    out.difference = "the overlay's steps differ in count from the snapshot's";
    return out;
  }
  for (std::uint32_t s = 0; s < steps && out.difference.empty(); ++s) {
    const OverlayStep& g = *got.overlay[std::min<std::size_t>(s, na - 1)];
    S::OverlayStepT& x = *a->overlay->steps[std::min<std::size_t>(s, na - 1)];
    const S::OverlayStepT& y = *b->overlay->steps[std::min<std::size_t>(s, nb - 1)];
    // The description's draws as to_snapshot wrote them: those that show after composing.
    std::vector<const Draw2*> shown;
    for (const Draw2* d : g.draws)
      if (d->place != Place::InView || composed_shows(*d, g.header)) shown.push_back(d);
    if (shown.size() != x.draws.size() || x.draws.size() != y.draws.size()) {
      out.difference = "shutter step " + std::to_string(s) + ": " + std::to_string(x.draws.size()) +
                       " draws after composing against the snapshot's " + std::to_string(y.draws.size());
      break;
    }
    // A copy of the step with each composed value that is within the bound taken from the snapshot,
    // then compared byte for byte (the step expanded where one side collapsed).
    S::OverlayStepT patched;
    for (std::size_t j = 0; j < x.draws.size(); ++j)
      patched.draws.push_back(std::unique_ptr<S::Draw2DT>(new S::Draw2DT(*x.draws[j])));
    for (std::size_t j = 0; j < shown.size(); ++j) {
      const Draw2& d = *shown[j];
      if (d.place != Place::InView || !g.header) continue;
      S::Draw2DT& p = *patched.draws[j];
      const S::Draw2DT& q = *y.draws[j];
      if (!p.transform || !q.transform) continue;
      const std::array<double, 6> t = terms_of(g.header->transform, d.placement);
      std::array<float, 6> m;
      for (std::size_t k = 0; k < 6; ++k) {
        ++out.composed;
        const float pa = p.transform->m()->Get(flatbuffers::uoffset_t(k));
        const float qb = q.transform->m()->Get(flatbuffers::uoffset_t(k));
        m[k] = within(pa, qb, t[k], out.largest_ratio) ? qb : pa;
      }
      p.transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(m));
      if (p.stroke && q.stroke) {
        ++out.composed;
        if (within(p.stroke->width, q.stroke->width, std::fabs(g.header->stroke_scale * d.width_in_view),
                   out.largest_ratio))
          p.stroke->width = q.stroke->width;
      }
    }
    if (pack_step(patched) != pack_step(y))
      out.difference = "shutter step " + std::to_string(s) + ": the composed draws differ from the snapshot's";
  }
  if (!out.difference.empty()) return out;
  a->overlay->steps.clear();
  b->overlay->steps.clear();
  flatbuffers::FlatBufferBuilder fa, fb;
  fa.Finish(S::FrameSnapshot::Pack(fa, a.get()));
  fb.Finish(S::FrameSnapshot::Pack(fb, b.get()));
  if (fa.GetSize() != fb.GetSize() || std::memcmp(fa.GetBufferPointer(), fb.GetBufferPointer(), fa.GetSize()) != 0)
    out.difference = "the view or 3D section differs from the snapshot's";
  return out;
}

std::string compare_with_oracle(const FrameDescription& got, const FrameDescription& oracle) {
  if (got.digest != oracle.digest) return "the description's digest differs from its oracle's";
  if (got.overlay.size() != oracle.overlay.size()) return "the overlay's steps differ in count from its oracle's";
  for (std::size_t s = 0; s < got.overlay.size(); ++s) {
    const auto& a = got.overlay[s]->draws;
    const auto& b = oracle.overlay[s]->draws;
    if (a.size() != b.size()) return "overlay step " + std::to_string(s) + ": the draws differ in count";
    for (std::size_t j = 0; j < a.size(); ++j)
      if (a[j]->entity != b[j]->entity)
        return "overlay step " + std::to_string(s) + ", draw " + std::to_string(j) + ": entity " +
               std::to_string(a[j]->entity) + " against the oracle's " + std::to_string(b[j]->entity);
  }
  const auto& c = got.scene3->cards;
  const auto& d = oracle.scene3->cards;
  for (std::size_t j = 0; j < std::min(c.size(), d.size()); ++j) {
    if (c[j].entity != d[j].entity) return "card " + std::to_string(j) + ": its entity differs from the oracle's";
    if (c[j].content && d[j].content)
      for (std::size_t x = 0; x < std::min(c[j].content->draws.size(), d[j].content->draws.size()); ++x)
        if (c[j].content->draws[x].entity != d[j].content->draws[x].entity)
          return "card " + std::to_string(j) + ", draw " + std::to_string(x) + ": its entity differs from the oracle's";
  }
  for (std::size_t j = 0; j < std::min(got.scene3->draws.size(), oracle.scene3->draws.size()); ++j)
    if (got.scene3->draws[j].entity != oracle.scene3->draws[j].entity)
      return "3D draw " + std::to_string(j) + ": its entity differs from the oracle's";
  return {};
}

}  // namespace palladion::scene::detail
