#include "palladion/eval/view_scene.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <span>
#include <memory>
#include <string>
#include <utility>

#include "palladion/eval/finish.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/shaders.h"
#include "palladion/ir/container.h"
#include "row_checks.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;
using P = S::PropertyId;

/// What of a group is the camera's frame.
constexpr P kFrameProps[] = {P::Translation, P::Rotation, P::Angle, P::Skew, P::Scale, P::StrokeScale};
bool of_frame(P p) { return std::ranges::find(kFrameProps, p) != std::end(kFrameProps); }

/// Calls `f` with every definition that a path or a surface paints with.
template <class F>
void each_use(const S::Node& n, F&& f) {
  const auto use = [&](const S::PaintUse* u) {
    if (u) f(u->node());
  };
  if (const S::Path2D* path = n.kind_as_Path2D())
    each_drawing(*path, [&](const auto& d) { use(d.fill_paint()), use(d.stroke_paint()); });
  if (const S::Surface* s = n.kind_as_Surface(); s && s->maps())
    for (const S::SurfaceMap* m : *s->maps()) use(m->paint());
}
/// What draws or shines by itself, as a group or a definition does not.
bool draws(const S::Node& n) {
  const S::NodeKind k = n.kind_type();
  return !is_definition(k) && k != S::NodeKind::Group && k != S::NodeKind::FlexContainer && k != S::NodeKind::GridContainer &&
         k != S::NodeKind::Tracker && k != S::NodeKind::Camera && k != S::NodeKind::Copies;
}
bool flat(S::NodeKind k) { return k == S::NodeKind::Path2D || k == S::NodeKind::Text || k == S::NodeKind::Equation || k == S::NodeKind::Glyph; }

struct Tree {
  const S::Composition& comp;
  std::uint32_t count = 0;
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<S::Embedding> embedding;
  std::vector<char> in_group;  // under the view group
  std::vector<char> stands;    // in a layer that may stand in the world
  std::vector<char> leans;     // in one on a plane of its own
  std::vector<std::uint32_t> space;  // the Space it lies in or is
  std::vector<std::vector<std::uint32_t>> makers;  // the Shaders that make the numbers which its shape is worked out from

  explicit Tree(const S::Composition& c) : comp(c), count(c.nodes() ? c.nodes()->size() : 0), children(count), embedding(count), in_group(count), stands(count), leans(count), space(spaces_of(c)), makers(count) {
    for (std::uint32_t i = 0; i < count; ++i) {
      const S::Node& n = node(i);
      const std::int32_t up = n.parent();
      const bool has = up >= 0 && std::uint32_t(up) < i;
      if (has) children[std::size_t(up)].push_back(i);
      embedding[i] = n.embedding() != S::Embedding::Inherit ? n.embedding() : has ? embedding[std::size_t(up)] : S::Embedding::Screen;
      in_group[i] = has && (std::uint32_t(up) == c.view_group() || in_group[std::size_t(up)]);
      stands[i] = (has && stands[std::size_t(up)]) || (n.world() && std::ranges::any_of(*n.world(), [](const S::WorldLayer* e) { return e->stands() == S::Stands::World; }));
      leans[i] = (has && leans[std::size_t(up)]) || (n.world() && std::ranges::any_of(*n.world(), [](const S::WorldLayer* e) { return e->stands() == S::Stands::World && e->plane() != S::LayerPlane::Upright; }));
    }
    find_makers();
  }
  /// By node, from the expressions of its shape: a formula reads made numbers itself, never through another value.
  void find_makers() {
    std::vector<std::int64_t> maker(comp.column_reads() ? comp.column_reads()->size() : 0, -1);
    for (std::uint32_t r = 0; r < maker.size(); ++r) {
      const S::ColumnRead& x = *comp.column_reads()->Get(r);
      const S::SampledField* f = x.table() < count ? node(x.table()).kind_as_SampledField() : nullptr;
      const S::Column* c = f && f->columns() && x.column() < f->columns()->size() ? f->columns()->Get(x.column()) : nullptr;
      if (c && c->source() == S::ColumnSource::Made) maker[r] = c->maker();
    }
    if (std::ranges::all_of(maker, [](std::int64_t m) { return m < 0; })) return;
    const Graph graph = from_schema(comp.expr());
    const ValueRoots roots(comp);
    for (std::uint32_t i = 0; i < count; ++i)
      each_reached(graph, roots.geometry(i), [&](const ExprNode& n) {
        if (n.op == ExprOp::Field && n.index < maker.size() && maker[n.index] >= 0) makers[i].push_back(std::uint32_t(maker[n.index]));
      });
  }
  const S::Node& node(std::uint32_t i) const { return *comp.nodes()->Get(i); }
  /// The Space that a view sees, or none; of a view that passes check_views, one that names anything of it.
  std::uint32_t space_of(const S::View& v) const {
    const S::Things* sees = v.sees();
    return sees && sees->only() && sees->only()->size() ? space[sees->only()->Get(0)] : kNone;
  }
  /// `to`, for `i` and all below it.
  void under(std::uint32_t i, std::vector<char>& in, char to) const {
    std::vector<std::uint32_t> stack{i};
    while (!stack.empty()) {
      const std::uint32_t k = stack.back();
      stack.pop_back();
      in[k] = to;
      stack.insert(stack.end(), children[k].begin(), children[k].end());
    }
  }
};

std::vector<char> showing(const Tree& t, std::uint32_t footage) {
  std::vector<char> out(t.count, 0), soft(t.count, 0), wears(t.count, 0);  // wears: a shader that reads it
  for (std::uint32_t i = 0; i < t.count; ++i)
    for (const auto& from : {shaders_worn(t.comp, i), t.makers[i]})
      for (const std::uint32_t s : from) {
        const auto read = fields_of(t.comp, s);
        wears[i] = wears[i] || std::ranges::find(read, footage) != read.end();
      }
  for (bool more = true; more;) {
    more = false;
    const auto mark = [&](std::uint32_t i) {
      if (out[i]) return;
      t.under(i, out, 1), more = true;
    };
    for (std::uint32_t i = 0; i < t.count; ++i) {
      const S::Node& n = t.node(i);
      if (wears[i]) mark(i);
      each_use(n, [&](std::uint32_t d) {
        if (d >= t.count) return;
        const S::ImagePaint* image = t.node(d).kind_as_ImagePaint();
        if ((image && image->footage() == footage) || soft[d]) mark(i);
      });
      // A picture of something that shows it, and a group that is cut out by one.
      if (const S::SoftPicture* s = n.kind_as_SoftPicture(); s && !soft[i] && s->source() < t.count) {
        std::vector<char> in(t.count, 0);
        t.under(s->source(), in, 1);
        for (std::uint32_t k = 0; k < t.count && !soft[i]; ++k) soft[i] = in[k] && out[k];
        more = more || soft[i];
      }
      if (out[i] && n.part() == S::Part::Mask && n.parent() >= 0) mark(std::uint32_t(n.parent()));
    }
  }
  return out;
}

