// The job and the published-package probe use the same read codec and cut evaluator.
#include "palladion/eval/build_query.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

#include "palladion/eval/validate.h"
#include "step_stage_impl.h"

namespace palladion::eval {

namespace {
template <class T>
void put(std::uint8_t*& at, T v) {
  for (std::size_t i = 0; i < sizeof(T); ++i) *at++ = static_cast<std::uint8_t>(std::uint64_t(v) >> (8 * i));
}

template <class T>
T get(const std::uint8_t*& at) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < sizeof(T); ++i) v |= std::uint64_t(*at++) << (8 * i);
  return static_cast<T>(v);
}

std::string node_label(const S::Composition& c, std::uint32_t n) {
  std::string s = "node " + std::to_string(n);
  if (c.nodes() && n < c.nodes()->size()) {
    const S::Node& node = *c.nodes()->Get(n);
    if (node.type_name()) s += " (" + node.type_name()->str() + (node.key() ? "[" + node.key()->str() + "]" : "") + ")";
  }
  return s;
}

}  // namespace

std::array<std::uint8_t, kReadRecordSize> encode_read(const ReadKey& r) {
  std::array<std::uint8_t, kReadRecordSize> out{};
  std::uint8_t* at = out.data();
  put<std::uint32_t>(at, r.node);
  put<std::uint8_t>(at, static_cast<std::uint8_t>(r.channel));
  put<std::uint16_t>(at, static_cast<std::uint16_t>(r.property));
  put<std::uint32_t>(at, r.component);
  put<std::uint32_t>(at, r.frame);
  return out;
}

std::variant<ReadKey, std::string> decode_read(std::span<const std::uint8_t> record, const S::Composition& comp) {
  if (record.size() != kReadRecordSize) {
    return "a read record of " + std::to_string(record.size()) + " bytes, where the canonical record has " +
           std::to_string(kReadRecordSize);
  }
  const std::uint8_t* at = record.data();
  ReadKey r;
  r.node = get<std::uint32_t>(at);
  const auto channel = get<std::uint8_t>(at);
  const auto property = get<std::uint16_t>(at);
  r.component = get<std::uint32_t>(at);
  r.frame = get<std::uint32_t>(at);
  if (channel > static_cast<std::uint8_t>(S::ReadChannel::MAX)) return "channel " + std::to_string(channel) + " is not one";
  if (property > static_cast<std::uint16_t>(S::PropertyId::MAX)) {
    return "property " + std::to_string(property) + " is not one";
  }
  r.channel = static_cast<S::ReadChannel>(channel);
  r.property = static_cast<S::PropertyId>(property);
  // As validation refuses a declared read (eval's facts_through_reads), in its words.
  const std::uint32_t nodes = comp.nodes() ? comp.nodes()->size() : 0;
  if (r.channel != S::ReadChannel::Property && r.property != S::PropertyId::Translation) {
    return "only a Property read names a property (Translation otherwise)";
  }
  const std::uint32_t n = eval::read_components(r.channel, r.property);
  if (r.component >= n) return "component " + std::to_string(r.component) + " of " + std::to_string(n);
  if (r.node >= nodes) return "node " + std::to_string(r.node) + " does not exist";
  if (r.frame != eval::kWorldFrame) {
    if (r.channel == S::ReadChannel::Property) {
      return "a Property read of " + node_label(comp, r.node) + " names a frame (" + std::to_string(r.frame) +
             "); only a World or box read answers in a frame";
    }
    if (r.frame >= nodes) return "its frame, node " + std::to_string(r.frame) + ", does not exist";
    bool ancestor = false;
    std::int32_t m = std::int32_t(r.node);
    for (std::uint32_t steps = 0; m >= 0 && std::uint32_t(m) < nodes && steps <= nodes && !ancestor; ++steps) {
      ancestor = std::uint32_t(m) == r.frame;
      m = comp.nodes()->Get(std::uint32_t(m))->parent();
    }
    if (!ancestor) {
      return "its frame (" + node_label(comp, r.frame) + ") is not " + node_label(comp, r.node) + " or an ancestor of it";
    }
  }
  // The one canonical form: what does not encode back to its own bytes names no read.
  const auto again = encode_read(r);
  if (!std::equal(again.begin(), again.end(), record.begin())) return "the record is not the canonical form of its read";
  return r;
}

std::optional<ReadState> declared_state(std::string_view tag) {
  if (tag == "left") return ReadState::Left;
  if (tag == "capture") return ReadState::Capture;
  if (tag == "shown") return ReadState::Shown;
  if (tag == "shown_before") return ReadState::ShownBefore;
  return {};
}

std::optional<std::string> selector_mismatch(std::string_view tag, QuerySelector selector) {
  if (tag == "selected") {
    if (!selector) return "selected requires a selector";
    if (selector->empty()) return "an empty selector is not canonical";
  } else if (selector) {
    return "a selector is not allowed on " + std::string(tag) + "; use selected";
  }
  return {};
}

std::optional<double> StepQuery::query(const ReadKey& read, std::string_view tag, QuerySelector selector) {
  if (const auto state = declared_state(tag); state && !selector) return query(read, *state);
  throw std::logic_error("BAKE_ANIMATED_READ: this callout cannot record a selected query");
}

