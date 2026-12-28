#include "palladion/render/patches/chooser.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>
#include <mutex>
#include <optional>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/render/patches/grid.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::patches {
namespace {
using eval::Misses;

// The formulas of waves in time: their bound over half a second is that of an instant (the trial's ledger), so frames share it.
// One whose shape changes as a whole would get several times the triangles, and is short. The stretches begin at whole numbers
// of them: which one a frame takes follows from its time alone.
constexpr std::size_t kWaves = 64;  // steps of a formula: a long one
constexpr double kStretch = .5;     // seconds

struct Formula {
  std::shared_ptr<const Misses> misses;  // null: it can't be bounded
  std::vector<std::int32_t> leaves;      // each leaf of the kernel: -1 the time, else which read
  std::size_t reads = 0;
};

/// The last few, by name.
template <class T>
class Kept {
 public:
  explicit Kept(std::size_t most) : most_(most) {}
  template <class F>
  std::shared_ptr<T> get(const ir::Hash& name, F&& make) {
    std::shared_ptr<Slot> slot;
    {
      std::lock_guard lock(mutex_);
      const auto it = std::ranges::find(slots_, name, [](const auto& s) { return s->name; });
      if (it != slots_.end()) {
        slots_.splice(slots_.begin(), slots_, it);
      } else {
        slots_.push_front(std::make_shared<Slot>()), slots_.front()->name = name;
        if (slots_.size() > most_) slots_.pop_back();
      }
      slot = slots_.front();
    }
    std::call_once(slot->once, [&] { slot->made = make(); });
    return slot->made;
  }

 private:
  struct Slot {
    ir::Hash name;
    std::once_flag once;
    std::shared_ptr<T> made;
  };
  const std::size_t most_;
  std::mutex mutex_;
  std::list<std::shared_ptr<Slot>> slots_;
};
Kept<const Formula>& formulas() {
  static Kept<const Formula> all(256);
  return all;
}
Kept<Bounds>& bounds() {
  static Kept<Bounds> all(64);
  return all;
}

class Name {
 public:
  template <class T>
  Name& operator<<(const T& x) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto* const p = reinterpret_cast<const std::uint8_t*>(&x);
    bytes_.insert(bytes_.end(), p, p + sizeof x);
    return *this;
  }
  template <class T>
  Name& operator<<(const std::vector<T>& x) {
    *this << std::uint64_t(x.size());
    for (const T& v : x) *this << v;
    return *this;
  }
  ir::Hash done() const { return ir::blake3(bytes_); }

 private:
  std::vector<std::uint8_t> bytes_;
};

/// `least`: not 0 where the fourth output is a number that a scale colours by its ratio to the ends, and then the lower one. Of such
/// a number its logarithm counts.
Formula formula_of(const ir::Hash& kernel, std::vector<std::uint32_t> outputs, float least, const Resources& resources) {
  Formula f;
  const std::span<const std::uint8_t> bytes = resources(kernel);
  eval::TablesByContent tables;
  if (bytes.empty()) return f;
  auto graph = eval::kernel_graph(bytes, resources, tables);
  if (!graph) return f;
  for (const eval::ExprNode& n : graph->nodes) {
    if (n.op == eval::ExprOp::Time) f.leaves.push_back(-1);
    if (n.op == eval::ExprOp::Read) f.leaves.push_back(std::int32_t(n.index)), f.reads = std::max<std::size_t>(f.reads, n.index + 1);
  }
  if (least > 0) {
    const auto put = [&](eval::ExprNode n) { return graph->nodes.push_back(std::move(n)), std::uint32_t(graph->nodes.size() - 1); };
    const std::uint32_t low = put({.op = eval::ExprOp::Const, .value = double(least)});
    const std::uint32_t held = put({.op = eval::ExprOp::Max, .a = outputs.at(3), .b = low});
    outputs[3] = put({.op = eval::ExprOp::Log, .a = held});
  }
  std::string error;
  const auto program = eval::Program::compile(*graph, outputs, 2, error);
  if (!program) return f;
  const eval::Program* const chain[] = {&*program};
  if (auto m = Misses::compile(chain, error)) f.misses = std::make_shared<const Misses>(std::move(*m));
  return f;
}

/// Of the middle of the shutter, as a list of its steps has it.
std::size_t middle(std::size_t steps) { return steps / 2; }