/// By node, whether view `v` may show it, but for what would show the view itself.
std::vector<char> seen_by_view(const Tree& t, const S::View& v) {
  if (v.shot()) return std::vector<char>(t.count, 0);
  const S::Things* sees = v.sees();
  const bool named = sees && sees->only();
  std::vector<char> out(t.count, named ? 0 : 1);
  if (named)
    for (const std::uint32_t i : *sees->only()) {
      t.under(i, out, 1);
      for (std::uint32_t k = i; t.space[i] == kNone && k < t.count; ++k) out[k] = out[k] && t.space[k] == kNone;  // the root holds them, and none is seen unnamed
    }
  if (!named) {
    const bool own = v.camera() != kNone && v.camera() != eye_of(t.comp).camera, grouped = t.comp.view_group() != kNone;
    for (std::uint32_t i = 0; i < t.count; ++i)
      if (t.space[i] != kNone || (flat(t.node(i).kind_type()) && t.embedding[i] == S::Embedding::Screen && !t.stands[i] && (own || (grouped && !t.in_group[i])))) out[i] = 0;
  }
  if (sees && sees->but())
    for (const std::uint32_t i : *sees->but()) t.under(i, out, 0);
  return out;
}

/// What the view of Footage `node` shows.
std::vector<char> seen_of(const Tree& t, std::uint32_t node) {
  struct Other {
    std::uint32_t node = 0;
    std::vector<char> showing, seen;
    bool holds = false;  // shows `node`'s, itself or through others
  };
  std::vector<Other> all;
  for (std::uint32_t i = 0; i < t.count; ++i)
    if (const S::View* v = view_of(t.comp, i)) all.push_back({i, showing(t, i), seen_by_view(t, *v), i == node});
  const auto sees = [&](const Other& a, const Other& b) {
    for (std::uint32_t i = 0; i < t.count; ++i)
      if (a.seen[i] && b.showing[i] && draws(t.node(i))) return true;  // the paint below a drawing shows nothing without it
    return false;
  };
  for (bool more = true; more;) {
    more = false;
    for (Other& a : all)
      for (const Other& b : all)
        if (!a.holds && b.holds && sees(a, b)) a.holds = more = true;
  }
  std::vector<char> out;
  for (const Other& a : all)
    if (a.node == node) out = a.seen;
  for (const Other& a : all)
    for (std::uint32_t i = 0; a.holds && i < t.count; ++i)
      if (a.showing[i]) out[i] = 0;
  return out;
}

/// Hides what isn't seen, and keeps every value that anything reads.
class Hiding {
 public:
  Hiding(const Tree& t, const std::vector<char>& seen, S::CompositionT& to, ir::Diagnostics& d) : t_(t), seen_(seen), to_(to), d_(d) {
    any_.assign(t.count, 0), all_.assign(t.count, 0), held_.assign(t.count, 0);
    for (std::uint32_t i = t.count; i-- > 0;) {
      const S::Node& n = t.node(i);
      const bool own = draws(n);
      any_[i] = any_[i] || (own && seen[i]), all_[i] = all_[i] || own;
      if (n.part() != S::Part::Content || n.parent() < 0) continue;  // what cuts a group out, or only a picture shows, is no reason to show it
      any_[std::size_t(n.parent())] |= any_[i], all_[std::size_t(n.parent())] |= all_[i];
    }
    // What is hidden above a node that another is ordered by hides that other.
    for (std::uint32_t i = 0; i < t.count; ++i)
      if (const auto* by = t.node(i).order_by(); by && any_[i])
        for (const S::OrderBy* o : *by)
          for (std::int32_t m = o->node() < t.count ? t.node(o->node()).parent() : -1; m >= 0; m = t.node(std::uint32_t(m)).parent()) held_[std::size_t(m)] = 1;
  }

  bool run() {
    for (std::uint32_t i = 0; i < t_.count; ++i)
      if (t_.node(i).parent() < 0) node(i);
    return ok_;
  }

 private:
  void node(std::uint32_t i) {
    const S::Node& n = t_.node(i);
    if (n.part() != S::Part::Content || is_definition(n.kind_type()) || !all_[i]) return;
    if (const S::Group* g = n.kind_as_Group(); g && g->space()) {  // hidden as it is, but for the one that is seen
      if (!any_[i]) return;
    } else if (!any_[i] && !held_[i]) return still(i, {P::Visible});
    if (draws(n) && !seen_[i]) {
      if (flat(n.kind_type())) {
        still(i, {P::FillOpacity, P::StrokeOpacity});
        if (S::Path2DT* path = to_.nodes[i]->kind.AsPath2D()) {  // nor does it ask for the view that it was painted with
          const auto off = [&](auto& drawing) {
            for (auto* use : {&drawing.fill_paint, &drawing.stroke_paint})
              if (const S::ImagePaint* image = *use && (*use)->node < t_.count ? t_.node((*use)->node).kind_as_ImagePaint() : nullptr; image && view_of(t_.comp, image->footage())) use->reset();
          };
          off(*path);
          if (S::PathSwitchT* s = path->source.AsPathSwitch())
            for (auto& other : s->alternates) off(*other);
        }
      } else {
        d_.add(ir::code("VIEW_UNSUPPORTED"), "node " + std::to_string(i) + " (" + S::EnumNameNodeKind(n.kind_type()) + "): a view leaves it out and shows something that lies below it in the scene; put the two beside each other in a group");
        ok_ = false;
      }
    }
    for (const std::uint32_t c : t_.children[i]) node(c);
  }