namespace {
using Index = std::uint32_t;
using Pair = ClipGraph::Start;
using Leave = ClipGraph::Leave;
using Bytes = std::vector<std::uint8_t>;
using Entry = SceneEvaluator::Impl::ReadEntry;
constexpr Pair kBase{~0u, ~0u};
enum class Kind : std::uint8_t { Base, Capture, Sample, End, Recorded };
constexpr unsigned kMaxRecordedDepth = 32;

struct Version {
  Kind kind = Kind::Base;
  Index clip = ~0u;
  std::vector<Pair> starts;
  std::uint64_t sample = 0;  // j for Sample, the absolute producing frame for Recorded
  std::map<Index, Version> inputs;
  bool operator==(const Version&) const = default;
};
struct Selector {
  std::vector<Pair> starts;
  std::map<Index, Version> versions;
};

struct Refusal {
  std::string why;
  const ir::DiagnosticCode* code = &ir::code("BAKE_ANIMATED_READ");
};

// Fixed-width LE fields are bijective. With strict order and no padding,
// reserved fields or trailing bytes there is just one spelling of each cut.
struct Decoder {
  std::span<const std::uint8_t> bytes;
  template <class T = Index>
  T number() {
    if (bytes.size() < sizeof(T)) throw Refusal{"truncated selector"};
    const auto* p = bytes.data();
    bytes = bytes.subspan(sizeof(T));
    return get<T>(p);
  }
  std::vector<Pair> starts() {
    std::vector<Pair> v;
    for (Index n = number(); n; --n) {
      const Pair p{number(), number()};
      if (!v.empty() && p <= v.back()) throw Refusal{"selector starts must be unique and sorted"};
      v.push_back(p);
    }
    return v;
  }
  void bindings(std::map<Index, Version>& out, unsigned depth) {
    for (Index n = number(); n; --n) {
      const Index track = number();
      if (!out.empty() && track <= out.rbegin()->first)
        throw Refusal{"selector tracks must be unique and sorted"};
      Version& v = out[track];
      v.kind = Kind(number<std::uint8_t>());
      if (v.kind > Kind::Recorded) throw Refusal{"unknown binding kind"};
      if (v.kind != Kind::Base) v.clip = number();
      if (v.kind == Kind::Sample || v.kind == Kind::Recorded) v.sample = number<std::uint64_t>();
      if (v.kind == Kind::Capture || v.kind == Kind::Recorded) v.starts = starts();
      if (v.kind == Kind::Recorded) {
        if (depth == kMaxRecordedDepth)
          throw Refusal{"Recorded nesting limit kMaxRecordedDepth = " + std::to_string(kMaxRecordedDepth)};
        bindings(v.inputs, depth + 1);
      }
    }
  }
  Selector decode() {
    const auto version = number<std::uint8_t>();
    if (version != 2) throw Refusal{"selector v" + std::to_string(version) + " is not the v2 track grammar"};
    Selector s;
    s.starts = starts();
    bindings(s.versions, 0);
    if (!bytes.empty()) throw Refusal{"trailing selector bytes"};
    return s;
  }
};

ReadKey key_of(const Entry& entry) {
  return {entry.node, entry.channel, entry.property, entry.component, entry.frame};
}

std::string name(Pair p) {
  return "track " + std::to_string(p.first) + ", clip " + std::to_string(p.second);
}

}  // namespace

struct BuildQueries::Impl {
  const SceneEvaluator::Impl& source;
  const S::Composition& comp;
  // Only the prepared step inputs. Programs, resources and the graph (including
  // its structural walks) are shared for the batch. Mutable memo slots, scratch
  // scenes and framed-box marks are private, never the renderer's or stage's.
  SceneEvaluator::Impl e;
  SceneEvaluator::Impl::QueryCut cut;
  std::vector<Pair> dirty;
  std::map<std::int64_t, std::size_t> start_count;
  std::optional<ReadInputs> inputs;
  TrailReach trails;
  std::set<std::tuple<ReadRecord, std::string, Bytes>> asked;
  step_stage::StateScene scene, live;
  using Positions = std::set<Index>;
  std::map<std::tuple<Index, S::ReadChannel, S::PropertyId, Index>, Positions> sources;
  std::vector<Index> warp_frame;

  explicit Impl(const SceneEvaluator& evaluator)
      : source(impl_of(evaluator)), comp(*source.pkg->composition()), trails(*source.pkg) {
    warp_frame = warp_frames(comp);
    e.pkg = source.pkg;
    e.container = source.container;
    e.grid = source.grid;
    e.duration = source.duration;
    e.defer_missing_bakes = source.defer_missing_bakes;
    e.inputs = source.inputs;
    e.nodes = source.nodes;
    e.tracks = source.tracks;
    e.view_group = source.view_group;
    e.curve_tolerance = source.curve_tolerance;
    e.frame_size = source.frame_size;
    e.blank = source.blank;
    e.masked = source.masked;
    e.box_masked = source.box_masked;
    e.order = source.order;
    e.order_of = source.order_of;
    e.children = source.children;
    e.read_entries = source.read_entries;
    e.read_groups = source.read_groups;
    e.clip_graph = source.clip_graph;
    e.query_cut = &cut;
    cut.samples = &source.step_samples;
    for (auto& tr : e.tracks)
      for (auto& c : tr.clips) {
        if (c.memo) c.memo = std::make_shared<ClipMemo>();
        if (c.start < c.end) ++start_count[e.grid.frame_at(c.start)];
      }
    if (e.pkg->runtime_inputs() && e.pkg->runtime_inputs()->size()) {
      ir::Diagnostics d;
      std::string error;
      auto facts = validate(source.graph, e.pkg->runtime_inputs()->size(), error);
      auto through = facts_through_reads(*e.pkg, source.graph, facts, d);
      if (!through) throw std::logic_error("invalid binding times in a prepared evaluator");
      inputs.emplace(*e.pkg, std::move(*through));
    }
  }