eval::Eye eye_of(const scene::View& view, double height) {
  const scene::CameraStep& c = view.steps.at(middle(view.steps.size()));
  const auto& m = c.view_from_world;  // turns and moves; it looks along -z
  eval::Eye e;
  for (std::size_t k = 0; k < 3; ++k) {
    e.at[k] = -(double(m[4 * k]) * m[12] + double(m[4 * k + 1]) * m[13] + double(m[4 * k + 2]) * m[14]);
    e.ahead[k] = -double(m[4 * k + 2]);
  }
  e.perspective = c.projection == schema::Projection::Perspective;
  const double aspect = view.frame_size[1] > 0 ? double(view.frame_size[0]) / view.frame_size[1] : 1;
  if (e.perspective) {
    const double t = std::tan(double(c.vertical_fov) / 2);
    e.pixel = 2 * t / height, e.corner = std::atan(t * std::hypot(1., aspect));
  } else {
    e.pixel = c.ortho_height / height, e.corner = double(c.ortho_height) / 2 * std::hypot(1., aspect);
  }
  return e;
}

eval::Eye eye_of(const scene::OpenedScene::Standpoint& s, double aspect, double height) {
  eval::Eye e{s.at, s.ahead, 0, 0, s.perspective};
  if (e.perspective) e.pixel = 2 * s.lens / height, e.corner = std::atan(s.lens * std::hypot(1., aspect));
  else e.pixel = s.lens / height, e.corner = s.lens / 2 * std::hypot(1., aspect);
  return e;
}

eval::Stand stand_of(const scene::Draw3& d, const scene::Vec3d& origin) {
  if (d.model.empty()) return eval::kAtRest;
  const scene::Mat4 m = seen_from(d.model[middle(d.model.size())], origin);
  return {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]};
}

// A surface that asked, at the instant of its frame, ready to be cut for whatever cameras.
struct Ready {
  std::shared_ptr<const Formula> of;
  std::shared_ptr<Bounds> bounds;
  Misses::Instant now;
  Rule rule;
  double numbers = 0;
  ir::Hash name;  // all that a cut follows from beside where the surface and the cameras stand
};
std::shared_ptr<const scene::Patches> cut(const Ready& r, const eval::Stand& stand, std::span<const eval::Eye> eyes) {
  return std::make_shared<const scene::Patches>(packed(grid_of(*r.of->misses, r.now, *r.bounds, stand, eyes, r.rule, r.numbers)));
}

/// Nothing where its formula can't be bounded.
std::optional<Ready> ready(const scene::Draw3& d, const Resources& resources, const Choice& choice) {
  const scene::Kernel& k = d.kernel;
  std::vector<std::uint32_t> outputs = k.outputs;
  double numbers = 0;
  float least = 0;
  if (d.color_by && d.color_by->value == schema::SurfaceValue::Formula) {
    const scene::ValueColor& by = *d.color_by;
    outputs.push_back(by.output), numbers = std::fabs(double(by.high) - by.low);
    if (const float low = std::min(by.low, by.high); by.scale && by.scale->ratio && low > 0) least = low, numbers = std::fabs(std::log(double(by.high) / by.low));
    if (!std::isfinite(numbers)) numbers = 0;
  }
  outputs.insert(outputs.end(), k.rest.begin(), k.rest.end());
  const auto of = formulas().get((Name() << k.kernel.bytes << outputs << least).done(), [&] { return std::make_shared<const Formula>(formula_of(k.kernel, outputs, least, resources)); });
  if (!of->misses || of->leaves.size() != k.leaf_count || k.outputs.size() != 3) return {};
  double time = 0;
  std::vector<double> reads(of->reads);
  if (k.leaf_count) {
    const std::size_t step = middle(k.params.size() / k.leaf_count) * k.leaf_count;
    for (std::size_t i = 0; i < k.leaf_count; ++i) (of->leaves[i] < 0 ? time : reads[std::size_t(of->leaves[i])]) = double(k.params.at(step + i));
  }
  if (!std::isfinite(time) || !std::ranges::all_of(reads, [](double x) { return std::isfinite(x); })) return {};
  Misses::Instant now;
  of->misses->at(time, reads, now);
  Range range{{k.domain[0], k.domain[1], k.domain[2], k.domain[3]}, k.bases, {}};
  range.closed = closes(*of->misses, now, range.domain);

  const bool stretch = of->misses->steps() >= kWaves && std::ranges::count(of->leaves, -1) > 0;
  const double first = stretch ? std::floor(time / kStretch) * kStretch : time;
  const auto kept = bounds().get((Name() << k.kernel.bytes << outputs << least << range.domain << range.bases << range.closed << stretch << first << reads).done(), [&] {
    Misses::Instant through = now;
    if (stretch) {
      std::vector<eval::Interval> each;
      for (const double r : reads) each.push_back({r, r});
      of->misses->over({first, first + kStretch}, each, through);
    }
    return std::make_shared<Bounds>(of->misses, std::move(through), range);
  });
  Rule rule;
  // Where formulas are interpreted, the light on a long one comes from its triangles' corners and not from the formula at the
  // pixel (view3d/src/formula_hits.cpp, kMostInstructions). Cells twice as wide would show there, as a rougher sea.
  constexpr double kBest = Rule{}.smallest;
  rule.smallest = choice.smallest > kBest && of->misses->steps() >= kWaves ? kBest : k.wide_cells ? std::max(choice.smallest, 2 * kBest) : choice.smallest;
  Name name;
  name << k.kernel.bytes << outputs << least << numbers << range.domain << range.bases << range.closed << time << reads << rule.smallest;
  return Ready{of, kept, std::move(now), rule, numbers, name.done()};
}