  /// These of node i are 0. What they were goes to a node that nothing draws, for whoever reads it.
  void still(std::uint32_t i, std::initializer_list<P> props) {
    const std::uint32_t sink = std::uint32_t(to_.nodes.size());
    auto made = std::make_unique<S::NodeT>();
    made->kind.Set(S::GroupT{});
    auto& own = to_.nodes[i]->properties;
    for (const P p : props) {
      const auto at = std::ranges::lower_bound(own, p, {}, [](const auto& q) { return q->id; });
      auto zero = std::make_unique<S::PropertyT>();
      zero->id = p;
      S::ConstantT none;
      none.values = {0};
      zero->value.Set(std::move(none));
      if (at != own.end() && (*at)->id == p) made->properties.push_back(std::exchange(*at, std::move(zero)));
      else own.insert(at, std::move(zero));
    }
    const auto is = [&](std::uint32_t n, P p) { return n == i && std::ranges::find(props, p) != props.end(); };
    for (auto& track : to_.tracks)
      if (is(track->node, track->property)) track->node = sink;
    for (auto& read : to_.reads)
      if (read->channel == S::ReadChannel::Property && is(read->node, read->property)) read->node = sink;
    to_.nodes.push_back(std::move(made));
  }

  const Tree& t_;
  const std::vector<char>& seen_;
  S::CompositionT& to_;
  ir::Diagnostics& d_;
  std::vector<char> any_, all_, held_;  // something seen, something that draws, in or below it; not to be hidden itself
  bool ok_ = true;
};

/// The two groups' frames change places, and with them what is read of either.
void trade(S::CompositionT& to, std::uint32_t a, std::uint32_t b) {
  auto &x = to.nodes[a]->properties, &y = to.nodes[b]->properties;
  std::vector<std::unique_ptr<S::PropertyT>> into_a, into_b;
  const auto part = [](auto& from, auto& kept, auto& other) {
    for (auto& p : from) (of_frame(p->id) ? other : kept).push_back(std::move(p));
  };
  part(x, into_a, into_b), part(y, into_b, into_a);
  for (auto* v : {&into_a, &into_b}) std::ranges::sort(*v, {}, [](const auto& p) { return p->id; });
  x = std::move(into_a), y = std::move(into_b);
  const auto other = [&](std::uint32_t n) { return n == a ? b : n == b ? a : n; };
  for (auto& t : to.tracks)
    if (of_frame(t->property)) t->node = other(t->node);
  for (auto& r : to.reads)
    if (r->channel == S::ReadChannel::Property && of_frame(r->property)) r->node = other(r->node);
}

/// Has the view's trackers hold what it gives them (package.fbs ViewGiven). Whoever reads one then reads that. The scene's own
/// value of it goes to a tracker that only the given expressions and its own clips read.
class Giving {
 public:
  Giving(S::CompositionT& to, std::span<const std::pair<std::uint32_t, std::vector<std::uint32_t>>> given) : to_(to) {
    for (const auto& [tracker, _] : given) {
      own_[tracker] = std::uint32_t(to.nodes.size());
      auto n = std::make_unique<S::NodeT>();
      n->kind.Set(S::TrackerT{});
      const S::NodeT& it = *to.nodes[tracker];
      n->parent = it.parent;  // and so its moments are its own
      if (it.shown_frame) n->shown_frame = std::make_unique<S::ExprRefT>(*it.shown_frame);
      if (it.own_time) n->own_time = std::make_unique<S::ExprRefT>(*it.own_time);
      n->properties = std::move(to.nodes[tracker]->properties);
      to.nodes.push_back(std::move(n));
    }
    for (const auto& [tracker, outputs] : given) {
      S::ExprRefT ref;
      ref.outputs = outputs;
      renew(ref.outputs);
      auto p = std::make_unique<S::PropertyT>();
      p->id = P::Value;
      p->value.Set(std::move(ref));
      to.nodes[tracker]->properties.clear();
      to.nodes[tracker]->properties.push_back(std::move(p));
      S::NodeT& own = *to.nodes[own_[tracker]];
      for (auto& q : own.properties) renew(q->value);
      renew(own.shown_frame), renew(own.own_time);
    }
    for (auto& t : to.tracks)
      if (const auto at = own_.find(t->node); at != own_.end()) {
        t->node = at->second;
        for (auto& c : t->clips) {
          if (auto* tween = c->content.AsTween()) renew(tween->from), renew(tween->to);
          else if (auto* e = c->content.AsExprClip()) renew(e->value);
          else if (auto* s = c->content.AsSpring()) renew(s->target);
          else if (auto* g = c->content.AsProgressClip()) renew(g->value);
          else if (auto* k = c->content.AsStepClip()) renew(k->step);
        }
      }
  }

 private:
  void renew(S::ValueUnion& v) {
    if (S::ExprRefT* e = v.AsExprRef()) renew(e->outputs);
  }
  void renew(std::unique_ptr<S::ExprRefT>& e) {
    if (e) renew(e->outputs);
  }
  void renew(std::vector<std::uint32_t>& outputs) {
    for (std::uint32_t& o : outputs) o = renewed(o);
  }
  /// The expression `i` with the scene's own values: itself, where it reads none of the trackers.
  std::uint32_t renewed(std::uint32_t i) {
    std::vector<std::uint32_t> stack{i};
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      if (now_.contains(x)) {
        stack.pop_back();
        continue;
      }
      const S::ExprNodeT& n = *to_.expr->nodes[x];
      const std::size_t before = stack.size();
      const auto need = [&](std::uint32_t o) {
        if (o != kNone && !now_.contains(o)) stack.push_back(o);
      };
      need(n.a), need(n.b), need(n.c);
      for (const std::uint32_t o : n.args) need(o);
      if (stack.size() != before) continue;  // its operands first
      stack.pop_back();
      auto made = std::make_unique<S::ExprNodeT>(n);
      bool other = false;
      const auto put = [&](std::uint32_t& o) {
        if (o != kNone) other = other || now_.at(o) != o, o = now_.at(o);
      };
      put(made->a), put(made->b), put(made->c);
      for (std::uint32_t& o : made->args) put(o);
      if (n.op == S::ExprOp::Read && to_.reads[n.index]->channel == S::ReadChannel::Property)
        if (const auto at = own_.find(to_.reads[n.index]->node); at != own_.end()) {
          auto read = std::make_unique<S::ReadT>(*to_.reads[n.index]);
          read->node = at->second;
          made->index = std::uint32_t(to_.reads.size()), other = true;
          to_.reads.push_back(std::move(read));
        }
      now_[x] = other ? std::uint32_t(to_.expr->nodes.size()) : x;
      if (other) to_.expr->nodes.push_back(std::move(made));
    }
    return now_.at(i);
  }

  S::CompositionT& to_;
  std::map<std::uint32_t, std::uint32_t> own_, now_;  // by tracker, the node of its own value; by expression, what it is with those
};