  const ClipEval& clip(Pair p) const {
    const auto [t, c] = p;
    if (t >= e.tracks.size() || c >= e.tracks[t].clips.size()) throw Refusal{"no " + name(p)};
    return e.tracks[t].clips[c];
  }

  void validate_starts(std::int64_t k, const std::vector<Pair>& starts) const {
    for (Pair p : starts) {
      const auto& c = clip(p);
      if (c.start != e.grid.frame_start(k) || c.end <= c.start)
        throw Refusal{name(p) + " is not a positive start at this frame"};
    }
  }

  Activation begin(const Leave& leave) {
    for (auto [t, c] : dirty) e.tracks[t].clips[c].memo = std::make_shared<ClipMemo>();
    dirty.clear();
    e.step_defect = {};
    cut.leave = leave;
    cut.admitted.clear();
    for (Pair p : leave.starts) cut.admitted.push_back(&clip(p));
    std::sort(cut.admitted.begin(), cut.admitted.end(), std::less<>{});
    return leave.shows ? Activation{} : Activation{e.grid.frame_start(leave.at), nullptr, leave.steps, cut.admitted};
  }

  void available(Pair p, std::int64_t at) const {
    const auto& c = clip(p);
    if (c.store < 0) return;
    const auto j = at - e.grid.frame_at(c.start);
    const auto written = source.step_samples[std::size_t(c.store)].values.size() / e.tracks[p.first].components;
    if (std::uint64_t(j) < written) return;
    // An unmarked piece publishes its start with j=1. Before that sample
    // zero really is its Start. Marked pieces have no such substitute.
    const auto* step = step_stage::clip_of(comp, p.first, p.second).content_as_StepClip();
    if (j == 0 && (step->source() == S::StepSource::External || step->source() == S::StepSource::Traced)) return;
    throw Refusal{name(p) + " sample " + std::to_string(j) + " is not published"};
  }

  void check_walk(const ClipGraph::Walk* w, const Leave& leave, const Memo* reader) const {
    if (!w) return;
    if (!w->ties.empty()) throw Refusal{"ambiguous producer on track " + std::to_string(w->ties.front()[0])};
    if (source.step_samples.empty()) return;
    const ClipGraph& g = *e.clip_graph;
    for (Index pos : *w->steps) {
      const auto& step = g.steps().order[pos];
      if (step.kind != EvalStep::Kind::Property) continue;
      const auto t = g.track_of(step.node, step.property);
      if (t < 0) continue;
      const auto& tr = g.tracks()[std::size_t(t)];
      const auto s = tr.index.select(tr.clips, leave.at, [&](Index i) {
        return leave.excludes(Index(t), i, tr.clips[i], reader);
      }, false);
      if (s.active >= 0) available({Index(t), Index(s.active)}, leave.at);
    }
  }

  // Plan before calling any once-flag: a selected start can introduce a
  // same-instant cycle in an otherwise valid package. Never use Walk::ensured
  // here: that proof belongs to another evaluator's memo store.
  void prepare(const std::vector<Memo>& needs) {
    struct Visit { Memo memo; bool finish; };
    std::vector<Visit> todo;
    auto push = [&](const auto& v) {
      for (const auto& m : v) todo.push_back({m, false});
    };
    push(needs);
    std::map<std::tuple<Index, Index, Memo::Kind>, bool> scheduled;  // false while on the path
    std::vector<Memo> seeds, order;
    while (!todo.empty()) {
      auto [m, finish] = todo.back();
      todo.pop_back();
      if (e.made(m)) continue;
      const auto id = std::tuple(m.track, m.clip, m.kind);
      if (finish) {
        scheduled[id] = true;
        order.push_back(m);
        continue;
      }
      const auto [it, first] = scheduled.emplace(id, false);
      if (!first) {
        if (!it->second) throw Refusal{"cycle through " + name({m.track, m.clip})};
        continue;
      }
      const auto& c = e.tracks[m.track].clips[m.clip];
      if (m.kind == Memo::Kind::Start && c.store >= 0) {
        // A StepClip takes its published sample, not a re-evaluation of its
        // inputs. Only an unmarked zero can need its seed (available).
        if (!source.step_samples[std::size_t(c.store)].values.empty() || !cut.leave.starts.empty()) {
          it->second = true;
          if (source.step_samples[std::size_t(c.store)].values.empty()) seeds.push_back(m);
          continue;
        }
      }
      const auto plan = e.clip_graph->plan(m, &cut.leave);
      if (m.kind == Memo::Kind::End) available({m.track, m.clip}, plan.leave.at);
      check_walk(plan.walk.get(), plan.leave, &m);
      todo.push_back({m, true});
      push(plan.needs);
      if (plan.walk) push(plan.walk->needs);
    }
    prepare_seeds(seeds);
    for (const auto& m : order) {
      dirty.emplace_back(m.track, m.clip);
      e.make(m);
    }
  }