/// Frames that one cut may serve: at first so many, then halves of them, and no fewer than the last. Beyond it a frame has its own.
constexpr std::int64_t kHeld = 24, kLeastHeld = 6;
/// A cut for them all has at most so many times the patches that a frame would have by itself: what it costs the raster and the
/// rays in every frame is then less than making the surface anew.
constexpr double kHeldMost = 1.25;
constexpr double kHeldMore = 4;  // and so many patches more, of small surfaces

Kept<const scene::Patches>& cuts() {
  static Kept<const scene::Patches> all(1024);
  return all;
}
/// The cut that a frame shares with those about it; null where the surface changes about then, or the cameras are too far apart for one.
std::shared_ptr<const scene::Patches> held(const scene::Draw3& d, const Ready& r, double aspect, const Choice& choice) {
  if (!choice.scene || !d.entity || scene::leaf_steps(d.kernel) > 1 || d.model.size() > 1) return nullptr;
  // An entity is its node's place in the scene, from 1.
  const auto stands = choice.scene->standpoints();
  const eval::Stand stand = stand_of(d, {});
  const auto eye = [&](std::int64_t f) { return eye_of(stands[std::size_t(std::min(f, std::int64_t(stands.size()) - 1))], aspect, choice.height); };
  for (std::int64_t n = kHeld; n >= kLeastHeld; n /= 2) {
    const std::int64_t first = choice.frame / n * n;
    const auto [from, end] = choice.scene->rests(d.entity - 1, choice.frame, first, first + n);
    if (end - from < 2) continue;
    Name name;
    name << r.name.bytes << stand << aspect << choice.height << from << end;
    for (std::int64_t f = from; f <= std::min(end, std::int64_t(stands.size()) - 1); ++f) {
      const auto& s = stands[std::size_t(f)];
      name << s.at << s.ahead << s.lens << s.perspective;
    }
    auto one = cuts().get(name.done(), [&]() -> std::shared_ptr<const scene::Patches> {
      // Every other frame's, the last one's, and the one after it, which the last one's shutter may reach.
      std::vector<eval::Eye> eyes;
      for (std::int64_t f = from; f < end; f += 2) eyes.push_back(eye(f));
      eyes.push_back(eye(end - 1)), eyes.push_back(eye(end));
      auto all = cut(r, stand, eyes);
      const std::array alone{eye(from), eye((from + end) / 2), eye(end - 1)};
      double mean = 0;
      for (const eval::Eye& e : alone) mean += double(cut(r, stand, {&e, 1})->count) / double(alone.size());
      return double(all->count) <= kHeldMost * mean + kHeldMore ? all : nullptr;
    });
    if (one) return one;
  }
  return nullptr;
}

