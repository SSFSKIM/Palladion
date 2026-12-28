#include "rigs.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <set>
#include <string_view>
#include <unordered_map>

#include "palladion/eval/reads.h"

namespace palladion::eval {
namespace S = palladion::schema;
namespace {

template <class T>
std::size_t size_of(const flatbuffers::Vector<T>* v) {
  return v ? v->size() : 0;
}
template <class T, class U>
void take(const flatbuffers::Vector<T>* v, std::vector<U>& out) {
  if (v) out.assign(v->begin(), v->end());
}
template <class V>
bool finite(const V* v) {
  return !v || std::ranges::all_of(*v, [](auto x) { return std::isfinite(x); });
}

template <class T>
const T* verified(std::span<const std::uint8_t> bytes) {
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  return v.VerifyBuffer<T>(nullptr) ? flatbuffers::GetRoot<T>(bytes.data()) : nullptr;
}

std::string named(const S::Composition& comp, std::uint32_t i) {
  const S::Node& n = *comp.nodes()->Get(i);
  return (n.type_name() ? n.type_name()->str() : "node") + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(i) + ")";
}

}  // namespace

RigProgram read_rig(const S::RigProgram& from, std::string& problem) {
  RigProgram p;
  take(from.numbers(), p.numbers), take(from.args(), p.args);
  p.inputs = std::uint32_t(size_of(from.inputs()));
  p.steps.reserve(size_of(from.steps()));
  for (std::uint32_t k = 0; k < size_of(from.steps()); ++k) {
    const S::RigStep& s = *from.steps()->Get(k);
    p.steps.push_back({s.op(), s.how(), s.count()});
  }
  for (std::uint32_t k = 0; k < size_of(from.curves()); ++k) {
    const S::RigCurve& c = *from.curves()->Get(k);
    RigCurve& to = p.curves.emplace_back();
    take(c.x(), to.x), take(c.y(), to.y), take(c.cubics(), to.cubics);
    for (std::uint32_t i = 0; i < size_of(c.ways()); ++i) {
      if (c.ways()->Get(i) > 2) problem = "has a curve that goes in no way there is";
      to.ways.push_back(RigCurve::Way(c.ways()->Get(i)));
    }
    to.before = c.before(), to.after = c.after();
    if (!finite(c.x()) || !finite(c.y()) || !finite(c.cubics()) || !std::isfinite(to.before) || !std::isfinite(to.after)) problem = "has a curve with a number that is not finite";
  }
  if (!finite(from.numbers())) problem = "has a number that is not finite";
  if (problem.empty())
    if (const std::string why = lay_out(p); !why.empty()) problem = "does not run: " + why;
  return p;
}

std::string rig_program_problem(std::span<const std::uint8_t> bytes) {
  const auto* from = verified<S::RigProgram>(bytes);
  if (!from) return "is not a RigProgram buffer";
  std::string problem;
  const RigProgram p = read_rig(*from, problem);
  if (!problem.empty()) return problem;
  std::set<std::string_view> names;
  for (std::uint32_t k = 0; k < size_of(from->inputs()); ++k)
    if (!names.insert(from->inputs()->Get(k)->string_view()).second) return "has two inputs of one name";
  const auto there = [&](const flatbuffers::Vector<std::uint32_t>* v, std::uint32_t wide) {
    return !v || std::ranges::all_of(*v, [&](std::uint32_t at) { return std::uint64_t(at) + wide <= p.size; });
  };
  if (!there(from->outputs(), 1)) return "gives a number that there is not";
  for (std::uint32_t k = 0; k < size_of(from->parts()); ++k)
    if (!there(from->parts()->Get(k)->joints(), 12) || !there(from->parts()->Get(k)->numbers(), 1)) return "gives a skin what there is not";
  return {};
}

namespace {
/// `begins` counts into a list of `n`, one more than there are of `of`.
bool runs(const flatbuffers::Vector<std::uint32_t>* begins, std::size_t of, std::size_t n) {
  return size_of(begins) == of + 1 && begins->Get(0) == 0 && std::ranges::is_sorted(*begins) && begins->Get(std::uint32_t(of)) == n;
}
bool below(const flatbuffers::Vector<std::uint32_t>* v, std::size_t n) {
  return !v || std::ranges::all_of(*v, [&](std::uint32_t k) { return k < n; });
}
bool faces(const flatbuffers::Vector<std::uint32_t>* sizes, const flatbuffers::Vector<std::uint32_t>* corners, std::size_t points) {
  std::uint64_t n = 0;
  for (std::uint32_t k = 0; k < size_of(sizes); ++k) {
    if (sizes->Get(k) < 3) return false;
    n += sizes->Get(k);
  }
  return n && n == size_of(corners) && below(corners, points);
}
}  // namespace

std::string skin_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* skin = verified<S::SkinData>(bytes);
  if (!skin) return "is not a SkinData buffer";
  std::size_t points = size_of(skin->rest()) / 3;
  if (!points || size_of(skin->rest()) % 3 || !finite(skin->rest())) return "has no points at rest";
  if (size_of(skin->boxes()) % 6 || !finite(skin->boxes()) || !std::isfinite(skin->margin()) || skin->margin() < 0) return "has boxes that are none";
  const std::size_t joints = size_of(skin->boxes()) / 6;
  bool divided = false, bent = false;
  for (std::uint32_t k = 0; k < size_of(skin->stages()); ++k) {
    const S::SkinStage& s = *skin->stages()->Get(k);
    const std::string which = "has a stage " + std::to_string(k) + " that ";
    if (divided) return which + "comes after its division";
    if (int(bool(s.keys())) + bool(s.joints()) + bool(s.lattice()) + bool(s.smooth()) + bool(s.thickness()) + bool(s.shares()) + bool(s.divide()) != 1) return which + "is not one stage";
    if (const auto* q = s.keys()) {
      const std::size_t n = size_of(q->begins());
      if (n < 2 || !runs(q->begins(), n - 1, size_of(q->points())) || size_of(q->moves()) != 3 * size_of(q->points()) || !below(q->points(), points) || !finite(q->moves())) return which + "carries points that there are not";
    } else if (const auto* j = s.joints()) {
      if (bent) return which + "bends it again";
      bent = true;
      if (!runs(j->begins(), points, size_of(j->pulls()))) return which + "does not say of each point what pulls it";
      for (std::uint32_t b = 0; b < size_of(j->bends()); ++b) {
        const S::SkinBend& x = *j->bends()->Get(b);
        if (!x.pieces() || std::uint64_t(x.first()) + x.pieces() + 1 > joints || !std::isfinite(x.along_x() + x.along_y() + x.along_z() + x.from())) return which + "has a bone that bends by joints there are not";
      }
      for (std::uint32_t i = 0; i < size_of(j->pulls()); ++i) {
        const S::SkinPull& x = *j->pulls()->Get(i);
        const std::uint32_t of = x.of() & ~kOne;
        if (of >= (x.of() & kOne ? size_of(j->bends()) : joints) || !(x.share() >= 0 && x.share() <= 1.0001f)) return which + "is pulled by a joint there is not";
      }
    } else if (const auto* l = s.lattice()) {
      const auto most = [](std::uint32_t n) { return n >= 1 && n <= 64; };
      if (!most(l->u()) || !most(l->v()) || !most(l->w()) || !l->low() || !l->high() || !std::isfinite(l->strength())) return which + "is a block of no points";
    } else if (const auto* m = s.smooth()) {
      if (m->rounds() > 1000 || !std::isfinite(m->scale()) || size_of(m->factor()) != points || !finite(m->factor()) || !finite(m->kept()) || !runs(m->begins(), points, size_of(m->near())) || !below(m->near(), points) ||
          size_of(m->fan()) % 2 || !runs(m->corners(), points, size_of(m->fan()) / 2) || !below(m->fan(), points) || size_of(m->kept()) != size_of(m->fan()) / 2 * 3)
        return which + "smooths what there is not";
    } else if (const auto* t = s.thickness()) {
      if (size_of(t->by()) != points || !finite(t->by()) || !faces(t->sizes(), t->corners(), points)) return which + "gives no thickness";
      points *= 2;
    } else if (const auto* o = s.shares()) {
      const std::size_t n = size_of(o->begins());
      if (n < 2 || !runs(o->begins(), n - 1, size_of(o->of())) || size_of(o->share()) != size_of(o->of()) || !below(o->of(), points) || !finite(o->share())) return which + "makes points of others that there are not";
      points = n - 1;
    } else if (const auto* d = s.divide()) {
      if (d->levels() < 1 || d->levels() > 6 || !faces(d->sizes(), d->corners(), points) || size_of(d->edges()) != 2 * size_of(d->sharp()) || !below(d->edges(), points) || !finite(d->sharp())) return which + "divides no faces";
      if (size_of(d->uvs()) && (size_of(d->uvs()) != 2 * size_of(d->corners()) || !finite(d->uvs()))) return which + "has coordinates of other corners";
      if (size_of(d->slots()) && (size_of(d->slots()) < 2 || !runs(d->slots(), size_of(d->slots()) - 1, size_of(d->sizes())))) return which + "has slots that are not all of its faces";
      divided = true;
    }
  }
  return {};
}