/// Whether what these expressions give goes by the time or by anything of the scene.
bool told_by_the_scene(const S::Composition& comp, const flatbuffers::Vector<std::uint32_t>& outputs) {
  const auto& nodes = *comp.expr()->nodes();
  std::vector<char> seen(nodes.size(), 0);
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  while (!stack.empty()) {
    const std::uint32_t i = stack.back();
    stack.pop_back();
    if (i >= nodes.size() || std::exchange(seen[i], 1)) continue;
    const S::ExprNode& n = *nodes[i];
    if (n.op() == S::ExprOp::Time || n.op() == S::ExprOp::Read || n.op() == S::ExprOp::Column || n.op() == S::ExprOp::Field) return true;
    stack.insert(stack.end(), {n.a(), n.b(), n.c()});
    if (n.args()) stack.insert(stack.end(), n.args()->begin(), n.args()->end());
  }
  return false;
}

/// Whether each view that gives trackers another value can be worked out with it. `t`'s package, whose views and expressions are
/// valid otherwise.
bool check_given(const S::ScenePackage& pkg, const Tree& t, ir::Diagnostics& d, const auto& fail) {
  std::vector<std::uint32_t> views;
  for (std::uint32_t i = 0; i < t.count; ++i)
    if (const S::View* v = view_of(t.comp, i); v && v->given()) views.push_back(i);
  if (views.empty()) return true;
  const std::optional<NodeReach> reach = NodeReach::of(pkg, d);
  if (!reach) return false;
  const Graph graph = from_schema(t.comp.expr());
  const ValueRoots roots(t.comp);
  const auto name = [&](std::uint32_t i) { return "node " + std::to_string(i) + " (" + S::EnumNameNodeKind(t.node(i).kind_type()) + ")"; };
  bool ok = true;
  const auto refuse = [&](std::uint32_t at, const std::string& why) { fail(at, why), ok = false; };
  for (const std::uint32_t at : views) {
    const auto& given = *view_of(t.comp, at)->given();
    const auto is_given = [&](std::uint32_t n) { return std::ranges::any_of(given, [&](const S::ViewGiven* g) { return g->tracker() == n; }); };
    // A given value is told by the scene's own, which of all that follows a given tracker only the trackers keep. Theirs count
    // where one is read.
    const auto follows = [&](std::uint32_t read) {
      std::vector<char> met(t.comp.reads()->size(), 0);
      std::vector<std::uint32_t> stack{read};
      while (!stack.empty()) {
        const std::uint32_t r = stack.back();
        stack.pop_back();
        if (std::exchange(met[r], 1)) continue;
        for (const ReadSource& from : read_sources(t.comp, ReadAt::of(*t.comp.reads()->Get(r)))) {
          if (from.property == P::Value && is_given(from.node)) return true;
          const auto more = reads_of(graph, from.property ? roots.property(from.node, *from.property) : roots.geometry(from.node));
          stack.insert(stack.end(), more.begin(), more.end());
        }
      }
      return false;
    };
    for (const S::ViewGiven* g : given) {
      std::vector<std::uint32_t> own;  // the given trackers whose own values are read
      std::vector<std::uint32_t> left = reads_of(graph, std::vector<std::uint32_t>(g->value()->outputs()->begin(), g->value()->outputs()->end()));
      while (!left.empty()) {
        const std::uint32_t r = left.back();
        left.pop_back();
        const S::Read& read = *t.comp.reads()->Get(r);
        if (read.channel() == S::ReadChannel::Property && is_given(read.node())) {
          if (std::ranges::find(own, read.node()) != own.end()) continue;
          own.push_back(read.node());
          const auto more = reads_of(graph, roots.property(read.node(), P::Value));
          left.insert(left.end(), more.begin(), more.end());
        } else if (follows(r)) {
          refuse(at, "its view gives " + name(g->tracker()) + " a value that is told by " + name(read.node()) + ", which follows a tracker that the view gives another value too: tell it by the trackers themselves");
          break;
        }
      }
    }
    // What `avoid` places stands where the scene's own values had it chosen: so nothing that is seen may go by such a place that
    // would be chosen by the tracker, itself or by way of another such place.
    std::vector<std::uint32_t> moved, placed;
    for (const S::ViewGiven* g : given) moved.push_back(g->tracker());
    for (bool more = true; more;) {
      more = false;
      const std::vector<char> follow = reach->reaching(moved);
      for (std::uint32_t i = 0; i < t.count; ++i) {
        const S::Avoid* a = t.node(i).avoid();
        if (!a || std::ranges::find(placed, i) != placed.end()) continue;
        std::vector<char> by(t.count, 0);
        t.under(i, by, 1);
        if (a->obstacles())
          for (const std::uint32_t o : *a->obstacles())
            if (o < t.count) t.under(o, by, 1);
        for (std::uint32_t k = 0; k < t.count; ++k)
          if (by[k] && follow[k]) {
            placed.push_back(i), moved.push_back(i), more = true;
            break;
          }
      }
    }
    if (placed.empty()) continue;
    const std::vector<char> goes = reach->reaching(placed);
    std::vector<char> seen = seen_of(t, at);  // and by the views that it sees, which have the values that it gives
    std::vector<std::uint32_t> inner = views_shown(t.comp, at);
    for (std::size_t n = 0; n < inner.size(); ++n) {
      const std::vector<char> there = seen_of(t, inner[n]);
      for (std::uint32_t i = 0; i < t.count; ++i) seen[i] |= there[i];
      for (const std::uint32_t more : views_shown(t.comp, inner[n]))
        if (std::ranges::find(inner, more) == inner.end()) inner.push_back(more);
    }
    for (std::uint32_t i = 0; i < t.count; ++i)
      if (seen[i] && goes[i] && draws(t.node(i))) {
        refuse(at, "its view gives a tracker another value, and sees " + name(i) + ", whose place goes by " + name(placed.front()) + ": that one is placed clear of other things once, by the scene's own value. Leave it out of the view, or place it by hand");
        break;
      }
  }
  return ok;
}