/// One with an image that lets light through keeps its grid: a ray that asks the image finds its place by the grid's numbers
/// (rays/let_by.slang), and a patch's places are known on the card alone. So does one that is cut, whose cut faces are made of its
/// grid (render/cuts), one that reads a field from place to place, of which no bound is known, one that is drawn for the rows of a
/// table: one cut can't be as fine as each of its copies asks from where it stands; and one that is folded at the entries of a table,
/// whose light comes from its corners (expr::slopes_are_meant): on each side of a fold they have a normal of its own, on a line of the grid.
bool asked(const scene::Draw3& d) {
  return d.kind == scene::Draw3::Kind::Kernel && d.kernel.bases[0] && !d.kernel.patches && !d.kernel.texture_count && d.cut_by.empty() && !d.copied && !d.kernel.folds &&
         std::ranges::none_of(d.maps, [&](const scene::SurfaceMap& m) { return scene::lets_light(d, m); });
}
}  // namespace

bool asks(const scene::Scene3& s) {
  return std::ranges::any_of(s.runs, [](const scene::Scene3::Placed& p) { return p.run->formula && std::ranges::any_of(p.run->draws, [](const scene::Draw3& d) { return asked(d); }); });
}

namespace {
/// The still things that light from all round is worked out from, as a camera sees them that frames near one another share.
Kept<const scene::FrameDescription>& key_views() {
  static Kept<const scene::FrameDescription> all(16);
  return all;
}
std::shared_ptr<const scene::Around> with_keys(const scene::Around& from, const Resources& resources, const Choice& choice) {
  auto out = std::make_shared<scene::Around>(from);
  bool changed = false;
  for (scene::KeyView& key : out->keys) {
    if (!key.seen || !key.seen->scene3 || !asks(*key.seen->scene3)) continue;
    key.seen = key_views().get((Name() << key.seen->digest.bytes << choice.height << choice.smallest).done(), [&] { return by_the_picture(key.seen, resources, {choice.height, choice.smallest}); });
    changed = true;
  }
  if (changed) out->hash = scene::around_hash(*out);
  return changed ? out : nullptr;
}
}  // namespace

std::shared_ptr<const scene::FrameDescription> by_the_picture(std::shared_ptr<const scene::FrameDescription> frame, const Resources& resources, const Choice& choice) {
  if (!frame || !choice.height || !frame->scene3 || !frame->view || frame->view->steps.empty() || !asks(*frame->scene3)) return frame;
  const eval::Eye eye = eye_of(*frame->view, choice.height);
  const double aspect = frame->view->frame_size[1] > 0 ? double(frame->view->frame_size[0]) / frame->view->frame_size[1] : 1;
  auto scene = std::make_shared<scene::Scene3>(*frame->scene3);
  Name all;
  all << scene->hash.bytes;
  for (auto& placed : scene->runs) {
    const scene::Run3& from = *placed.run;
    if (!from.formula || std::ranges::none_of(from.draws, [](const scene::Draw3& d) { return asked(d); })) continue;
    std::vector<scene::Draw3> draws(from.draws.begin(), from.draws.end());
    std::vector<scene::Hash> leaves(from.leaves.leaves.begin(), from.leaves.leaves.end());
    bool changed = false;
    for (std::size_t i = 0; i < draws.size(); ++i) {
      if (!asked(draws[i])) continue;
      const auto surface = ready(draws[i], resources, choice);
      if (!surface) continue;
      auto patches = held(draws[i], *surface, aspect, choice);
      if (!patches) patches = cut(*surface, stand_of(draws[i], scene->origin), {&eye, 1});
      scene::Kernel& k = draws[i].kernel;
      k.u_samples = kSide, k.v_samples = kSide * patches->count;
      // What the draw was says all but its triangles.
      leaves.at(i) = (Name() << leaves[i].bytes << patches->hash.bytes).done();
      all << std::uint64_t(placed.first + i) << patches->hash.bytes;
      k.patches = std::move(patches);
      changed = true;
    }
    if (!changed) continue;
    scene::Run3 run = from;
    run.serial = 0;
    run.draws = {draws.begin(), draws.end()};
    run.leaves = {};
    run.leaves.leaves = {leaves.begin(), leaves.end()};
    run.hash = (Name() << from.hash.bytes << leaves).done();
    placed.run = std::make_shared<const scene::Run3>(std::move(run));
  }
  scene->hash = all.done();
  auto out = std::make_shared<scene::FrameDescription>(*frame);
  out->scene3 = std::move(scene);
  if (out->around)
    if (auto around = with_keys(*out->around, resources, choice)) out->around = std::move(around);
  scene::seal(*out);
  return out;
}

}  // namespace palladion::render::patches