  void prepare_seeds(const std::vector<Memo>& seeds) {
    if (seeds.empty()) return;
    // Exactly the ordinary AD7 cut published at j=1. Keep only those
    // seeds, never their dependencies, even when a mixed cut names no
    // positive starts. Recursion stops here: AD7 admits no starts.
    const auto starts = cut.leave.starts;
    cut.leave.starts = {};
    prepare(seeds);
    cut.leave.starts = starts;
    for (const auto& [t, i] : dirty)
      if (auto& c = e.tracks[t].clips[i]; c.store < 0) c.memo = std::make_shared<ClipMemo>();
  }

  void run(step_stage::StateScene& sc, Index pos, const Activation& activation) {
    const auto s = e.order_of[pos];
    if (s < 0 || sc.done[std::size_t(s)]) return;
    sc.done[std::size_t(s)] = 1;
    sc.ran.push_back(Index(s));
    e.run_step(*sc.scene, std::size_t(s), sc.scene->time, activation);
  }

  double materialise(const ReadKey& r, const Leave& leave) {
    const auto activation = begin(leave);
    scene.reset(e, leave.at);
    const auto& graph = e.clip_graph;
    if (graph && !graph->steps().position.empty()) {
      std::vector<Index> positions;
      for (auto dep : read_dependencies(comp, r.node, r.channel, r.property, r.frame, e.children, graph->steps().unplaced))
        positions.push_back(graph->steps().position[dep]);
      std::sort(positions.begin(), positions.end());
      const auto w = graph->walk_of({}, leave, {}, std::move(positions));
      if (w) {
        check_walk(w.get(), leave, nullptr);
        prepare(w->needs);
        for (Index pos : *w->steps) run(scene, pos, activation);
      }
    } else {
      // Packages without Read leaves, warps, morphs or external steps keep
      // only natural order. Their ad hoc reads have no expression edges.
      if (r.channel == S::ReadChannel::Property) {
        producer(r, leave);  // checks for a tie
        run(scene, Index(step_index(r.node, EvalStep::Kind::Property, r.property)), activation);
      } else {
        for (const auto& src : read_sources(comp, {r.node, r.channel, r.property, r.frame})) {
          if (src.property) {
            const auto t = e.nodes[src.node].track[std::size_t(*src.property)];
            if (t >= 0) require_unambiguous(Index(t), leave);
          }
        }
        for (Index pos = 0; pos < e.order_of.size(); ++pos) run(scene, pos, activation);
      }
    }
    if (r.channel == S::ReadChannel::Property && r.property == S::PropertyId::Geometry) return 0;
    const auto v = e.read_value(Entry{r.node, r.channel, r.property, r.component, false, r.frame}, *scene.scene, activation);
    if (e.step_defect.set || !std::isfinite(v)) throw Refusal{"unavailable or non-finite operand"};
    return v;
  }

  Pair require_unambiguous(Index t, const Leave& leave, const Memo* reader = nullptr) const {
    const auto& tr = e.tracks[t];
    const auto at = e.grid.frame_start(leave.at);
    const auto sel = tr.index.select(tr.clips, at, [&](Index i) {
      const auto& c = tr.clips[i];
      if (leave.self && reader && reader->track == t && reader->clip == i) return true;
      return !leave.shows && c.start == at && (leave.steps || (c.end > at &&
             !std::binary_search(leave.starts.begin(), leave.starts.end(), Pair{t, i})));
    });
    if (sel.tie >= 0) throw Refusal{"ambiguous producer on track " + std::to_string(t)};
    const auto i = sel.active >= 0 ? sel.active : sel.held;
    return i < 0 ? kBase : Pair{t, Index(i)};
  }

  Pair producer(const ReadKey& r, const Leave& leave) const {
    if (r.channel != S::ReadChannel::Property) return kBase;
    const auto t = e.nodes[r.node].track[std::size_t(r.property)];
    return t < 0 ? kBase : require_unambiguous(Index(t), leave);
  }

  // A binding is checked at every use of its track. 'scope' is the
  // enclosing cut, not necessarily the instant of an AD7 capture.
  Leave producing_cut(Index t, std::int64_t scope, const Leave& consuming, const Version& v) const {
    const auto k = consuming.at;
    const Pair id{t, v.clip};
    Leave leave;
    if (v.kind == Kind::Capture || v.kind == Kind::Recorded) {
      if (v.kind == Kind::Recorded && v.sample == std::uint64_t(scope) && v.inputs.empty())
        throw Refusal{"noncanonical Recorded at the consumer frame without inputs; use Capture"};
      const auto at = v.kind == Kind::Recorded ? v.sample : std::uint64_t(scope);
      if (at > std::uint64_t(k)) throw Refusal{"capture is after the consuming instant"};
      leave = {std::int64_t(at), false, false, false, v.starts};
      validate_starts(leave.at, v.starts);
    } else {
      const auto& c = clip(id);
      const auto start = e.grid.frame_at(c.start), end = e.grid.frame_at(c.end);
      if (v.kind == Kind::Sample) {
        if (v.sample >= std::uint64_t(end - start) || start > k || v.sample > std::uint64_t(k - start))
          throw Refusal{"sample outside the span or after this read"};
        leave = {start + std::int64_t(v.sample), false, false, true};
      } else {
        if (c.released || end > k) throw Refusal{"released or unfinished end of " + name(id)};
        leave = {end, start != end};
      }
    }
    // A positive End consumes its inputs at the left limit. No pin
    // produced later in that frame (including a zero write) exists yet.
    if (consuming.steps && leave.at == k && !leave.steps)
      throw Refusal{"version at frame " + std::to_string(leave.at) + " is after the consuming left limit"};
    const auto selected = require_unambiguous(t, leave);
    if (selected != (v.clip == ~0u ? kBase : id))
      throw Refusal{"the producing cut does not select its named producer"};
    const auto& tr = e.tracks[t];
    const auto from = e.grid.frame_start(leave.at), until = e.grid.frame_start(k);
    for (Index i = 0; i < tr.clips.size(); ++i) {
      const auto& other = tr.clips[i];
      if (!other.absolute || i == v.clip || other.start >= until) continue;
      // End is the left limit; a restore at that instant comes after it.
      if (other.end > from || (leave.steps && other.start == from && other.end == from))
        throw Refusal{"overwritten version on track " + std::to_string(t)};
    }
    return leave;
  }

