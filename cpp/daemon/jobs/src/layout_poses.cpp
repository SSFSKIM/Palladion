// Declared layout poses and the travel between slots: layout_poses.h.
#include "layout_poses.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numeric>

namespace palladion::daemon::jobs::layout_poses {

namespace S = palladion::schema;

namespace {

// A table of `T` with every member at its default, for a node that states none of its own.
template <class T, class Create>
const T& defaults(Create create) {
  static const std::vector<std::uint8_t> bytes = [&] {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(create(fbb));
    return std::vector<std::uint8_t>(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  }();
  return *flatbuffers::GetRoot<T>(bytes.data());
}

template <class T>
const T& as(const Source& s) {
  return *reinterpret_cast<const T*>(s.table);
}

template <class V, class Same>
bool same_vectors(const V* a, const V* b, Same same) {
  const std::size_t n = a ? a->size() : 0;
  if (n != (b ? b->size() : 0)) return false;
  for (std::size_t i = 0; i < n; ++i)
    if (!same(a->Get(i), b->Get(i))) return false;
  return true;
}

bool same_number(double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); }

std::string_view text(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

// Whether member `id` of tables `a` and `b` (of the table `o`) holds the same value. The members of
// the layout tables are scalars, strings, Values (a Constant's values or an ExprRef's outputs), and
// vectors of GridTrack or of strings.
bool same_member(const reflection::Object& o, std::uint16_t id, const flatbuffers::Table& a,
                 const flatbuffers::Table& b) {
  const reflection::Field* f = nullptr;
  const reflection::Field* type = nullptr;  // a union's type, the field before its value
  for (const reflection::Field* x : *o.fields()) {
    if (x->id() == id) f = x;
    if (x->id() + 1 == id && x->type()->base_type() == reflection::UType) type = x;
  }
  if (f == nullptr) return true;
  const reflection::BaseType bt = f->type()->base_type();
  if (flatbuffers::IsInteger(bt)) return flatbuffers::GetAnyFieldI(a, *f) == flatbuffers::GetAnyFieldI(b, *f);
  if (flatbuffers::IsFloat(bt)) return same_number(flatbuffers::GetAnyFieldF(a, *f), flatbuffers::GetAnyFieldF(b, *f));
  if (bt == reflection::String)
    return text(a.GetPointer<const flatbuffers::String*>(f->offset())) ==
           text(b.GetPointer<const flatbuffers::String*>(f->offset()));
  if (bt == reflection::Union && type) {
    const std::int64_t ta = flatbuffers::GetAnyFieldI(a, *type);
    if (ta != flatbuffers::GetAnyFieldI(b, *type)) return false;
    const auto* x = a.GetPointer<const flatbuffers::Table*>(f->offset());
    const auto* y = b.GetPointer<const flatbuffers::Table*>(f->offset());
    if (x == nullptr || y == nullptr) return x == y;
    switch (S::Value(ta)) {
      case S::Value::Constant:
        return same_vectors(reinterpret_cast<const S::Constant*>(x)->values(),
                            reinterpret_cast<const S::Constant*>(y)->values(), same_number);
      case S::Value::ExprRef:
        return same_vectors(reinterpret_cast<const S::ExprRef*>(x)->outputs(),
                            reinterpret_cast<const S::ExprRef*>(y)->outputs(),
                            [](std::uint32_t p, std::uint32_t q) { return p == q; });
      default:
        return true;  // no value of its own (FromCurrent, which the validator refuses in a layout length)
    }
  }
  if (bt == reflection::Vector && f->type()->element() == reflection::String)
    return same_vectors(a.GetPointer<const flatbuffers::Vector<flatbuffers::Offset<flatbuffers::String>>*>(f->offset()),
                        b.GetPointer<const flatbuffers::Vector<flatbuffers::Offset<flatbuffers::String>>*>(f->offset()),
                        [](const flatbuffers::String* p, const flatbuffers::String* q) { return text(p) == text(q); });
  if (bt == reflection::Vector && f->type()->element() == reflection::Obj)  // GridTrack, the one such vector
    return same_vectors(a.GetPointer<const flatbuffers::Vector<flatbuffers::Offset<S::GridTrack>>*>(f->offset()),
                        b.GetPointer<const flatbuffers::Vector<flatbuffers::Offset<S::GridTrack>>*>(f->offset()),
                        [](const S::GridTrack* p, const S::GridTrack* q) {
                          return p->sizing() == q->sizing() && same_number(p->value(), q->value());
                        });
  return true;
}

const reflection::Object& object_of(S::LayoutState kind) {
  switch (kind) {
    case S::LayoutState::FlexContainer: return ir::object_of<S::FlexContainer>();
    case S::LayoutState::GridContainer: return ir::object_of<S::GridContainer>();
    default: return ir::object_of<S::LayoutItem>();
  }
}

}  // namespace

Sources base_sources(const S::ScenePackage& pkg) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  Sources out(nodes ? nodes->size() : 0);
  for (std::uint32_t i = 0; i < out.size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    const void* kind = n.kind_as_FlexContainer() ? static_cast<const void*>(n.kind_as_FlexContainer())
                                                  : static_cast<const void*>(n.kind_as_GridContainer());
    if (kind) out[i].kind.fill(Source{reinterpret_cast<const flatbuffers::Table*>(kind), -1});
    if (n.layout_item()) out[i].item.fill(Source{reinterpret_cast<const flatbuffers::Table*>(n.layout_item()), -1});
  }
  return out;
}

void apply(Sources& sources, const S::LayoutSet& set, std::uint32_t pose) {
  if (set.node() >= sources.size() || set.state() == nullptr || set.fields() == nullptr) return;
  std::array<Source, kFields>& to =
      set.state_type() == S::LayoutState::LayoutItem ? sources[set.node()].item : sources[set.node()].kind;
  const Source s{static_cast<const flatbuffers::Table*>(set.state()), int(pose)};
  for (const std::uint16_t id : *set.fields())
    if (id < kFields) to[id] = s;
}

const S::FlexContainer& flex(const Source& s) {
  return s.table ? as<S::FlexContainer>(s)
                 : defaults<S::FlexContainer>([](auto& fbb) { return S::CreateFlexContainer(fbb); });
}
const S::GridContainer& grid(const Source& s) {
  return s.table ? as<S::GridContainer>(s)
                 : defaults<S::GridContainer>([](auto& fbb) { return S::CreateGridContainer(fbb); });
}
const S::LayoutItem& item(const Source& s) {
  return s.table ? as<S::LayoutItem>(s) : defaults<S::LayoutItem>([](auto& fbb) { return S::CreateLayoutItem(fbb); });
}

std::vector<Tie> ties(const S::ScenePackage& pkg, std::span<const std::uint32_t> poses) {
  std::vector<Tie> out;
  const auto* all = pkg.composition()->layout_poses();
  for (std::size_t x = 0; x < poses.size(); ++x)
    for (std::size_t y = x + 1; y < poses.size(); ++y) {
      const S::LayoutPose& a = *all->Get(poses[x]);
      const S::LayoutPose& b = *all->Get(poses[y]);
      if (!a.sets() || !b.sets()) continue;
      const std::size_t first = out.size();
      for (const S::LayoutSet* sa : *a.sets())
        for (const S::LayoutSet* sb : *b.sets()) {
          if (sa->node() != sb->node() || sa->state_type() != sb->state_type() || !sa->state() || !sb->state() ||
              !sa->fields() || !sb->fields())
            continue;
          const reflection::Object& o = object_of(sa->state_type());
          const auto& ta = *static_cast<const flatbuffers::Table*>(sa->state());
          const auto& tb = *static_cast<const flatbuffers::Table*>(sb->state());
          std::vector<std::uint16_t> both;
          std::set_intersection(sa->fields()->begin(), sa->fields()->end(), sb->fields()->begin(),
                                sb->fields()->end(), std::back_inserter(both));
          for (const std::uint16_t id : both) {
            const bool equal = same_member(o, id, ta, tb);
            std::string member;
            for (const reflection::Field* f : *o.fields())
              if (f->id() == id)
                member = std::string(S::EnumNameLayoutState(sa->state_type())) + "." + f->name()->str();
            const bool seen = std::any_of(out.begin() + std::ptrdiff_t(first), out.end(), [&](const Tie& t) {
              return t.node == sa->node() && t.member == member;
            });
            if (!seen) out.push_back({poses[x], poses[y], sa->node(), member, equal});
          }
        }
      std::sort(out.begin() + std::ptrdiff_t(first), out.end(), [](const Tie& p, const Tie& q) {
        return p.node != q.node ? p.node < q.node : p.member < q.member;
      });
    }
  return out;
}

std::vector<Governing> governing(std::span<const Span> spans, std::vector<Absorbed>& absorbed) {
  // By start; among equal starts the one that ends last first, then the first declared: the order
  // in which a span, when it begins, either takes over or is absorbed for good.
  std::vector<std::uint32_t> order(spans.size());
  std::iota(order.begin(), order.end(), 0u);
  std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
    if (spans[a].start != spans[b].start) return spans[a].start < spans[b].start;
    if (spans[a].end != spans[b].end) return spans[a].end > spans[b].end;
    return spans[a].pose < spans[b].pose;
  });
  std::vector<Governing> out;
  for (const std::uint32_t k : order) {
    const Span& s = spans[k];
    if (!out.empty() && s.start < out.back().until) {
      const Span& current = spans[out.back().span];
      if (s.end <= current.end) {  // inside one that ends as late or later: never governs
        absorbed.push_back({k, out.back().span});
        continue;
      }
      out.back().until = s.start;  // cut short: `s` ends later and takes over here
    }
    out.push_back({k, s.start, s.end});
  }
  return out;
}