/// The Spaces (package.fbs Space): each a group of its own at the root, hidden and nothing else.
bool check_spaces(const Tree& t, ir::Diagnostics& d) {
  bool ok = true;
  const auto fail = [&](std::uint32_t i, const std::string& why) {
    const S::Node& n = t.node(i);
    ir::Diagnostic& x = d.add(ir::code("SPACE_INVALID"), "node " + std::to_string(i) + " (" + S::EnumNameNodeKind(n.kind_type()) + "): " + why);
    x.node_id = n.id();
    if (const S::Provenance* from = n.provenance()) {
      if (from->file()) x.file = from->file()->str();
      x.line = from->line();
    }
    ok = false;
  };
  std::vector<char> tracked(t.count, 0);
  if (const auto* tracks = t.comp.tracks())
    for (const S::Track* x : *tracks)
      if (x->node() < t.count) tracked[x->node()] = 1;
  for (std::uint32_t i = 0; i < t.count; ++i) {
    if (t.space[i] == kNone) continue;
    const S::Node& n = t.node(i);
    if (n.world()) fail(i, "it lies in a Space and stands at a distance before the camera, which is told by the scene's own; give it its place in the Space");
    if (n.kind_as_FrameFinish() || i == t.comp.view_group() || i == t.comp.camera()) fail(i, "it lies in a Space, and belongs to the scene's own picture");
    const S::Group* g = n.kind_as_Group();
    if (!g || !g->space()) continue;
    if (t.space[i] != i) {
      fail(i, "it is a Space in another, node " + std::to_string(t.space[i]));
      continue;
    }
    if (n.parent() >= 0 && (t.node(std::uint32_t(n.parent())).parent() >= 0 || !t.node(std::uint32_t(n.parent())).kind_as_Group() || std::uint32_t(n.parent()) == t.comp.view_group()))
      fail(i, "it is a Space under node " + std::to_string(n.parent()) + ", and stands at the root of the scene");
    const auto* own = n.properties();
    const S::Constant* zero = own && own->size() == 1 && own->Get(0)->id() == P::Visible ? own->Get(0)->value_as_Constant() : nullptr;
    if (!zero || !zero->values() || zero->values()->size() != 1 || zero->values()->Get(0) != 0 || tracked[i])
      fail(i, "it is a Space, which states that it is hidden (Visible, a constant 0) and nothing else");
    if (n.layout_item() || n.avoid() || n.blend() != S::BlendMode::Normal || n.part() != S::Part::Content || n.isolate() || n.order_by() || n.shown_frame() || n.own_time())
      fail(i, "it is a Space, which is hidden and has nothing of its own: no layout, blend, order or time");
  }
  return ok;
}

}  // namespace

const S::View* view_of(const S::Composition& comp, std::uint32_t node) {
  const S::Footage* f = comp.nodes() && node < comp.nodes()->size() ? comp.nodes()->Get(node)->kind_as_Footage() : nullptr;
  return f ? f->view() : nullptr;
}

std::optional<ir::Container> shot_in(std::span<const std::uint8_t> resource, bool known, const S::View& view, ir::Diagnostics& d) {
  const auto refuse = [&](const std::string& why) {
    d.add(ir::code("VIEW_INVALID"), "a view's other scene, resource " + std::to_string(view.shot()->index()) + ": " + why);
    return std::nullopt;
  };
  auto out = ir::parse_container(resource, known ? ir::Verify::Structure : ir::Verify::Full, d);
  if (!out) return std::nullopt;
  if (known) out->verified = ir::Verify::Full;
  const S::Vec2* frame = out->package()->composition() ? out->package()->composition()->frame_size() : nullptr;
  if (!out->built() || !frame) return refuse("it is not built");
  if (!view.size() || view.size()->x() != frame->x() || view.size()->y() != frame->y()) return refuse("its frame is not the size that the view states");
  return out;
}

std::optional<ir::Container> shot_of(const ir::Container& package, const S::View& view, ir::Diagnostics& d) {
  if (!view.shot() || view.shot()->index() >= package.resources.size()) return std::nullopt;
  return shot_in(package.resource(view.shot()->index()), package.verified == ir::Verify::Full, view, d);
}

void each_shot(const ir::Container& package, const std::function<void(const ir::Container&)>& f) {
  std::vector<std::uint32_t> met;
  const S::Composition* comp = package.package()->composition();
  for (std::uint32_t i = 0; comp && comp->nodes() && i < comp->nodes()->size(); ++i) {
    const S::View* v = view_of(*comp, i);
    if (!v || !v->shot() || std::ranges::find(met, v->shot()->index()) != met.end()) continue;
    met.push_back(v->shot()->index());
    ir::Diagnostics unsaid;
    if (const auto shot = shot_of(package, *v, unsaid)) f(*shot), each_shot(*shot, f);
  }
}

std::array<double, 2> view_size(const S::Composition& comp, const S::View& view) {
  const S::Vec2* s = view.size() ? view.size() : comp.frame_size();
  return s ? std::array<double, 2>{s->x(), s->y()} : std::array<double, 2>{};
}

std::vector<std::uint32_t> views_shown(const S::Composition& comp, std::optional<std::uint32_t> of) {
  std::vector<std::uint32_t> out;
  const std::uint32_t count = comp.nodes() ? comp.nodes()->size() : 0;
  for (std::uint32_t i = 0; i < count; ++i)
    if (view_of(comp, i)) out.push_back(i);
  if (out.empty()) return out;
  const Tree t(comp);
  std::vector<char> seen = of ? seen_of(t, *of) : std::vector<char>(count, 1);
  for (std::uint32_t i = 0; !of && i < count; ++i) seen[i] = t.space[i] == kNone;
  std::vector<std::uint32_t> over;  // what is read by what is done to the whole picture, which no view has
  for (std::uint32_t e = 0; !of && comp.effects() && e < comp.effects()->size(); ++e)
    for (const std::uint32_t f : fields_of(comp, comp.effects()->Get(e))) over.push_back(f);
  std::erase_if(out, [&](std::uint32_t v) {
    if (std::ranges::find(over, v) != over.end()) return false;
    const std::vector<char> by = showing(t, v);
    for (std::uint32_t i = 0; i < count; ++i)
      if (seen[i] && by[i] && draws(t.node(i))) return false;  // as seen_of's: by its paint alone two would show each other for ever
    return true;
  });
  return out;
}