  // Reuse facts_through_reads' each_source, not the geometry step's
  // all-frames waits. In particular the source set of a framed box ends
  // below its frame except for curve stretch and captured warp placement.
  // Cache the structural answer, never a particular cut's live edges.
  const Positions& dependencies(const ReadKey& r) {
    auto [it, fresh] = sources.try_emplace({r.node, r.channel, r.property, r.frame});
    if (fresh) {
      auto add = [&](Index node, EvalStep::Kind kind, S::PropertyId property = {}) {
        const auto dep = step_index(node, kind, property);
        const auto pos = e.clip_graph && !e.clip_graph->steps().position.empty()
                             ? e.clip_graph->steps().position[dep] : Index(dep);
        it->second.insert(pos);
      };
      for (const auto& src : read_sources(comp, {r.node, r.channel, r.property, r.frame})) {
        if (!src.property) {
          add(src.node, EvalStep::Kind::Geometry);
        } else {
          add(src.node, EvalStep::Kind::Property, *src.property);
          if (r.channel != S::ReadChannel::Property && places(*src.property))
            add(src.node, EvalStep::Kind::Transform);
        }
      }
    }
    return it->second;
  }

  struct Pin {
    Leave at;
    Vec4 value{};
    std::shared_ptr<const EvaluatedPath> warp;
    std::vector<std::pair<Index, double>> raw;
  };
  struct Walk {
    Leave at;
    Positions steps;
    std::vector<Memo> needs;
    std::map<Index, Pin> pins;
  };
  using Versions = std::map<Index, Version>;
  struct Scope {
    Leave at;
    const Versions& versions;
    Positions reached;
    // A Recorded producer's track is the root, already selected by
    // the enclosing binding, never a second input of the same cut.
    Index root = ~0u;
  };

  // Collect the reachable starts at this instant and intersect each
  // binding's compatible uniform cuts. Only a singleton has a shorthand.
  void canonical(const Scope& scope) const {
    for (const auto& [t, v] : scope.versions)
      if (!scope.reached.contains(t))
        throw Refusal{"track " + std::to_string(t) + " is not a started input; omit its binding"};
    std::set<Pair> starts, required;
    for (Index t : scope.reached)
      for (Index i = 0; i < e.tracks[t].clips.size(); ++i) {
        const auto& c = e.tracks[t].clips[i];
        if (c.start == e.grid.frame_start(scope.at.at) && c.end > c.start) starts.emplace(t, i);
      }
    bool shown = false;
    std::optional<std::set<Pair>> exact;
    for (const auto& [t, v] : scope.versions) {
      if (v.kind == Kind::End || v.kind == Kind::Recorded) return;
      if (v.kind == Kind::Sample) {
        const Pair id{t, v.clip};
        if (e.grid.frame_at(clip(id).start) + std::int64_t(v.sample) != scope.at.at) return;
        if (!v.sample) required.insert(id);
        shown = true;
      } else {
        const auto set = v.kind == Kind::Base ? scope.at.starts : std::span<const Pair>(v.starts);
        std::set<Pair> allowed;
        for (Pair p : set)
          if (starts.contains(p)) allowed.insert(p);
        if (exact && *exact != allowed) return;
        exact = std::move(allowed);
      }
    }
    if (exact) {
      if (!std::includes(exact->begin(), exact->end(), required.begin(), required.end())) return;
    } else if (required != starts) {
      return;
    }
    const auto& uniform = exact ? *exact : required;
    if (scope.root != ~0u) {
      // A recorded producer already names its own start set. If every
      // nested binding says just that, the empty input list suffices.
      std::set<Pair> recorded;
      for (Pair p : scope.at.starts)
        if (starts.contains(p)) recorded.insert(p);
      if (recorded == uniform)
        throw Refusal{"uniform Recorded inputs; use Capture or Recorded without nested bindings"};
      return;
    }
    if (uniform.empty() && !(starts.empty() && shown)) throw Refusal{"uniform mixed selector; use capture"};
    if (uniform == starts) throw Refusal{"uniform mixed selector; use shown"};
    throw Refusal{"uniform mixed selector; use the start-set-only form"};
  }

