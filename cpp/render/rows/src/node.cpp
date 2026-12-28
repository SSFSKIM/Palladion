#include <algorithm>
#include <bit>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>

#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/package/node.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/rows.h"
#include "palladion/render/exprnodes/kernels.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/shaders/pld_rows_shaders.h"

namespace palladion::render::rows {
namespace {

using namespace graph;
using eval::kNone;
using Of = eval::RowPlan::Value::Of;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using exprnodes::kFold;
constexpr U kThreads = 64;
constexpr U kConstant = 8;  // rows.slang's

// rows.slang's.
struct Mix {
  Bytes x = 0, y = 0, x_rate = 0, y_rate = 0, x_places = 0, y_places = 0, numbers = 0;
  float add[3]{};
  float share = 0, seconds = 0;
  U first = 0, rows = 0, width = 0, kind = 0, at = 0;
};
static_assert(sizeof(Mix) == 96);
struct Places {
  U place = kNone, turn = kNone, size = kNone, shown = kNone, which = kNone, itself = kNone;
  U sizes = 0, children = 0, rows = 0, units = 0, matrices = 0, whichs = 0;
};
static_assert(sizeof(Places) == 48);
struct Keep {
  U first = 0, from = 0, to = 0, words = 0;
};
struct Push {
  Bytes records = 0, values = 0, out = 0;
  U base = 0, end = 0, first = 0, count = 0;
};
static_assert(sizeof(Push) == shaders::push::rows::gPass::size);

U groups(Bytes n) { return U((n + kThreads - 1) / kThreads); }

/// A node's work laid out: its records without the addresses, and how many units each pass has.
struct Prepared {
  struct Stored {
    Mix mix;
    const eval::RowTable* table;
    const eval::RowPlan::Value* value;
    eval::RowTable::Moment moment;
    bool mixed;
  };
  std::vector<Stored> mixes;
  struct Formula {
    const Package::Kernel* kernel;
    U after;
    exprnodes::Record record;  // its leaves and constants by their words in the stream
    U value;                   // whose it is, among the plan's
  };
  std::vector<Formula> formulas;  // by what stands before them, then by structure
  std::vector<U> levels;          // where in `formulas` each level begins, and the end
  std::optional<Places> places;
  std::vector<Keep> keeps;
  std::vector<Bytes> units;       // of each pass: the mix, the levels, the last
  std::vector<U> stream;          // what the passes read of the CPU: the formulas' records, their leaves and constants, the last pass's records
  Bytes last = 0;                 // where those are, in words
  Bytes values = 0;               // the words of all values
  Layout out;
  std::string error;
};

template <class T>
void put(std::vector<U>& words, const T& t) {
  static_assert(sizeof t % 4 == 0);
  const std::size_t at = words.size();
  words.resize(at + sizeof t / 4);
  std::memcpy(words.data() + at, &t, sizeof t);
}

Prepared prepare(const eval::RowWork& w, const Package& package, U levels) {
  Prepared p;
  const eval::RowPlan& plan = w.ask->plan;
  p.out = layout_of(w);
  p.units.assign(levels + 2, 0);
  const auto& placing = w.ask->placing;
  // A stored place that is also read by formulas stands twice: as it is, and from where it is counted.
  const U place = placing ? placing->place : w.ask->counted == kNone ? kNone : plan.wanted[w.ask->counted];
  const bool counted = place != kNone && (placing ? placing->origin : w.ask->origin) != std::array<double, 3>{};
  std::vector<U> at;
  Bytes words = 0;
  const auto region = [&](const eval::RowPlan::Value& v) { return std::exchange(words, words + Bytes(w.steps) * v.rows * v.width); };
  std::vector<Bytes> places;
  for (const auto& v : plan.values) places.push_back(region(v));
  const Bytes relative = counted ? region(plan.values[place]) : 0;
  p.values = words;
  if (words > UINT32_MAX || p.out.words > UINT32_MAX) {
    p.error = "engine.rows: " + std::to_string(std::max(words, p.out.words)) + " values for all rows at all steps, over 2^32";
    return p;
  }
  for (const Bytes b : places) at.push_back(U(b));

  const auto stored = [&](const eval::RowPlan::Value& v, U to, bool absolute) {
    const eval::RowTable& t = *w.tables->table(v.table);
    for (U s = 0; s < w.steps; ++s) {
      Prepared::Stored x{{}, &t, &v, w.moment(s, v.table), false};
      x.mixed = v.of == Of::Stored && t.sampled(v.column) && x.moment.share > 0 && v.kind != schema::ColumnKind::Whole;
      if (absolute && v.of == Of::Stored)
        for (int k = 0; k < 3; ++k) x.mix.add[k] = float(t.origin(v.column)[k]);
      x.mix.share = float(x.moment.share), x.mix.seconds = float(t.seconds());
      x.mix.first = U(p.units[0]), x.mix.rows = v.rows, x.mix.width = v.width, x.mix.kind = U(v.kind) | (v.of == Of::Stored && !t.sampled(v.column) ? kConstant : 0);
      x.mix.at = to + s * v.rows * v.width;
      p.units[0] += groups(v.rows);
      p.mixes.push_back(x);
    }
  };
  std::vector<std::pair<const eval::RowPlan::Value*, U>> leaves;  // of each formula, where its leaves begin at a step
  U leaf_stride = 0;
  for (const auto& v : plan.values) leaves.emplace_back(&v, leaf_stride), leaf_stride += U(v.leaves.size());
  for (U k = 0; k < plan.values.size(); ++k) {
    const auto& v = plan.values[k];
    if (v.of == Of::Formula) {
      const Package::Kernel* kernel = package.find(v.name);
      if (!kernel || !kernel->lowered) {
        p.error = kernel ? kernel->error : "engine.rows: a formula of a table was not lowered when the package opened";
        return p;
      }
      if (v.after >= levels) throw std::logic_error("engine.rows: more formulas one behind the other than the package has");
      exprnodes::Record r;
      r.job[expr::kRowsCount] = v.rows;
      if (v.fields) r.textures = v.fields->first, r.job[expr::abi::kJobTextureStride] = plan.textures;
      r.job[expr::kRowsLeafStride] = w.steps > 1 ? leaf_stride : 0;
      r.job[expr::kRowsOut] = at[k], r.job[expr::kRowsOutStride] = v.rows * v.width;
      r.job[expr::kRowsTurn] = v.kind == schema::ColumnKind::Turn;
      if (v.itself != kNone)
        r.job[expr::kRowsHere] = 1, r.job[expr::kRowsItself] = at[v.itself], r.job[expr::kRowsItselfStride] = plan.values[v.itself].rows;
      r.main = groups(v.rows);
      p.formulas.push_back({kernel, v.after, r, k});
      continue;
    }
    stored(v, at[k], true);
  }
  if (counted) stored(plan.values[place], U(relative), false);

  std::ranges::stable_sort(p.formulas, {}, [](const Prepared::Formula& f) { return std::pair(f.after, f.kernel->structure); });
  for (U level = 0, k = 0; level <= levels; ++level) {
    p.levels.push_back(k);
    for (; k < p.formulas.size() && p.formulas[k].after == level; ++k) {
      p.formulas[k].record.first[0] = U(p.units[1 + level]);
      p.units[1 + level] += Bytes(p.formulas[k].record.main) * w.steps;
    }
  }
  p.stream.resize(p.formulas.size() * (sizeof(exprnodes::Record) / 4));
  const U leaves_at = U(p.stream.size());
  for (const float f : w.leaves) p.stream.push_back(std::bit_cast<U>(f));
  std::map<const std::vector<U>*, U> samples;  // of the functions that the formulas read: where each lies in the stream, once
  struct Header {
    U at, from;  // the word that says where its samples are, and that from which it counts them
    const std::vector<U>* of;
  };
  std::vector<Header> headers;
  for (std::size_t f = 0; f < p.formulas.size(); ++f) {
    exprnodes::Record& r = p.formulas[f].record;
    const auto& v = plan.values[p.formulas[f].value];
    r.leaves = leaves_at + leaves[std::size_t(&v - plan.values.data())].second;
    r.aux = U(p.stream.size());
    const Package::Kernel& kernel = *p.formulas[f].kernel;
    p.stream.insert(p.stream.end(), kernel.constants.begin(), kernel.constants.end());
    for (std::size_t c = 0; c < kernel.functions.size(); ++c)
      headers.push_back({U(r.aux + kernel.headers + expr::kColumnHeader * c), r.aux, kernel.functions[c].get()});
    for (const auto& u : v.uses) {
      const auto& of = plan.values[u.value];
      put(p.stream, expr::Use{at[u.value] + u.component, of.rows * of.width, of.width, of.rows});
    }
    std::memcpy(p.stream.data() + f * (sizeof r / 4), &r, sizeof r);
  }
  for (const Header& h : headers) {
    const auto [at, first] = samples.try_emplace(h.of, U(p.stream.size()));
    if (first) p.stream.insert(p.stream.end(), h.of->begin(), h.of->end());
    p.stream[h.at] = at->second - h.from;
  }
  p.last = p.stream.size();
  if (placing) {
    const auto word = [&](U v) { return v == kNone ? kNone : at[v]; };
    Places x{counted ? U(relative) : word(placing->place), word(placing->turn), word(placing->size), word(placing->shown), word(placing->which),
             word(placing->itself)};
    x.sizes = placing->size == kNone ? 0 : plan.values[placing->size].width, x.children = placing->children;
    x.rows = p.out.rows, x.units = groups(p.out.rows), x.matrices = U(p.out.matrices), x.whichs = U(p.out.which);
    p.units.back() = Bytes(x.units) * w.steps;
    p.places = x;
    put(p.stream, x);
  } else {
    for (std::size_t k = 0; k < plan.wanted.size(); ++k) {
      const auto& v = plan.values[plan.wanted[k]];
      const Keep x{U(p.units.back()), counted && k == w.ask->counted ? U(relative) : at[plan.wanted[k]], U(p.out.kept[k]), U(Bytes(w.steps) * v.rows * v.width)};
      p.units.back() += groups(x.words);
      p.keeps.push_back(x);
      put(p.stream, x);
    }
  }
  if (p.stream.empty()) p.stream.push_back(0);
  return p;
}

const FrameData& frame_data(const void* frame) {
  const auto& data = regions::FrameContext::from(frame).producers.rows;
  if (!data) throw std::invalid_argument("the frame context holds no data of tables (rows::FrameData)");
  return *data;
}
const eval::RowWork& work_of(const void* frame, const Node& node) {
  const eval::RowWork* w = frame_data(frame).find(node.params[0].hash);
  if (!w) throw std::invalid_argument("engine.rows: the frame asks for no rows of hash " + node.params[0].hash.hex());
  return *w;
}

enum Slot : U { Input, Values, Table, Textures };
enum Pipe : U { MixPipe, PlacePipe, KeepPipe, Kernels };
std::string axis(U pass) { return "rows." + std::to_string(pass); }

struct Impl {
  U levels = 0;
  // Structure -> its place among the kernels' pipelines. A film's shots share one list of these, and each numbers its own package's.
  std::map<ir::Hash, U> kernel_of;
};

Fragment plan(const Impl& im, const NodeShape& shape) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"input", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values"}, {"stored", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  using Fs = Cost::Fs;
  // Provisional: a pass's fixed term and a workgroup's are engine.expr_surface's (exprnodes/cost.cpp), whose evaluation the
  // formulas' is; what is stored reads two samples a row, which a figure of the same size covers.
  const auto pass = [&](std::string name, U at, std::vector<UseTemplate> uses, U dispatches) {
    PassTemplate p;
    p.name = std::move(name);
    p.uses = std::move(uses);
    Cost c;
    c.fixed = Fs::fs(25'000'000'000), c.unit = Fs::fs(24'000'000), c.dispatches = std::max<U>(1, dispatches);
    p.cost = c;
    p.cut = CutAxis{axis(at), 1, std::nullopt};
    f.passes.push_back(std::move(p));
  };
  constexpr U cs = gpu::kStageCompute;
  pass("rows.mix", 0, {{SlotRef::own(Table), Read, cs}, {SlotRef::own(Values), Write, cs}}, 1);
  f.passes.back().table = Table;
  const bool textured = shape.param("textured")->u;
  if (textured) f.slots.push_back({"textures", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  for (U k = 0; k < im.levels; ++k) {
    pass("rows.formula." + std::to_string(k), 1 + k, {{SlotRef::own(Input), Read, cs}, {SlotRef::own(Values), ReadWrite, cs}}, U(im.kernel_of.size()));
    if (textured) {
      auto& p = f.passes.back();
      p.table = Textures;
      p.uses.push_back({SlotRef::own(Textures), Read, cs});
      for (std::size_t t = 0; t < shape.inputs[0].size(); ++t) p.uses.push_back({SlotRef::input(0, std::int32_t(t)), Read, cs});
    }
  }
  pass("rows.place", 1 + im.levels, {{SlotRef::own(Input), Read, cs}, {SlotRef::own(Values), Read, cs}, {SlotRef::output(Port::Main), Write, cs}}, 1);
  return f;
}

// The graph inputs in order of first use, also the order of their handles at record.
std::vector<ir::Hash> made_of(const eval::RowWork& w, graph::GraphBuilder* b = nullptr, std::vector<graph::Input>* inputs = nullptr) {
  std::vector<ir::Hash> made;
  if (w.textures)
    for (const auto& t : *w.textures)
      if (t.field && std::ranges::find(made, t.field->hash) == made.end()) {
        made.push_back(t.field->hash);
        if (b) inputs->push_back(graph::made_texture(*b, t));
      }
  return made;
}

Sizes sizes(const SizeContext& c, const Impl& im) {
  Sizes s;
  try {
    const FrameData& fd = frame_data(c.frame);
    if (!fd.package) throw std::invalid_argument("engine.rows: the frame's data holds no opened package");
    const auto& w = work_of(c.frame, *c.nodes.front());
    const Prepared p = prepare(w, *fd.package, im.levels);
    s.error = p.error;
    for (const auto& f : p.formulas)
      if (s.error.empty() && !im.kernel_of.contains(f.kernel->lowered->structure))
        s.error = "engine.rows: no kernel of structure " + f.kernel->lowered->structure.hex() + " was made for the scene";
    const Bytes limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    if (const Bytes most = 4 * std::max(p.values, p.out.words); s.error.empty() && most > limit)
      s.error = "engine.rows: the values of all rows need " + std::to_string(most) + " bytes as one buffer; the device binds at most " + std::to_string(limit);
    if (!s.error.empty()) return s;
    // A pass that has nothing to do is one unit that does nothing.
    for (U k = 0; k < p.units.size(); ++k) s.counts.push_back({axis(k), std::max<Bytes>(1, p.units[k]), std::nullopt});
    s.slots = {4 * p.stream.size(), std::max<Bytes>(4, 4 * p.values), std::max<Bytes>(sizeof(Mix), p.mixes.size() * sizeof(Mix))};
    if (w.textures) s.slots.push_back(8 * w.textures->size());
    if (bool(c.nodes.front()->params[1].u) != bool(w.textures) || c.nodes.front()->inputs.at(0).size() != made_of(w).size())
      s.error = "engine.rows: the graph and the frame disagree on the fields of a table";
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}

void record(RecordContext& c, const Impl& im) {
  const FrameData& fd = frame_data(c.frame);
  const auto& w = work_of(c.frame, *c.nodes.front());
  const Prepared p = prepare(w, *fd.package, im.levels);
  const U pass = c.template_index;
  const Bytes begin = c.chunk.end ? c.chunk.begin : 0, end = std::min(p.units[pass], c.chunk.end ? c.chunk.end : p.units[pass]);
  Bytes textures = 0;
  gpu::PassEncoder* e = pass && pass <= im.levels && w.textures ? exprnodes::open_fields(c, *w.textures, made_of(w), textures) : c.open();
  if (!e) return;
  const auto send = [&](gpu::Pipeline* pipe, const auto& push, Bytes units) {
    if (units) e->dispatch(pipe, &push, sizeof push, U(std::min<Bytes>(units, kFold)), U((units + kFold - 1) / kFold));
  };
  if (pass == 0) {
    const Bytes values = e->address(c.uses[1][0]);
    std::span<const std::uint64_t> pins;  // addresses, by place
    const bool reads = std::ranges::any_of(p.mixes, [](const auto& m) { return m.value->of != Of::Row || !m.table->all_there(m.moment.k); });
    if (reads) pins = fd.residents->set()->pin(c);
    const auto row = c.table(*e);
    if (row.bytes.empty() || (reads && pins.empty())) return;  // the recording is refused
    std::size_t to = 0;
    for (const Prepared::Stored& s : p.mixes) {
      Mix m = s.mix;
      const Residents& r = *fd.residents;
      const U k = s.moment.k;
      if (!s.table->all_there(k)) m.x_places = pins[r.places(*s.table, k)];
      if (s.value->of == Of::Number) m.numbers = pins[r.numbers(*s.table)];
      if (s.value->of == Of::Stored) m.x = pins[r.part(*s.table, s.value->column, k)];
      if (s.mixed) {
        m.y = pins[r.part(*s.table, s.value->column, k + 1)];
        if (!s.table->all_there(k + 1)) m.y_places = pins[r.places(*s.table, k + 1)];
        if (const U rate = s.table->rate(s.value->column); rate != kNone)
          m.x_rate = pins[r.part(*s.table, rate, k)], m.y_rate = pins[r.part(*s.table, rate, k + 1)];
      }
      std::memcpy(row.bytes.data() + to, &m, sizeof m);
      to += sizeof m;
    }
    if (begin < end) send(c.pipelines[MixPipe], Push{row.address, values, 0, U(begin), U(end), 0, U(p.mixes.size())}, end - begin);
  } else if (pass <= im.levels) {
    const Bytes in = e->address(c.uses[0][0]), values = e->address(c.uses[1][0]);
    for (U k = p.levels[pass - 1]; k < p.levels[pass];) {  // the formulas of one kernel together
      U to = k;
      while (to < p.levels[pass] && p.formulas[to].kernel->structure == p.formulas[k].kernel->structure) ++to;
      const Bytes from = std::max<Bytes>(begin, p.formulas[k].record.first[0]);
      const Bytes until = std::min<Bytes>(end, to < p.levels[pass] ? p.formulas[to].record.first[0] : p.units[pass]);
      if (from < until) send(c.pipelines[Kernels + im.kernel_of.at(p.formulas[k].kernel->lowered->structure)], exprnodes::ExprPush{.job = in, .leaves = in, .aux = in, .uv = values, .out = values, .textures = textures, .unit_base = U(from), .unit_end = U(until), .first = k, .count = to - k}, until - from);
      k = to;
    }
  } else if (begin < end) {
    const Bytes in = e->address(c.uses[0][0]) + 4 * p.last;
    send(c.pipelines[p.places ? PlacePipe : KeepPipe],
         Push{in, e->address(c.uses[1][0]), e->address(c.uses[2][0]), U(begin), U(end), 0, U(p.keeps.size())}, end - begin);
  }
  e->end();
}

}  // namespace

graph::NodeRef add(graph::GraphBuilder& b, const eval::RowWork& w) { return graph::rows_node(b, w); }

void register_kind(Registry& r) {
  NodeKind k;
  k.id = kKind;
  k.stage = Stage::Data;
  k.conversion = Conversion::None;
  k.scene_form = SceneForm::None;
  ParamDecl rows;
  rows.name = "rows";
  rows.type = ParamType::Hash;
  ParamDecl textured;
  textured.name = "textured", textured.type = ParamType::Bool, textured.shape = textured.derived = true;
  k.params = {rows, textured};
  PortDecl fields;
  fields.name = "fields", fields.list = fields.derived = true;  // RowWork::hash already holds the textures
  k.inputs = {fields};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  k.ids = false;
  k.reuse = Reuse::Shared;
  k.stochastic = false;
  k.frame_cache = false;
  ensure_form(r);
  std::string error;
  if (!r.add_kind(std::move(k), &error)) throw std::logic_error("rows: " + error);
}

std::size_t add_rows(Registry& r, std::shared_ptr<const Package> package) {
  if (!package) throw std::logic_error("rows: the implementation needs its package");
  const auto fixed = shaders::rows();
  Implementation i;
  i.kind = kKind;
  i.id = kImplementation;
  i.group = kGroup;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  package::ensure_texel_forms(r);
  i.forms = {kForm, "", {package::texel_forms()}};
  i.exec.modules = {fixed};
  i.exec.pipelines = {gpu::ComputePipelineDesc{fixed, "rowsMix", "rows.mix"}, gpu::ComputePipelineDesc{fixed, "rowsPlace", "rows.place"},
                      gpu::ComputePipelineDesc{fixed, "rowsKeep", "rows.keep"}};
  Impl im{package->levels(), {}};
  for (const auto& lowered : package->structures()) {
    im.kernel_of.emplace(lowered->structure, U(im.kernel_of.size()));
    const auto m = exprnodes::kernel_module(*lowered, exprnodes::production_emit_options());
    i.exec.modules.push_back(m);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{m, expr::kKernelEntry, m->id});
  }
  i.exec.plan = [im](std::span<const NodeShape> s, const PlanContext&) { return plan(im, s[0]); };
  i.exec.plan_reads = "levels " + std::to_string(im.levels);
  i.exec.sizes = [im](const SizeContext& c) { return sizes(c, im); };
  i.exec.outputs = [](const SizeContext& c) {
    // What `sizes` refuses is laid out at one record, so that its refusal is the one it names.
    const FrameData& fd = frame_data(c.frame);
    const eval::RowWork* w = fd.find(c.nodes.front()->params[0].hash);
    return std::vector<std::vector<std::uint64_t>>{{w ? std::max<Bytes>(4, 4 * layout_of(*w).words) : 4}};
  };
  i.exec.cpu = [im](const CpuContext& c) {
    const FrameData& fd = frame_data(c.frame);
    const Prepared p = prepare(work_of(c.frame, *c.nodes.front()), *fd.package, im.levels);
    std::memcpy(c.stream[Input].data(), p.stream.data(), 4 * p.stream.size());
  };
  i.exec.record = [im](RecordContext& c) { record(c, im); };
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::logic_error("rows: " + error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kKind, cls, {kGroup}, &error)) throw std::logic_error("rows: " + error);
  return package->structures().size();
}

}  // namespace palladion::render::rows