bool check_views(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  if (!comp || !comp->nodes()) return true;
  bool ok = true, any = false;
  std::uint32_t at = 0;
  const auto fail = [&](const ir::DiagnosticCode& code, const std::string& why) {
    const S::Node& n = *comp->nodes()->Get(at);
    ir::Diagnostic& x = d.add(code, "node " + std::to_string(at) + " (" + S::EnumNameNodeKind(n.kind_type()) + "): " + why);
    x.node_id = n.id();
    if (const S::Provenance* from = n.provenance()) {
      if (from->file()) x.file = from->file()->str();
      x.line = from->line();
    }
    ok = false;
  };
  const std::uint32_t count = comp->nodes()->size();
  if (comp->laid_for()) d.add(ir::code("VIEW_INVALID"), "Composition.laid_for: only the engine writes it, for the scene of a view"), ok = false;
  if (comp->camera() != kNone && (comp->camera() >= count || !comp->nodes()->Get(comp->camera())->kind_as_Camera()))
    d.add(ir::code("PACKAGE_INVALID"), "Composition.camera: node " + std::to_string(comp->camera()) + " is no Camera"), ok = false;
  for (at = 0; at < count; ++at) any = any || view_of(*comp, at);
  if (const auto* reads = comp->reads())
    for (const S::Read* r : *reads)
      if (r->channel() == S::ReadChannel::Seen && r->frame() != kNone && !view_of(*comp, r->frame()))
        d.add(ir::code("VIEW_INVALID"), "Composition.reads: where a thing is seen is read through node " + std::to_string(r->frame()) + ", which is no view"), ok = false;
  const Tree t(*comp);
  ok = check_spaces(t, d) && ok;
  if (!any || !ok) return ok;
  std::vector<char> image(count, 0);  // by definition: it shows a view
  for (at = 0; at < count; ++at) {
    if (const S::ImagePaint* i = t.node(at).kind_as_ImagePaint()) {
      image[at] = view_of(*comp, i->footage()) != nullptr;
      if (image[at] && i->tinted()) fail(ir::code("VIEW_UNSUPPORTED"), "it tints a view, whose picture is opaque");
    }
    const S::View* v = view_of(*comp, at);
    if (!v) continue;
    if (v->shot()) {
      const auto* own = t.node(at).properties();
      if (v->sees() || v->camera() != kNone || v->frame() != kNone || v->given()) fail(ir::code("VIEW_INVALID"), "it is a view of another scene, which it shows whole, and says something of what it sees or through what");
      if (!v->size()) fail(ir::code("VIEW_INVALID"), "it is a view of another scene and doesn't state that one's frame, `size`");
      if (!own || std::ranges::none_of(*own, [](const S::Property* p) { return p->id() == P::SampleTime; })) fail(ir::code("VIEW_INVALID"), "it is a view of another scene and doesn't state which second of it, SampleTime");
      if (v->shot()->index() >= (pkg.resources() ? pkg.resources()->size() : 0)) fail(ir::code("VIEW_INVALID"), "it is a view of another scene, in a resource that does not exist");
    }
    if (v->light()) fail(ir::code("VIEW_UNSUPPORTED"), "its view is to light what stands before it; one that shows its picture alone is drawn so far");
    if (const auto* given = v->given()) {
      const std::uint32_t exprs = comp->expr() && comp->expr()->nodes() ? comp->expr()->nodes()->size() : 0;
      std::vector<std::uint32_t> named;
      bool moves = false;
      for (const S::ViewGiven* g : *given) {
        const auto* values = g->value() ? g->value()->outputs() : nullptr;
        if (g->tracker() >= count || !t.node(g->tracker()).kind_as_Tracker()) fail(ir::code("VIEW_INVALID"), "its view gives node " + std::to_string(g->tracker()) + " a value, which is no Tracker");
        else if (std::ranges::find(named, g->tracker()) != named.end()) fail(ir::code("VIEW_INVALID"), "its view gives node " + std::to_string(g->tracker()) + " two values");
        else if (!values || values->size() != 2 || std::ranges::any_of(*values, [&](std::uint32_t o) { return o >= exprs; }))
          fail(ir::code("VIEW_INVALID"), "its view gives node " + std::to_string(g->tracker()) + " a value that is not two expressions, as a Tracker's is");
        else moves = moves || told_by_the_scene(*comp, *values);
        named.push_back(g->tracker());
      }
      if (const auto* own = t.node(at).properties(); moves && own && std::ranges::any_of(*own, [](const S::Property* p) { return p->id() == P::SampleTime; }))
        fail(ir::code("VIEW_UNSUPPORTED"), "its view shows another moment of the scene and gives a tracker a value that follows something: it is told by numbers so far, or at the scene's own moment");
    }
    if (const S::Things* sees = v->sees()) {
      for (const auto* list : {sees->only(), sees->but()}) {
        if (list && list->size() == 0) fail(ir::code("VIEW_INVALID"), "its view has an empty list of what it sees, or leaves out");
        for (std::uint32_t k = 0; list && k < list->size(); ++k)
          if (list->Get(k) >= count) fail(ir::code("VIEW_INVALID"), "its view names node " + std::to_string(list->Get(k)) + ", which does not exist");
      }
    }
    if (!ok) continue;
    const std::uint32_t room = t.space_of(*v);
    if (const S::Things* sees = v->sees(); sees && sees->only())
      for (const std::uint32_t k : *sees->only())
        if (t.space[k] != room) {
          fail(ir::code("VIEW_INVALID"), "its view is to see node " + std::to_string(sees->only()->Get(0)) + " and node " + std::to_string(k) + ", which do not stand in one Space");
          break;
        }
    if (v->camera() != kNone && (v->camera() >= count || !t.node(v->camera()).kind_as_Camera())) fail(ir::code("VIEW_INVALID"), "its view's camera, node " + std::to_string(v->camera()) + ", is no Camera");
    if (const std::uint32_t f = v->frame(); f != kNone) {
      const std::uint32_t beside_it = room != kNone ? room : comp->view_group();
      const std::int32_t beside = beside_it < count ? t.node(beside_it).parent() : -1;
      if (f >= count || f == comp->view_group() || !t.node(f).kind_as_Group() || (t.node(f).parent() >= 0 && t.node(f).parent() != beside) || !t.children[f].empty() || t.node(f).layout_item() || t.node(f).avoid() || t.node(f).world() ||
          t.node(f).order_by() || t.node(f).part() != S::Part::Content)
        fail(ir::code("VIEW_INVALID"), "its view's frame, node " + std::to_string(f) + ", is not a group beside the scene's view group, or beside the Space that it sees, with nothing in it");
      else if (room != kNone) {
        for (std::uint32_t k = room; k < count; ++k)
          if (t.space[k] == room && draws(t.node(k)) && (!flat(t.node(k).kind_type()) || t.embedding[k] != S::Embedding::Screen)) {
            fail(ir::code("VIEW_UNSUPPORTED"), "its view has a frame of its own, which moves flat drawings, and sees node " + std::to_string(k) + " (" + S::EnumNameNodeKind(t.node(k).kind_type()) + ") in 3D; move the view's camera");
            break;
          }
      } else if (comp->view_group() == kNone)
        fail(ir::code("VIEW_INVALID"), "its view has a frame of its own and the scene has no group that its drawings lie in as their camera moves (Composition.view_group), so there is nothing that it could show elsewhere");
      if (const auto* reads = comp->reads())
        for (const S::Read* r : *reads)
          if (r->node() == f && r->channel() != S::ReadChannel::Property) {
            fail(ir::code("VIEW_INVALID"), "something reads where its view's frame, node " + std::to_string(f) + ", stands, other than by a property of it");
            break;
          }
    }
    if (const auto [w, h] = view_size(*comp, *v); !(w > 0 && h > 0 && std::isfinite(w) && std::isfinite(h))) fail(ir::code("VIEW_INVALID"), "its view's size is not above 0");
  }
  if (!ok) return false;
  // Where one is shown: upright drawings of the frame's own so far.
  for (at = 0; at < count; ++at) {
    const S::Node& n = t.node(at);
    bool shows = false;
    each_use(n, [&](std::uint32_t d) { shows = shows || (d < count && image[d]); });
    if (const S::Surface* s = n.kind_as_Surface(); shows && s) {
      using M = S::SurfaceMapKind;
      for (const S::SurfaceMap* m : *s->maps()) {
        if (!image[m->paint()->node()]) continue;
        if (m->kind() == M::Normal || m->kind() == M::CoatNormal || m->kind() == M::Anisotropy)
          fail(ir::code("VIEW_UNSUPPORTED"), std::string("a view is its ") + S::EnumNameSurfaceMapKind(m->kind()) + " image, which holds directions; a view shows colours, or a number at each place");
        else if (m->kind() == M::Cut || m->alpha())
          fail(ir::code("VIEW_UNSUPPORTED"), "a view cuts holes into it or says how opaque it is, and a view's picture is opaque all over");
      }
    } else if (shows && (!flat(n.kind_type()) || t.embedding[at] != S::Embedding::Screen)) fail(ir::code("VIEW_UNSUPPORTED"), "it shows a view and is a flat drawing in 3D; one on the screen or on a surface is drawn so far");
    else if (shows && t.leans[at]) fail(ir::code("VIEW_UNSUPPORTED"), "it shows a view in a layer on a plane of its own (WorldLayer.plane), where drawings of one colour are drawn so far; an upright layer shows it, and so does a surface in 3D");
    if (const S::SoftPicture* s = n.kind_as_SoftPicture(); s && s->source() < count) {
      std::vector<char> in(count, 0);
      t.under(s->source(), in, 1);
      for (std::uint32_t k = 0; k < count; ++k) {
        bool of = false;
        if (in[k]) each_use(t.node(k), [&](std::uint32_t d) { of = of || (d < count && image[d]); });
        if (!of) continue;
        fail(ir::code("VIEW_UNSUPPORTED"), "it is a blurred picture of node " + std::to_string(k) + ", which shows a view");
        break;
      }
    }
  }
  return ok && check_given(pkg, t, d, [&](std::uint32_t i, const std::string& why) { at = i, fail(ir::code("VIEW_UNSUPPORTED"), why); });
}