  // Resolve a whole track, not a single component. For a geometry track
  // keep the warp's local points before the consumer applies its own trim
  // and placement. All expression work runs on the package's own programs.
  Pin pin(Index t, const Version& v, const Leave& at) {
    const auto& tr = e.tracks[t];
    const ReadKey key{tr.node, S::ReadChannel::Property, tr.property};
    if (v.inputs.empty()) materialise(key, at);
    else mixed(key, {at, v.inputs, {}, t});
    auto& sc = v.inputs.empty() ? *scene.scene : *live.scene;
    Pin out{at, sc.nodes[tr.node].properties[std::size_t(tr.property)], {}, {}};
    if (tr.property == S::PropertyId::Geometry) {
      if (v.clip == ~0u) {
        const auto& graph = e.clip_graph->steps();
        const auto& geometry = graph.order[graph.position[step_index(tr.node, EvalStep::Kind::Geometry)]];
        if (!v.inputs.empty()) e.take_reads(geometry, sc, Activation{sc.time, nullptr, false, cut.admitted});
        for (Index r : geometry.reads)
          out.raw.emplace_back(r, v.inputs.empty() ? materialise(key_of(e.read_entries[r]), at) : sc.reads[r]);
        return out;
      }
      const auto& c = tr.clips[v.clip];
      const auto activation = at.shows ? Activation{} : Activation{sc.time, nullptr, at.steps, cut.admitted};
      out.warp = sc.time < c.end ? e.warp_at(tr, c, sc.time, sc, activation) : e.warp_end(tr, c);
    }
    return out;
  }

  bool bound(Scope& scope, Walk& walk, Index t, const Memo* reader) {
    if (t == scope.root || (reader && reader->track == t)) return false;
    const auto& clips = e.tracks[t].clips;
    const auto time = e.grid.frame_start(walk.at.at);
    const auto it = scope.versions.find(t);
    if (std::none_of(clips.begin(), clips.end(), [&](const auto& c) { return c.start <= time; })) {
      // If it is also read later, that use may require an explicit
      // binding. It must still be valid now; Base here is implicit.
      if (it == scope.versions.end() || it->second.kind == Kind::Base) return false;
    } else {
      if (it == scope.versions.end()) throw Refusal{"missing binding for input track " + std::to_string(t)};
      scope.reached.insert(t);
    }
    const Version& v = it->second;
    if (v.kind == Kind::Base) return false;
    try {
      const auto at = producing_cut(t, scope.at.at, walk.at, v);
      walk.pins.emplace(t, pin(t, v, at));
    } catch (const Refusal& error) {
      throw Refusal{"track " + std::to_string(t) + " consumed at frame " + std::to_string(walk.at.at) +
                    " of the cut at frame " + std::to_string(scope.at.at) + ": " + error.why, error.code};
    }
    return true;
  }

  void follow(Scope& scope, Walk& walk, Positions pending, const Memo* reader = nullptr) {
    auto read = [&](Index r) {
      const auto& deps = dependencies(key_of(e.read_entries[r]));
      pending.insert(deps.begin(), deps.end());
    };
    while (!pending.empty()) {
      const auto pos = *pending.begin();
      pending.erase(pending.begin());
      if (!walk.steps.insert(pos).second) continue;
      const auto s = e.order_of[pos];
      if (s < 0) continue;
      const auto& step = e.order[std::size_t(s)];
      const auto track = step.kind == EvalStep::Kind::Property
                           ? e.nodes[step.node].track[std::size_t(step.property)] : -1;
      if (track < 0) {
        if (step.kind == EvalStep::Kind::Geometry) {
          const auto geometry = e.nodes[step.node].track[std::size_t(S::PropertyId::Geometry)];
          auto version = scope.versions.find(Index(geometry));
          if (geometry >= 0 && version != scope.versions.end() && version->second.kind != Kind::Base &&
              version->second.clip == ~0u) continue;  // the pin supplies these point expressions
        }
        for (Index r : step.reads) read(r);
        continue;
      }
      const Index t = Index(track);
      if (bound(scope, walk, t, reader)) continue;
      const auto selected = require_unambiguous(t, walk.at, reader);
      if (selected != kBase && clip(selected).end > e.grid.frame_start(walk.at.at)) available(selected, walk.at.at);
      if (e.clip_graph) {
        std::vector<Index> edges;
        e.clip_graph->in_force(t, walk.at, reader, &walk.needs, edges, nullptr);
        for (Index r : edges) read(r);
      }
    }
  }