namespace {
bool same(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

struct Row {
  std::weak_ptr<const RigPrep::Kept> kept;
  std::uint64_t used = 0;
  std::int64_t time = 0;  // asked for last
  std::vector<double> row;
  std::vector<char> done, given;  // by step, by input told
  // What it is told, and by what: many ask for the numbers of one rig at an instant, a mesh each and every node that follows a bone.
  std::vector<double> now;
  struct Told {
    bool any = false;
    std::int64_t time = 0;
    std::vector<double> by;  // its reads
  };
  std::vector<Told> told;  // by RigPrep::values
  double as_far = 1;
  std::uint64_t change = 1;  // of `now` and of what the row holds
  struct Part {
    std::uint64_t of = 0;             // RigPartOf::id
    std::vector<std::uint32_t> told;  // which of those it goes by
    std::uint64_t stands = 0;         // the change since when its numbers are in the row
  };
  std::vector<Part> parts;
  Part& part(const RigPrep& of, const RigPartOf& p) {
    if (const auto at = std::ranges::find(parts, p.id, &Part::of); at != parts.end()) return *at;
    if (parts.size() >= 1024) parts.clear();  // of views that were opened one after another
    Part& out = parts.emplace_back();
    out.of = p.id;
    for (std::uint32_t k = 0; k < of.values.size(); ++k)
      if (std::ranges::any_of(of.values[k].of, [&](std::uint32_t t) { return std::ranges::binary_search(p.inputs, of.told[t]); })) out.told.push_back(k);
    return out;
  }
};
Row& row_of(const RigPrep& rig, std::int64_t time) {
  // Of so many rigs a thread at least, and of a crowd's all: figures have some 8,000 numbers. Of a rig that several scenes have, a
  // shutter's instants: the scene asks for them one after another, and then each of its views does.
  static constexpr std::size_t kKept = 8, kKeptNumbers = std::size_t(4) << 20, kInstants = 8;
  static thread_local std::unordered_map<std::uint64_t, std::vector<Row>> rows;
  static thread_local std::uint64_t uses = 0;
  static thread_local std::size_t numbers = 0, count = 0;
  const std::size_t size = rig.program->size;
  const auto at = rows.find(rig.kept->id);
  Row* it = nullptr;
  if (at != rows.end()) {
    std::vector<Row>& own = at->second;
    if (const auto then = std::ranges::find(own, time, &Row::time); then != own.end()) it = &*then;
    else if (!rig.timed || !rig.kept->seen || own.size() >= kInstants || numbers + size > kKeptNumbers) it = &*std::ranges::min_element(own, {}, &Row::used);
  }
  if (!it) {
    const auto gone = [&](auto from, std::size_t k) {
      std::vector<Row>& own = from->second;
      numbers -= own[k].row.size(), --count, own.erase(own.begin() + std::ptrdiff_t(k));
      return own.empty() ? rows.erase(from) : from;
    };
    for (auto r = rows.begin(); r != rows.end();) r = r->second.front().kept.expired() ? gone(r, 0) : std::next(r);  // of scenes that are closed
    while (count >= kKept && numbers + size > kKeptNumbers) {
      auto oldest = rows.begin();
      std::size_t which = 0;
      for (auto r = rows.begin(); r != rows.end(); ++r)
        for (std::size_t k = 0; k < r->second.size(); ++k)
          if (r->second[k].used < oldest->second[which].used) oldest = r, which = k;
      gone(oldest, which);
    }
    it = &rows[rig.kept->id].emplace_back();
    it->kept = rig.kept, numbers += size, ++count;
    it->row.assign(size, 0), std::ranges::copy(rig.program->numbers, it->row.begin());
    it->done.assign(rig.program->steps.size(), 0), it->given.assign(rig.program->inputs, 0);
    it->now.assign(rig.told.size(), 0), it->told.resize(rig.values.size());
  }
  it->used = ++uses, it->time = time;
  return *it;
}
}  // namespace

std::shared_ptr<RigPrep::Kept> RigPrep::alone() {
  static std::atomic<std::uint64_t> ids{0};
  auto out = std::make_shared<Kept>();
  out->id = ++ids;
  return out;
}

bool RigPrep::told_as(const RigPrep& o) const {
  return from == o.from && told == o.told && rest == o.rest &&
         std::ranges::equal(values, o.values, [](const Told& a, const Told& b) { return a.of == b.of && a.outputs == b.outputs && a.reads == b.reads && !a.rows == !b.rows; });
}

std::span<const double> rig_row(const RigPrep& rig, const RigPartOf& part, std::int64_t time, std::span<const double> reads, double told) {
  Row& r = row_of(rig, time);
  if (!same(told, r.as_far)) {
    r.as_far = told;
    for (Row::Told& t : r.told) t.any = false;
  }
  Row::Part& its = r.part(rig, part);
  for (const std::uint32_t k : its.told) {
    const RigPrep::Told& from = rig.values[k];
    Row::Told& was = r.told[k];
    const auto stands = [&] {
      if (!was.any || from.rows || (from.timed && was.time != time)) return false;
      for (std::size_t i = 0; i < from.reads.size(); ++i)
        if (!same(was.by[i], reads[from.reads[i]])) return false;
      return true;
    };
    if (stands()) continue;
    static thread_local std::vector<double> now;
    now.resize(from.of.size());
    if (from.rows) from.rows->evaluate(*from.values, {time, reads}, now);
    else from.values->evaluate(Point{FrameGrid::seconds(time), {}, reads}, now);
    was.any = true, was.time = time, was.by.clear();
    for (const std::uint32_t i : from.reads) was.by.push_back(reads[i]);
    for (std::size_t i = 0; i < now.size(); ++i) {
      const std::uint32_t t = from.of[i];
      const double v = t == rig.rest && told != 1 ? now[i] * told : now[i];
      if (!same(r.now[t], v)) r.now[t] = v, ++r.change;
    }
  }
  if (its.stands == r.change) return r.row;
  const std::uint32_t known = rig.program->known();
  // Those of the inputs that are told and that the part goes by; both are in order. Of an input that nobody tells the number at
  // rest stands in the row from the start.
  const auto each_asked = [&](auto f) {
    auto in = part.inputs.begin();
    for (std::size_t k = 0; k < rig.told.size(); ++k) {
      while (in != part.inputs.end() && *in < rig.told[k]) ++in;
      if (in == part.inputs.end()) return;
      if (*in == rig.told[k]) f(k, rig.told[k]);
    }
  };
  bool other = false;
  each_asked([&](std::size_t k, std::uint32_t input) { other |= r.given[input] && !same(r.row[known + input], r.now[k]); });
  if (other) std::ranges::fill(r.done, 0), std::ranges::fill(r.given, 0), ++r.change;
  each_asked([&](std::size_t k, std::uint32_t input) { r.row[known + input] = r.now[k], r.given[input] = 1; });
  static thread_local std::vector<std::uint32_t> which;
  which.clear();
  for (const std::uint32_t k : part.steps)
    if (!r.done[k]) which.push_back(k), r.done[k] = 1;
  if (!which.empty()) run_rig(*rig.program, r.row, which);
  its.stands = r.change;
  return r.row;
}

std::shared_ptr<const std::vector<float>> bent_by(const SkinPrep& skin, std::span<const double> row) {
  auto out = std::make_shared<std::vector<float>>();
  out->reserve(12 * skin.joints.size() + skin.numbers.size());
  for (const std::uint32_t at : skin.joints)
    for (std::uint32_t k = 0; k < 12; ++k) out->push_back(float(row[at + k]));
  for (const std::uint32_t at : skin.numbers) out->push_back(float(row[at]));
  return out;
}

Bounds bent_box(const SkinPrep& skin, std::span<const float> bent) {
  Bounds out;
  const auto* boxes = skin.data->boxes();
  for (std::size_t j = 0; j < skin.joints.size(); ++j) {
    const float* m = bent.data() + 12 * j;
    const float* b = boxes->data() + 6 * j;
    if (!(b[0] <= b[3])) continue;  // it pulls nothing
    for (int a = 0; a < 3; ++a) {
      double low = double(m[9 + a]), high = low;
      for (int c = 0; c < 3; ++c) {
        const double x = double(m[3 * c + a]) * double(b[c]), y = double(m[3 * c + a]) * double(b[3 + c]);
        low += std::min(x, y), high += std::max(x, y);
      }
      out.min[a] = std::min(out.min[a], low), out.max[a] = std::max(out.max[a], high);
    }
  }
  if (out.empty()) {  // no joint moves it
    const auto* rest = skin.data->rest();
    for (std::uint32_t k = 0; k < rest->size(); ++k) {
      const double v = double(rest->Get(k));
      out.min[k % 3] = std::min(out.min[k % 3], v), out.max[k % 3] = std::max(out.max[k % 3], v);
    }
  }
  // A lattice carries no point further than the furthest of its own goes.
  double more = double(skin.data->margin());
  const float* numbers = bent.data() + 12 * skin.joints.size();
  for (const auto& [first, points] : skin.lattices) {
    const float* to = numbers + first;
    double size = 0, far = 0;
    for (int c = 0; c < 9; ++c) size += double(to[c]) * double(to[c]);
    for (std::uint32_t k = 0; k < points; ++k) far = std::max(far, std::hypot(double(to[24 + 3 * k]), double(to[25 + 3 * k]), double(to[26 + 3 * k])));
    more += std::sqrt(size) * far;
  }
  for (int a = 0; a < 3; ++a) out.min[a] -= more, out.max[a] += more;
  return out;
}

bool check_rigs(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  bool ok = true;
  const auto refuse = [&](decltype(ir::code("RIG_INVALID")) code, std::uint32_t i, const std::string& what) {
    ir::Diagnostic& x = d.add(code, named(*comp, i) + " " + what);
    x.node_id = nodes->Get(i)->id();
    if (const auto* p = nodes->Get(i)->provenance()) {
      if (p->file()) x.file = p->file()->str();
      x.line = p->line();
    }
    ok = false;
  };
  const auto rig_at = [&](std::uint32_t i) { return i < nodes->size() ? nodes->Get(i)->kind_as_Rig() : nullptr; };
  const auto copied = [&](std::uint32_t i) {
    for (std::int32_t m = std::int32_t(i); m >= 0; m = nodes->Get(std::uint32_t(m))->parent())
      if (nodes->Get(std::uint32_t(m))->kind_as_Copies()) return true;
    return false;
  };
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    if (const S::Rig* rig = rig_at(i)) {
      if (!rig->program()) refuse(ir::code("RIG_INVALID"), i, "has no program");
      const std::size_t told = size_of(rig->inputs()), values = rig->values() ? size_of(rig->values()->outputs()) : 0;
      if (told != values) refuse(ir::code("RIG_INVALID"), i, "is told " + std::to_string(values) + " values for " + std::to_string(told) + " inputs");
      for (std::uint32_t k = 1; k < told; ++k)
        if (rig->inputs()->Get(k) <= rig->inputs()->Get(k - 1)) {
          refuse(ir::code("RIG_INVALID"), i, "names its inputs out of order, or one twice");
          break;
        }
      if (rig->rest() != ~0u && (!rig->inputs() || std::ranges::none_of(*rig->inputs(), [&](std::uint32_t k) { return k == rig->rest(); })))
        refuse(ir::code("RIG_INVALID"), i, "comes from its rest by an input that it is not told");
      std::set<std::string_view> names;
      std::uint64_t numbers = 0;
      for (std::uint32_t k = 0; k < size_of(rig->readings()); ++k) {
        const S::RigReading& r = *rig->readings()->Get(k);
        if (!r.name() || !r.name()->size() || !names.insert(r.name()->string_view()).second) refuse(ir::code("RIG_INVALID"), i, "has two readings of one name, or one without a name");
        numbers += r.count();
        if (!r.count() || numbers > kMostRigNumbers || !below(r.waits(), told)) refuse(ir::code("RIG_INVALID"), i, "has a reading of no numbers, or one that waits for an input that is not told");
        if (!ok) break;
      }
      if (copied(i)) refuse(ir::code("NOT_DRAWN_YET"), i, "is a rig below a Copies, and a figure is not copied yet");
    }
    const S::Surface* f = nodes->Get(i)->kind_as_Surface();
    if (const S::SkinnedMesh* s = f ? f->source_as_SkinnedMesh() : nullptr) {
      if (!s->skin()) refuse(ir::code("SURFACE_MESH_INVALID"), i, "is a mesh that a rig bends and names no skin");
      if (!rig_at(s->rig())) refuse(ir::code("SURFACE_MESH_INVALID"), i, "is bent by node " + std::to_string(s->rig()) + ", which is no Rig");
      if (copied(i)) refuse(ir::code("NOT_DRAWN_YET"), i, "is a mesh that a rig bends below a Copies, and only meshes that keep their shape can be copied yet");
    }
  }
  for (std::uint32_t r = 0; nodes && comp->reads() && r < comp->reads()->size(); ++r) {
    const S::Read& e = *comp->reads()->Get(r);
    if (e.channel() != S::ReadChannel::RigNumber || e.node() >= nodes->size()) continue;
    const S::Rig* rig = rig_at(e.node());
    if (!rig) refuse(ir::code("RIG_INVALID"), e.node(), "is read as a rig (Composition.reads[" + std::to_string(r) + "]) and is none");
    else if (!rig_inputs(*rig, e.component())) refuse(ir::code("RIG_INVALID"), e.node(), "has no number " + std::to_string(e.component()) + ", which Composition.reads[" + std::to_string(r) + "] asks for");
  }
  return ok;
}

}  // namespace palladion::eval