namespace {

const Slot& in_force(std::span<const Slot> slots, std::int64_t frame) {
  auto next = std::upper_bound(slots.begin(), slots.end(), frame,
                               [](std::int64_t f, const Slot& s) { return f < s.frame; });
  return next == slots.begin() ? *next : *std::prev(next);
}

}  // namespace

std::vector<Travel> travels(std::span<const Slot> slots, std::span<const Span> spans,
                            std::span<const Governing> gov, const Reached& reached) {
  std::vector<Travel> out;
  if (slots.empty()) return out;
  const Governing* before = nullptr;  // the stretch before this one
  Travel previous;                    // and its travel, written or not
  for (const Governing& g : gov) {
    const Span& s = spans[g.span];
    Travel t;
    t.start = s.start;
    t.end = s.end;
    t.until = g.until;
    t.rate = s.rate;
    const Slot& to = in_force(slots, s.end);
    t.to[0] = to.x, t.to[1] = to.y;
    if (before != nullptr && before->until == g.start && spans[before->span].end > g.start) {
      // Taken over from a span still running at S: where that one had carried the node.
      const double r = reached(spans[before->span], g.start);
      for (int c = 0; c < 2; ++c) t.from[c] = previous.from[c] + (previous.to[c] - previous.from[c]) * r;
      t.carried = int(before->span);
    } else {
      const Slot& from = in_force(slots, g.start);
      t.from[0] = from.x, t.from[1] = from.y;
    }
    before = &g;
    previous = t;
    // No travel where the node stands still and no slot of it would show through.
    const auto at_from = [&](const Slot& k) { return k.x == t.from[0] && k.y == t.from[1]; };
    const bool still = t.from[0] == t.to[0] && t.from[1] == t.to[1] && at_from(in_force(slots, g.start)) &&
                       std::all_of(slots.begin(), slots.end(), [&](const Slot& k) {
                         return !(g.start < k.frame && k.frame < g.until) || at_from(k);
                       });
    if (!still) out.push_back(t);
  }
  return out;
}

}  // namespace palladion::daemon::jobs::layout_poses