  Walk memo_walk(Scope& scope, const Memo& m) {
    const auto& g = *e.clip_graph;
    const auto& tr = g.tracks()[m.track];
    const auto& c = tr.clips[m.clip];
    const auto plan = g.plan(m, &scope.at);
    Walk walk{plan.leave, {}, plan.needs, {}};
    Positions pending;
    auto reads = [&](const auto& edges) {
      for (Index r : edges) {
        const auto& deps = dependencies(key_of(e.read_entries[r]));
        pending.insert(deps.begin(), deps.end());
      }
    };
    switch (m.kind) {
      case Memo::Kind::Start:
        if (c.pred < 0) {
          reads(tr.base_live);
          if (tr.base_step >= 0) pending.insert(Index(tr.base_step));
        }
        break;
      case Memo::Kind::End:
        available({m.track, m.clip}, walk.at.at);
        if (c.kind != S::ClipContent::Spring) reads(c.live);
        break;
      case Memo::Kind::Capture:
        reads(c.captured);
        if (c.kind == S::ClipContent::WarpClip) {
          // The captured points are this node's source (not its subtree)
          // and placement in its embedding. The geometry itself runs once,
          // with the reader excluded, inside make_captures.
          const auto& graph = g.steps();
          const auto pos = graph.position[step_index(tr.node, EvalStep::Kind::Geometry)];
          const auto& geometry = graph.order[pos];
          reads(geometry.reads);
          std::map<Index, std::size_t> expression;
          for (Index r : geometry.reads)
            for (Index dep : graph.read_steps[r]) ++expression[dep];
          for (Index dep : graph.waits[pos]) {
            auto it = expression.find(dep);
            if (it != expression.end()) {
              if (--it->second == 0) expression.erase(it);
            } else if (graph.order[dep].kind != EvalStep::Kind::Transform) {
              pending.insert(dep);
            }
          }
          const auto& placement = dependencies({tr.node, S::ReadChannel::World, S::PropertyId::Translation,
                                                0, warp_frame[tr.node]});
          pending.insert(placement.begin(), placement.end());
          // On a card or under a view group the warp stops at its
          // embedding, but a curve still samples with the linear part
          // of the transform above it (reads.cpp, each_source).
          if (e.nodes[tr.node].curve && warp_frame[tr.node] != kWorldFrame) {
            const auto& stretch = dependencies({tr.node, S::ReadChannel::World});
            for (Index dep : stretch) {
              const auto& step = graph.order[dep];
              if (step.kind != EvalStep::Kind::Property || step.property != S::PropertyId::Translation)
                pending.insert(dep);
            }
          }
        }
        break;
    }
    follow(scope, walk, std::move(pending), &m);
    return walk;
  }

  Activation execute(const Walk& walk, const Memo* reader = nullptr) {
    const auto& at = walk.at;
    live.reset(e, at.at);
    Activation activation;
    if (!at.shows) {
      activation.before = live.scene->time;
      activation.steps = at.steps;
      if (at.self && reader) activation.self = &clip({reader->track, reader->clip});
      if (!at.starts.empty()) activation.admitted = cut.admitted;
    }
    for (Index pos : walk.steps) {
      const auto s = e.order_of[pos];
      if (s < 0) continue;
      const auto& step = e.order[std::size_t(s)];
      const bool geometry = step.kind == EvalStep::Kind::Geometry;
      const auto property = geometry ? S::PropertyId::Geometry : step.property;
      const auto t = e.nodes[step.node].track[std::size_t(property)];
      auto pin = walk.pins.find(Index(t));
      if (pin == walk.pins.end() || !(geometry || step.kind == EvalStep::Kind::Property)) {
        run(live, pos, activation);
        continue;
      }
      const auto& p = pin->second;
      live.ran.push_back(Index(s));
      if (geometry) {
        // Select the producing warp at its own instant. Only its local
        // points are pinned: run_geometry still applies current trim, dash
        // and placement in precisely the usual order.
        std::vector<const ClipEval*> admitted;
        for (Pair id : p.at.starts) admitted.push_back(&clip(id));
        std::sort(admitted.begin(), admitted.end(), std::less<>{});
        const auto time = e.grid.frame_start(p.at.at);
        const auto a = p.at.shows ? Activation{} : Activation{time, nullptr, p.at.steps, admitted};
        std::vector<std::tuple<Index, double, char>> saved;
        for (auto [r, value] : p.raw) {
          saved.emplace_back(r, live.scene->reads[r], live.scene->has_read[r]);
          live.scene->reads[r] = value;
          live.scene->has_read[r] = 1;
        }
        cut.pinned_warp = &p.warp;
        e.run_step(*live.scene, std::size_t(s), time, a);
        cut.pinned_warp = nullptr;
        for (auto [r, value, present] : saved) {
          live.scene->reads[r] = value;
          live.scene->has_read[r] = present;
        }
      } else if (property != S::PropertyId::Geometry) {
        live.scene->nodes[step.node].properties[std::size_t(property)] = p.value;
      }
    }
    return activation;
  }

