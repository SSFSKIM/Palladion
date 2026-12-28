#include "compare.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/schema.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/compose.h"

namespace palladion::scene::detail {

ExponentCost exponent_cost(double x) {
  // From the bits, as frexp gives it: e = floor(log2 |x|), so 2^e <= |x| < 2^(e+1); the cost up is
  // e + 1, or e for a power of two (the significand's fraction zero), and down -e.
  ExponentCost c;
  const std::uint64_t b = std::bit_cast<std::uint64_t>(x);
  const int field = int(b >> 52 & 0x7ff);
  const std::uint64_t fraction = b & ((std::uint64_t{1} << 52) - 1);
  if (field == 0x7ff) {
    c.finite = false;
    return c;
  }
  int e = 0;
  bool power = false;
  if (field == 0) {  // a subnormal: fraction x 2^-1074
    if (fraction == 0) return c;
    e = (63 - std::countl_zero(fraction)) - 1074;
    power = (fraction & (fraction - 1)) == 0;
  } else {
    e = field - 1023;
    power = fraction == 0;
  }
  c.up = std::max(0, power ? e : e + 1);
  c.down = std::max(0, -e);
  return c;
}

void RangeCost::add(double x) {
  const ExponentCost c = exponent_cost(x);
  finite = finite && c.finite;
  up += c.up;
  down += c.down;
}

void RangeCost::add_largest(std::span<const double> xs) {
  // An entry's up cost never falls as |x| grows and its down cost never rises (exponent_cost), so the
  // largest up is the largest finite magnitude's and the largest down the smallest nonzero finite
  // one's (0 costs nothing). A finite double's magnitude orders as its bits with the sign cleared, so
  // the two are found by integer comparison and costed once each; the same result as costing every
  // entry (compose_test.cpp checks it against that form).
  constexpr std::uint64_t kMagnitude = ~(std::uint64_t{1} << 63), kInfinity = std::uint64_t{0x7ff} << 52;
  std::uint64_t largest = 0, smallest = kInfinity;
  for (double x : xs) {
    const std::uint64_t m = std::bit_cast<std::uint64_t>(x) & kMagnitude;
    if (m >= kInfinity) {
      finite = false;
      continue;
    }
    largest = std::max(largest, m);
    if (m != 0) smallest = std::min(smallest, m);
  }
  up += exponent_cost(std::bit_cast<double>(largest)).up;
  if (smallest != kInfinity) down += exponent_cost(std::bit_cast<double>(smallest)).down;
}

HeaderRange header_in_range(std::span<const double, 16> w, double stroke_scale) {
  // Column-major: the linear part's entries 0-2, 4-6, 8-10; the translation 12-14.
  const double linear[9] = {w[0], w[1], w[2], w[4], w[5], w[6], w[8], w[9], w[10]};
  const double translation[3] = {w[12], w[13], w[14]};
  RangeCost m;
  m.add_largest(linear);
  m.add_largest(translation);
  RangeCost s;
  s.add(stroke_scale);
  return {m.within(kHeaderUp, kHeaderDown), stroke_scale != 0 && s.within(kScaleUp, kScaleDown)};
}


namespace {

namespace S = palladion::schema;

/// The bound on one composed value (compare.h): 2^-23 of the larger magnitude, `gamma` of the
/// absolute product's component, and float32's subnormal step; the ratio met, into `out`.
bool within(float a, float b, double terms, double gamma, std::uint32_t entity, Comparison& out) {
  if (std::memcmp(&a, &b, sizeof a) == 0) return true;
  if (!std::isfinite(a) || !std::isfinite(b)) return false;
  const double bound = std::ldexp(std::max(std::fabs(double(a)), std::fabs(double(b))), -23) + gamma * terms +
                       std::ldexp(1.0, -149);
  const double d = std::fabs(double(a) - double(b));
  if (d / bound > out.largest_ratio) {
    out.largest_ratio = d / bound;
    out.largest_entity = entity;
  }
  return d <= bound;
}

/// gamma_k = k u / (1 - k u), u = 2^-53 (Higham's bound on k rounded operations); unbounded past
/// k u >= 1 (no chain reaches it: k would be 2^53).
double gamma(double k) {
  const double ku = std::ldexp(k, -53);
  return ku < 1 ? ku / (1 - ku) : std::numeric_limits<double>::infinity();
}

/// Each component of |h| |p|, the composed affine of the absolute values.
std::array<double, 6> terms_of(const Affine2d& h, const Affine2d& p) {
  Affine2d a, b;
  for (std::size_t k = 0; k < 6; ++k) a[k] = std::fabs(h[k]), b[k] = std::fabs(p[k]);
  return composed_affine(a, b);
}

std::vector<std::uint8_t> pack_step(const S::OverlayStepT& step) {
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);  // a field at its default stays, so a signed zero is kept (review #6)
  b.Finish(S::OverlayStep::Pack(b, &step));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

template <class Table, class T>
std::vector<std::uint8_t> packed(const std::unique_ptr<T>& t) {
  if (!t) return {};
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  b.Finish(Table::Pack(b, t.get()));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

template <class Table, class T>
std::string first_of(const char* what, const std::vector<std::unique_ptr<T>>& a, const std::vector<std::unique_ptr<T>>& b) {
  if (a.size() != b.size()) return std::string("the number of ") + what + "s, " + std::to_string(a.size()) + " and " + std::to_string(b.size());
  for (std::size_t k = 0; k < a.size(); ++k)
    if (packed<Table>(a[k]) != packed<Table>(b[k])) return std::string(what) + " " + std::to_string(k);
  return {};
}

/// Which part of the two snapshots differs first.
std::string where(const std::vector<std::uint8_t>& mine, std::span<const std::uint8_t> want) {
  std::unique_ptr<S::FrameSnapshotT> a(flatbuffers::GetRoot<S::FrameSnapshot>(mine.data())->UnPack());
  std::unique_ptr<S::FrameSnapshotT> b(flatbuffers::GetRoot<S::FrameSnapshot>(want.data())->UnPack());
  if (packed<S::ViewSection>(a->view) != packed<S::ViewSection>(b->view)) return "the view";
  if (!a->tier1 != !b->tier1) return "whether there is 3D";
  if (a->tier1) {
    const S::Tier1SectionT &x = *a->tier1, &y = *b->tier1;
    for (std::string s : {first_of<S::Lamp>("lamp", x.lamps, y.lamps), first_of<S::Tier1Draw>("3D draw", x.draws, y.draws),
                          first_of<S::InWorldCard>("card", x.cards, y.cards)})
      if (!s.empty()) return s;
    if (packed<S::SkyLight>(x.sky) != packed<S::SkyLight>(y.sky)) return "the sky";
    if (packed<S::FillLight>(x.fill) != packed<S::FillLight>(y.fill)) return "the fill";
    if (packed<S::SentAround>(x.sent) != packed<S::SentAround>(y.sent)) return "what surfaces send on";
    if (packed<S::Tier1Section>(a->tier1) != packed<S::Tier1Section>(b->tier1)) return "the 3D, but for its lamps, draws, cards, sky, fill and sent light";
  }
  if (packed<S::OverlaySection>(a->overlay) != packed<S::OverlaySection>(b->overlay)) return "the overlay";
  if (packed<S::WorldSection>(a->world) != packed<S::WorldSection>(b->world)) return "the layers in the world";
  if (packed<S::FinishSection>(a->finish) != packed<S::FinishSection>(b->finish)) return "the finish";
  return "something else";
}

}  // namespace

std::vector<std::uint8_t> with_all_light(std::span<const std::uint8_t> snapshot, const FrameDescription* got) {
  std::unique_ptr<S::FrameSnapshotT> s(flatbuffers::GetRoot<S::FrameSnapshot>(snapshot.data())->UnPack());
  if (s->tier1) s->tier1->fill.reset(), s->tier1->sent.reset();
  if (s->tier1 && !s->tier1->sky && got && got->scene3 && !got->scene3->sky.dark()) {
    const std::vector<std::uint8_t> mine = to_snapshot(*got);
    std::unique_ptr<S::FrameSnapshotT> m(flatbuffers::GetRoot<S::FrameSnapshot>(mine.data())->UnPack());
    if (m->tier1) s->tier1->sky = std::move(m->tier1->sky);
  }
  flatbuffers::FlatBufferBuilder b(snapshot.size());
  b.ForceDefaults(true);  // as every snapshot is written
  b.Finish(S::FrameSnapshot::Pack(b, s.get()));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

Comparison compare_with_production(const FrameDescription& got, std::span<const std::uint8_t> want,
                                   std::uint32_t steps, std::span<const std::uint32_t> view_depth) {
  Comparison out;
  const std::vector<std::uint8_t> mine = to_snapshot(got);
  const bool in_view = std::any_of(got.overlay.begin(), got.overlay.end(), [](const auto& s) {
    return s && std::any_of(s->draws.begin(), s->draws.end(), [](const Draw2* d) { return d->place == Place::InView; });
  });
  if (!in_view) {  // nothing composed: byte for byte
    if (!std::equal(mine.begin(), mine.end(), want.begin(), want.end()))
      out.difference = "the description's bytes differ from the snapshot's: " + where(mine, want);
    return out;
  }
  std::unique_ptr<S::FrameSnapshotT> a(flatbuffers::GetRoot<S::FrameSnapshot>(mine.data())->UnPack());
  std::unique_ptr<S::FrameSnapshotT> b(flatbuffers::GetRoot<S::FrameSnapshot>(want.data())->UnPack());
  const std::size_t na = a->overlay ? a->overlay->steps.size() : 0, nb = b->overlay ? b->overlay->steps.size() : 0;
  const std::size_t ng = got.overlay.size();  // to_snapshot may store steps once that composing made equal
  if (na == 0 || nb == 0 || ng == 0 || (na != 1 && na != steps) || (nb != 1 && nb != steps) || (ng != 1 && ng != steps)) {
    out.difference = "the overlay's steps differ in count from the snapshot's";
    return out;
  }
  for (std::uint32_t s = 0; s < steps && out.difference.empty(); ++s) {
    const OverlayStep& g = *got.overlay[std::min<std::size_t>(s, ng - 1)];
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
    if (x.base) patched.base = std::make_unique<S::Vec3f>(*x.base);
    patched.groups = x.groups;
    for (std::size_t j = 0; j < x.draws.size(); ++j)
      patched.draws.push_back(std::unique_ptr<S::Draw2DT>(new S::Draw2DT(*x.draws[j])));
    for (std::size_t j = 0; j < shown.size(); ++j) {
      const Draw2& d = *shown[j];
      if (d.place != Place::InView || !g.header) continue;
      S::Draw2DT& p = *patched.draws[j];
      const S::Draw2DT& q = *y.draws[j];
      if (!p.transform || !q.transform) continue;
      const std::array<double, 6> t = terms_of(g.header->transform, d.placement);
      const std::uint32_t n = std::max<std::uint32_t>(1, d.entity < view_depth.size() ? view_depth[d.entity] : 0);
      std::array<float, 6> m;
      for (std::size_t k = 0; k < 6; ++k) {
        ++out.composed;
        const float pa = p.transform->m()->Get(flatbuffers::uoffset_t(k));
        const float qb = q.transform->m()->Get(flatbuffers::uoffset_t(k));
        m[k] = within(pa, qb, t[k], 2 * gamma(4 * double(n)), d.entity, out) ? qb : pa;
      }
      p.transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(m));
      if (p.stroke && q.stroke) {
        ++out.composed;
        if (within(p.stroke->width, q.stroke->width, std::fabs(g.header->stroke_scale * d.width_in_view),
                   2 * gamma(double(n) + 1), d.entity, out))
          p.stroke->width = q.stroke->width;
      }
    }
    if (pack_step(patched) != pack_step(y)) {
      out.difference = "shutter step " + std::to_string(s) + ": the composed draws differ from the snapshot's";
      for (std::size_t j = 0; j < y.draws.size(); ++j) {
        const S::Draw2DT &p = *patched.draws[j], &q = *y.draws[j];
        const auto alone = [](const S::Draw2DT& d) {
          S::OverlayStepT step;
          step.draws.push_back(std::make_unique<S::Draw2DT>(d));
          return pack_step(step);
        };
        if (alone(p) == alone(q)) continue;
        char what[160];
        std::snprintf(what, sizeof what, ": draw %zu, entity %u for %u, opacity %.9g for %.9g, brightness %.9g for %.9g", j, p.entity, q.entity,
                      double(p.opacity), double(q.opacity), double(p.brightness.value_or(1)), double(q.brightness.value_or(1)));
        out.difference += what;
        break;
      }
    }
  }
  if (!out.difference.empty()) return out;
  a->overlay->steps.clear();
  b->overlay->steps.clear();
  flatbuffers::FlatBufferBuilder fa, fb;
  fa.ForceDefaults(true);
  fb.ForceDefaults(true);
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
  if (got.finish && got.finish->fixed && oracle.finish && oracle.finish->fixed)  // the digest has the rest
    for (std::size_t j = 0; j < std::min(got.finish->fixed->draws.size(), oracle.finish->fixed->draws.size()); ++j)
      if (got.finish->fixed->draws[j]->entity != oracle.finish->fixed->draws[j]->entity)
        return "over the finish, draw " + std::to_string(j) + ": its entity differs from the oracle's";
  if (got.world.size() != oracle.world.size()) return "the layers in the world differ in count from its oracle's";
  for (std::size_t l = 0; l < got.world.size(); ++l) {
    const SeenLayer &a = got.world[l], &b = oracle.world[l];
    const std::string at = "layer " + std::to_string(l) + " in the world";
    if (a.entity != b.entity) return at + ": entity " + std::to_string(a.entity) + " against the oracle's " + std::to_string(b.entity);
    if (!a.content || !b.content) continue;  // the digest has it
    const auto &x = a.content->draws, &y = b.content->draws;
    if (x.size() != y.size()) return at + ": the draws differ in count";
    for (std::size_t j = 0; j < x.size(); ++j)
      if (x[j]->entity != y[j]->entity)
        return at + ", draw " + std::to_string(j) + ": entity " + std::to_string(x[j]->entity) + " against the oracle's " +
               std::to_string(y[j]->entity);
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
  for (std::uint32_t j = 0; j < std::min(got.scene3->draw_count, oracle.scene3->draw_count); ++j)
    if (got.scene3->draw(j).entity != oracle.scene3->draw(j).entity)
      return "3D draw " + std::to_string(j) + ": its entity differs from the oracle's";
  return {};
}

}  // namespace palladion::scene::detail