static std::vector<std::uint8_t> packed(const S::ScenePackageT& made) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::ScenePackage::Pack(fbb, &made), S::ScenePackageIdentifier());
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

static bool gives(const S::Composition& comp, std::uint32_t view) {
  const auto* given = view_of(comp, view)->given();
  return given && given->size();
}

namespace {
// What the light that surfaces send on is found for: the room, and the camera that sees it, kNone for the scene's own.
struct LitBy {
  std::uint32_t room = kNone, camera = kNone;
  LitBy(const Tree& t, std::uint32_t view) : room(t.space_of(*view_of(t.comp, view))), camera(view_of(t.comp, view)->camera()) {
    if (camera == eye_of(t.comp).camera) camera = kNone;
  }
  bool operator==(const LitBy&) const = default;
  bool scenes_own() const { return room == kNone && camera == kNone; }
};
}  // namespace

std::vector<std::uint8_t> given_scene(const S::ScenePackage& pkg, std::uint32_t node) {
  const std::unique_ptr<S::ScenePackageT> made(pkg.UnPack());
  std::vector<std::pair<std::uint32_t, std::vector<std::uint32_t>>> given;
  for (const S::ViewGiven* g : *view_of(*pkg.composition(), node)->given()) given.emplace_back(g->tracker(), std::vector<std::uint32_t>(g->value()->outputs()->begin(), g->value()->outputs()->end()));
  Giving(*made->composition, given);
  made->composition->nodes[node]->kind.AsFootage()->view->given.clear();
  // What was worked out for the scene's own values the build has worked out for these too.
  if (made->baked) {
    // How it goes and what surfaces send on by the values it gives stays its own, and is the scene's where it sees that as the scene's camera does. A
    // view that is shown in it keeps what was found for that one alone.
    const bool same = LitBy(Tree(*pkg.composition()), node).scenes_own();
    for (auto& own : made->baked->given)
      if (own->view == node) {
        made->baked->tracks = std::move(own->tracks), made->baked->outlines = std::move(own->outlines), made->baked->trails = std::move(own->trails), made->baked->color_ranges = std::move(own->color_ranges);
        if (same) made->baked->jumps = own->jumps, made->baked->sent_light = own->sent_light ? std::make_unique<S::SentLightT>(*own->sent_light) : nullptr;
      }
  }
  return packed(*made);
}

std::vector<std::uint32_t> views_lit_apart(const S::Composition& comp) {
  std::vector<std::uint32_t> out;
  std::vector<LitBy> had;
  const Tree t(comp);
  for (std::uint32_t i = 0; i < t.count; ++i)
    if (const S::View* v = view_of(comp, i); v && !v->shot() && !gives(comp, i))
      if (const LitBy by(t, i); !by.scenes_own() && std::ranges::find(had, by) == had.end()) out.push_back(i), had.push_back(by);
  return out;
}