  double mixed(const ReadKey& root, Scope scope) {
    Walk outer{scope.at, {}, {}, {}};
    Positions pending = dependencies(root);
    if (root.property == S::PropertyId::Geometry && producer(root, scope.at) == kBase) {
      const auto& graph = e.clip_graph->steps();
      const auto& geometry = graph.order[graph.position[step_index(root.node, EvalStep::Kind::Geometry)]];
      for (Index r : geometry.reads) {
        const auto& deps = dependencies(key_of(e.read_entries[r]));
        pending.insert(deps.begin(), deps.end());
      }
    }
    follow(scope, outer, std::move(pending));
    // Plan and validate the complete graph, including private memo inputs,
    // before touching any once-flag. The memo stack is not a C++ call stack.
    struct Visit { Memo memo; bool finish; };
    std::vector<Visit> todo;
    auto push = [&](const auto& needs) {
      for (const auto& m : needs) todo.push_back({m, false});
    };
    using Key = std::tuple<Index, Index, Memo::Kind>;
    std::map<Key, Walk> plans;
    std::set<Key> done;
    std::vector<Memo> seeds, order;
    push(outer.needs);
    while (!todo.empty()) {
      const auto [m, finish] = todo.back();
      todo.pop_back();
      const auto& c = clip({m.track, m.clip});
      const Key key{m.track, m.clip, m.kind};
      if (!c.memo || done.contains(key)) continue;
      if (finish) {
        done.insert(key);
        order.push_back(m);
        continue;
      }
      if (plans.contains(key)) throw Refusal{"cycle through " + name({m.track, m.clip})};
      if (m.kind == Memo::Kind::Start && c.store >= 0) {
        seeds.push_back(m);  // unmarked sample zero is always ordinary AD7
        done.insert(key);
        continue;
      }
      auto it = plans.emplace(key, memo_walk(scope, m)).first;
      todo.push_back({m, true});
      push(it->second.needs);
    }
    canonical(scope);
    // Nested Recorded materialisations have all returned. Reuse the
    // workspace for this scope, executing each memo's own dependency plan.
    begin(scope.at);
    prepare_seeds(seeds);
    for (const Memo& m : order) {
      const auto& walk = plans.at({m.track, m.clip, m.kind});
      cut.activation = execute(walk, &m);
      cut.prepared = live.scene.get();
      dirty.emplace_back(m.track, m.clip);
      e.make(m);
      cut.prepared = nullptr;
    }
    const auto activation = execute(outer);
    if (root.channel == S::ReadChannel::Property && root.property == S::PropertyId::Geometry) return 0;
    const auto value = e.read_value({root.node, root.channel, root.property, root.component, false, root.frame},
                                    *live.scene, activation);
    if (!std::isfinite(value) || e.step_defect.set) throw Refusal{"unavailable or non-finite mixed operand"};
    return value;
  }

  double evaluate(std::int64_t k, const ReadKey& r, std::string_view tag, QuerySelector selector) {
    if (const auto why = selector_mismatch(tag, selector)) throw Refusal{*why};
    if (!declared_state(tag) && !selector) throw Refusal{"unknown state tag", &ir::code("STEP_REPLY_INVALID")};
    if (k < 0 || k > e.duration) throw Refusal{"frame outside the package"};
    if (const auto why = read_entry_invalid(comp, r.node, r.channel, r.property, r.component, r.frame))
      throw Refusal{*why, &ir::code("STEP_REPLY_INVALID")};
    const auto* tracker = comp.nodes()->Get(r.node)->kind_as_Tracker();
    if ((tracker && tracker->heartbeat()) || read_rule(comp, r.node, r.channel, r.property, r.frame) != ReadRule::Fine)
      throw Refusal{"the requested read cannot be declared"};
    if (inputs && inputs->carries({r.node, r.channel, r.property, r.frame}))
      throw Refusal{"the read depends on a runtime input", &ir::code("RUNTIME_INPUT_IN_BAKED_SINK")};
    e.query_framed_box.clear();
    const bool box = r.channel == S::ReadChannel::AnchorBox || r.channel == S::ReadChannel::PointsBox;
    if ((!source.masked.empty() && (box ? source.box_masked : source.masked)[r.node]) ||
        trails.of({r.node, r.channel, r.property, r.frame}))
      throw Refusal{"the read reaches a bake unavailable at the step stage", &ir::code("BAKE_INPUT_UNAVAILABLE")};
    if (box && r.frame != kWorldFrame) e.mark_query_framed_box(r.node);
    Selector s;
    Bytes bytes;
    if (selector) {
      s = Decoder{*selector}.decode();
      validate_starts(k, s.starts);
      if (s.versions.empty()) {
        if (s.starts.empty()) throw Refusal{"no starts admitted; use capture"};
        if (s.starts.size() == start_count.at(k)) throw Refusal{"all starts admitted; use shown"};
      }
      bytes.assign(selector->begin(), selector->end());
    }
    if (!asked.emplace(encode_read(r), tag, std::move(bytes)).second)
      throw Refusal{"identical query twice in one call", &ir::code("STEP_REPLY_INVALID")};
    if (selector && !s.versions.empty()) return mixed(r, {{k, false, false, false, s.starts}, s.versions, {}});
    if (tag == "shown_before" && k == 0) throw Refusal{"no frame before 0", &ir::code("STEP_EXTERNAL_REFUSED")};
    return materialise(r, {k - (tag == "shown_before"), tag == "left", false,
                           tag == "shown" || tag == "shown_before", s.starts});
  }
};

BuildQueries::BuildQueries(const SceneEvaluator& evaluator) : impl_(std::make_unique<Impl>(evaluator)) {}
BuildQueries::~BuildQueries() = default;
void BuildQueries::open_call() { impl_->asked.clear(); }

std::optional<double> BuildQueries::query(std::int64_t k, const ReadKey& read, std::string_view tag,
                                          QuerySelector selector, ir::Diagnostics& d) {
  try {
    const double v = impl_->evaluate(k, read, tag, selector);
    if (!std::isfinite(v) || impl_->e.step_defect.set) throw Refusal{"unavailable or non-finite value"};
    return v;
  } catch (const Refusal& why) {
    const auto node = read.node < impl_->e.nodes.size() ? step_stage::node_name(impl_->comp, read.node)
                                                       : "node " + std::to_string(read.node);
    d.add(*why.code, "frame " + std::to_string(k) + ", " + node + " (" + std::string(tag) + "): " + why.why);
    return {};
  }
}

}  // namespace palladion::eval