std::optional<std::vector<std::uint8_t>> whole_view_scene(const S::ScenePackage& pkg, std::uint32_t node, ir::Diagnostics& d) {
  const Tree t(*pkg.composition());
  const std::uint32_t room = t.space_of(*view_of(t.comp, node));
  const std::unique_ptr<S::ScenePackageT> made(pkg.UnPack());
  auto& sees = made->composition->nodes[node]->kind.AsFootage()->view->sees;
  sees = nullptr;
  if (room != kNone) sees = std::make_unique<S::ThingsT>(), sees->only.push_back(room);
  const std::vector<std::uint8_t> whole = packed(*made);
  return view_scene(*S::GetScenePackage(whole.data()), node, d);
}

std::optional<std::vector<std::uint8_t>> view_scene(const S::ScenePackage& pkg, std::uint32_t node, ir::Diagnostics& d) {
  const S::Composition& comp = *pkg.composition();
  const S::View& v = *view_of(comp, node);
  if (gives(comp, node)) {
    const std::vector<std::uint8_t> there = given_scene(pkg, node);
    return view_scene(*S::GetScenePackage(there.data()), node, d);
  }
  const Tree t(comp);
  const std::vector<char> seen = seen_of(t, node);
  const std::unique_ptr<S::ScenePackageT> made(pkg.UnPack());
  S::CompositionT& to = *made->composition;

  const std::uint32_t camera = eye_of(comp).camera, room = t.space_of(v), group = room != kNone ? v.frame() != kNone ? room : kNone : comp.view_group();
  const bool own = v.camera() != kNone && v.camera() != camera;
  std::uint32_t frame = v.frame();
  if (!Hiding(t, seen, to, d).run()) return std::nullopt;
  if (own && frame == kNone && group != kNone) {
    frame = std::uint32_t(to.nodes.size());
    to.nodes.push_back(std::make_unique<S::NodeT>());
    to.nodes.back()->kind.Set(S::GroupT{});
    to.nodes.back()->parent = to.nodes[group]->parent;
  }
  if (made->baked) {  // how it goes and what surfaces send on, by the values that it gave itself, else by where it is seen from
    auto& given = made->baked->given;
    auto its = std::ranges::find(given, node, [](const auto& of) { return of->view; });
    if (const LitBy by(t, node); its == given.end() && !by.scenes_own())
      its = std::ranges::find_if(given, [&](const auto& of) { return !gives(comp, of->view) && LitBy(t, of->view) == by; });
    if (its != given.end()) made->baked->sent_light = std::move((*its)->sent_light), made->baked->jumps = std::move((*its)->jumps);
    else if (room != kNone) made->baked->sent_light = nullptr, made->baked->jumps.clear();
  }
  if (room != kNone) {  // it is an ordinary group there, with its background, whatever is seen in it
    to.nodes[room]->properties.clear();
    auto& space = to.nodes[room]->kind.AsGroup()->space;
    if (space->background) to.background = std::make_unique<S::Vec3>(*space->background), to.background_of = kNone;
    space = nullptr;
    to.view_group = group;
    for (auto& r : to.reads)  // of what the frame moves: where the Space has it, which is where the scene has it
      if (group != kNone && r->frame == kNone && r->node < t.count && t.space[r->node] == room &&
          (r->channel == S::ReadChannel::World || r->channel == S::ReadChannel::AnchorBox || r->channel == S::ReadChannel::PointsBox))
        r->frame = room;
  }
  to.laid_for = std::make_unique<S::EyeT>();  // always: by it such a scene is known (check_finish)
  to.laid_for->camera = camera, to.laid_for->group = group, to.laid_for->height = comp.frame_size() ? comp.frame_size()->y() : 0;
  if (own) to.camera = v.camera();
  if (frame != kNone) trade(to, group, frame), to.laid_for->group = frame;
  const auto [w, h] = view_size(comp, v);
  to.frame_size = std::make_unique<S::Vec2>(w, h);
  to.effects.clear();
  for (std::uint32_t i = 0; i < t.count; ++i)  // a scene has one sky's picture: that which is seen
    if (S::LightT* l = to.nodes[i]->kind.AsLight(); l && !seen[i]) l->picture = nullptr, l->caps.clear(), l->unseen = false;
  to.finish = kNone;  // the node stays, with its values, which something may read
  return packed(*made);
}

static std::vector<char> bright_of(const Tree& t) {
  const S::Composition& comp = t.comp;
  const std::uint32_t count = t.count;
  std::vector<char> bright(count, 0);
  if (may_shine(comp)) {
    for (std::uint32_t i = 0; i < count; ++i)
      if (shines(t.node(i))) t.under(i, bright, 1);
    if (const auto* tracks = comp.tracks())
      for (const S::Track* x : *tracks)
        if (x->property() == P::Brightness && x->node() < count) t.under(x->node(), bright, 1);
  }
  std::vector<S::RadiometricDomain> domain(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = t.node(i);
    domain[i] = n.domain() != S::RadiometricDomain::Inherit || n.parent() < 0 ? n.domain() : domain[std::size_t(n.parent())];
    const bool solid = n.kind_as_Surface() || n.kind_as_Density() || n.kind_as_Lines();
    bright[i] = (bright[i] || t.stands[i] || domain[i] == S::RadiometricDomain::SceneReferred || (solid && domain[i] == S::RadiometricDomain::Inherit)) && draws(n);
  }
  return bright;
}

bool past_white(const S::ScenePackage& pkg) {
  if (!pkg.composition() || !pkg.composition()->nodes()) return false;
  const Tree t(*pkg.composition());
  const std::vector<char> bright = bright_of(t);
  for (std::uint32_t i = 0; i < t.count; ++i)
    if (bright[i] && t.space[i] == kNone) return true;
  return false;
}

std::vector<std::uint32_t> views_past_white(const S::ScenePackage& pkg) {
  std::vector<std::uint32_t> out;
  const S::Composition& comp = *pkg.composition();
  const std::uint32_t count = comp.nodes() ? comp.nodes()->size() : 0;
  for (std::uint32_t i = 0; i < count; ++i)
    if (view_of(comp, i)) out.push_back(i);
  if (out.empty()) return out;
  const Tree t(comp);
  const std::vector<char> bright = bright_of(t);
  std::erase_if(out, [&](std::uint32_t v) {
    const std::vector<char> seen = seen_of(t, v);
    for (std::uint32_t i = 0; i < count; ++i)
      if (seen[i] && bright[i]) return false;
    return true;
  });
  return out;
}

}  // namespace palladion::eval
