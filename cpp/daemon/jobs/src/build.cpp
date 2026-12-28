#include <chrono>
#include "palladion/daemon/jobs/build.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/curve/shape_key.h"
#include "palladion/daemon/core/font_files.h"
#include "palladion/daemon/core/item_outline.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/sent_light_kept.h"
#include "palladion/eval/stand_ins.h"
#include "palladion_typeset.h"
#include "bakes.h"
#include "shader_stage.h"
#include "typeset_call.h"

namespace palladion::daemon::jobs {

namespace S = palladion::schema;

namespace {
std::atomic<std::uint64_t> g_typeset_calls{0};
// The same count, per thread: every call is made from the job's own thread (the stages run on
// it; the library's threads work inside one call), so a job reads its own count here.
thread_local std::uint64_t t_typeset_calls = 0;
}  // namespace

namespace detail {

namespace {
std::int32_t library_call(const PldTsRequest* requests, std::size_t count, PldTsResults** out) {
  return pld_typeset_batch(requests, count, out);
}
std::atomic<TypesetCall> g_call{&library_call};
std::atomic<TypesetRunning> g_running{&pld_typeset_running};
thread_local const std::function<void(std::string)>* t_hang_report = nullptr;

std::chrono::duration<double> call_limit(std::size_t count) {
  // Taken only as a whole: "1m" is not one second.
  if (const char* s = std::getenv("PALLADION_TYPESET_LIMIT")) {
    char* end = nullptr;
    if (const double v = std::strtod(s, &end); end != s && *end == '\0' && v > 0 && v < 1e6)
      return std::chrono::duration<double>(v);
  }
  return std::chrono::seconds(60) * double((count + 63) / 64);
}

// Watches one call from a thread of its own. The limit is the library's time for the call, so it runs from when
// one of its requests is first being set: until then they wait for the threads every call shares. The requests belong to the caller, whose finish() waits
// for that thread, so nothing outlives them: a call that never returns keeps them.
class CallWatch {
 public:
  CallWatch(const PldTsRequest* requests, std::size_t count, const RequestName& name,
            const std::function<void(std::string)>& report)
      : requests_(requests), count_(count), name_(name), report_(report), thread_([this] { watch(); }) {}
  ~CallWatch() { finish(); }

  // The call has returned. True when it was reported first: the job has then been answered for.
  bool finish() {
    {
      const std::lock_guard lock(m_);
      returned_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    return reported_;
  }

 private:
  static constexpr std::chrono::milliseconds kAsk{20};  // between two looks at whether it is being set

  void watch() {
    const std::chrono::duration<double> limit = call_limit(count_);
    {
      std::unique_lock lock(m_);
      const auto returned = [&] { return returned_; };
      while (g_running.load()(requests_, nullptr, 0) == 0)
        if (cv_.wait_for(lock, std::min<std::chrono::duration<double>>(kAsk, limit), returned)) return;
      if (cv_.wait_for(lock, limit, returned)) return;
      reported_ = true;  // decided here: a return from now on is too late (finish)
    }
    report_(message(limit));
  }

  std::string message(std::chrono::duration<double> limit) const {
    std::array<std::uint32_t, 3> setting{};
    const std::size_t n = g_running.load()(requests_, setting.data(), setting.size());
    char seconds[32];
    std::snprintf(seconds, sizeof seconds, "%g", limit.count());
    std::string s = std::string("typesetting did not end within ") + seconds +
                    " s (PALLADION_TYPESET_LIMIT), and only stopping the daemon ends it. ";
    if (n == 0) return s + "It was given " + std::to_string(count_) + " requests, the first " + describe(0);
    s += "It was setting ";
    for (std::size_t i = 0; i < std::min(n, setting.size()); ++i) s += (i ? "; " : "") + describe(setting[i]);
    return n > setting.size() ? s + "; and " + std::to_string(n - setting.size()) + " more" : s;
  }

  std::string describe(std::size_t i) const {
    const PldTsRequest& r = requests_[i];
    std::string s = name_ ? name_(i) : r.kind == PLD_TS_LAYOUT ? "a layout tree of " + std::to_string(r.node_count) + " nodes" : "";
    const std::string_view source(r.source.ptr ? r.source.ptr : "", r.source.len);
    if (source.empty()) return s;
    std::size_t end = std::min<std::size_t>(source.size(), 120);
    while (end < source.size() && end > 0 && (static_cast<unsigned char>(source[end]) & 0xC0) == 0x80) --end;  // a whole character
    return s + (s.empty() ? "" : " ") + std::string(source.substr(0, end)) + (end < source.size() ? "..." : "");
  }

  const PldTsRequest* const requests_;
  const std::size_t count_;
  const RequestName& name_;
  const std::function<void(std::string)>& report_;
  std::mutex m_;
  std::condition_variable cv_;
  bool returned_ = false;
  bool reported_ = false;
  std::thread thread_;  // last: it reads the members above
};
}  // namespace

std::int32_t typeset(const PldTsRequest* requests, std::size_t count, PldTsResults** out, const RequestName& name) {
  g_typeset_calls.fetch_add(1, std::memory_order_relaxed);
  ++t_typeset_calls;
  if (!t_hang_report || count == 0) return g_call.load()(requests, count, out);
  CallWatch watch(requests, count, name, *t_hang_report);
  const std::int32_t status = g_call.load()(requests, count, out);
  // Its client has been told that the job failed: it goes no further, and publishes nothing.
  if (watch.finish()) throw std::runtime_error("typesetting ended after it was reported as not ending");
  return status;
}

HangReport::HangReport(const std::function<void(std::string)>* report) : before_(t_hang_report) { t_hang_report = report; }
HangReport::~HangReport() { t_hang_report = before_; }

void set_typeset_call(TypesetCall call, TypesetRunning running) {
  g_call = call ? call : &library_call;
  g_running = running ? running : &pld_typeset_running;
}

const ir::DiagnosticCode& code_of(std::int32_t status) {
  switch (status) {
    case PLD_TS_ERR_CONVERT: return ir::code("TYPESET_CONVERT");
    case PLD_TS_ERR_COMPILE: return ir::code("TYPESET_COMPILE");
    case PLD_TS_ERR_LIMIT: return ir::code("TYPESET_LIMIT");
    case PLD_TS_ERR_GLYPH: return ir::code("TYPESET_GLYPH");
    case PLD_TS_ERR_INTERNAL: return ir::code("TYPESET_INTERNAL");
    default: return ir::code("TYPESET_INVALID");
  }
}

const char* status_name(std::int32_t status) {
  switch (status) {
    case PLD_TS_ERR_INVALID: return "PLD_TS_ERR_INVALID";
    case PLD_TS_ERR_CONVERT: return "PLD_TS_ERR_CONVERT";
    case PLD_TS_ERR_COMPILE: return "PLD_TS_ERR_COMPILE";
    case PLD_TS_ERR_LIMIT: return "PLD_TS_ERR_LIMIT";
    case PLD_TS_ERR_GLYPH: return "PLD_TS_ERR_GLYPH";
    case PLD_TS_ERR_INTERNAL: return "PLD_TS_ERR_INTERNAL";
    case PLD_TS_ERR_VERSION: return "PLD_TS_ERR_VERSION: the linked library's ABI version or request size is not this program's";
    default: return "PLD_TS_ERR";
  }
}

}  // namespace detail

namespace {

using detail::Arena;
using detail::code_of;
using detail::status_name;
using detail::typeset;

// What one Text or Equation node asks of the library, copied out of the package (object()
// invalidates the view the strings point into).
struct Job {
  std::uint32_t node = 0;
  std::uint64_t node_id = 0;
  std::string file;
  std::uint32_t line = 0;
  std::string type_name;
  std::uint32_t kind = PLD_TS_TEXT;  // the library kind: PLD_TS_TEXT, PLD_TS_MATH or PLD_TS_TEX
  std::string source, font;
  std::string environment;               // PLD_TS_TEX
  std::vector<std::uint32_t> markers;    // PLD_TS_TEX
  std::string invalid;  // why the stage refuses the equation's fields before any call, or empty
  std::uint32_t weight = 400;
  bool italic = false;
  double size = 1;  // frame units per em
  bool tex_engine = false;
  bool items = false;  // declares Glyph children: its items go into the package (C3 AD9)
};

// Node `i`'s job, or nothing for a node that is not a Text or an Equation. `items` is whether it
// declares Glyph children.
std::optional<Job> job_of(const S::Node& n, std::uint32_t i, bool items) {
  const S::TextStyle* style = nullptr;
  Job j;
  if (const S::Equation* e = n.kind_as_Equation()) {
    // All of the request is the equation's: its mode, source, environment and markers.
    j.source = e->source() ? e->source()->str() : "";
    style = e->style();
    j.tex_engine = e->engine() == S::TexEngine::Tex;
    if (e->environment()) j.environment = e->environment()->str();
    if (e->markers()) j.markers.assign(e->markers()->begin(), e->markers()->end());
    switch (e->mode()) {
      case S::EquationMode::Math:
        j.kind = PLD_TS_MATH;
        if (!j.environment.empty() || !j.markers.empty())
          j.invalid = "an Equation in Math mode states an environment or markers, which only a TexParagraph reads";
        break;
      case S::EquationMode::TexParagraph:
        j.kind = PLD_TS_TEX;
        break;
      default:
        j.kind = PLD_TS_MATH;
        j.invalid = "its mode " + std::to_string(unsigned(e->mode())) + " is no EquationMode this build knows";
        break;
    }
  } else if (const S::Text* t = n.kind_as_Text()) {
    j.source = t->source() ? t->source()->str() : "";
    style = t->style();
  } else {
    return std::nullopt;
  }
  j.node = i;
  j.items = items;
  j.node_id = n.id();
  j.type_name = n.type_name() ? n.type_name()->str() : "node";
  if (const S::Provenance* p = n.provenance()) {
    j.file = p->file() ? p->file()->str() : "";
    j.line = p->line();
  }
  if (style) {
    j.font = style->font_family() ? style->font_family()->str() : "";
    j.weight = style->weight();
    j.italic = style->italic();
    j.size = style->font_size();
  }
  return j;
}

// Per node, whether it has a Glyph child: one pass over the nodes.
std::vector<bool> glyph_parents(const flatbuffers::Vector<flatbuffers::Offset<S::Node>>& nodes) {
  std::vector<bool> declares(nodes.size(), false);
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (const S::Node* n = nodes.Get(i); n->kind_type() == S::NodeKind::Glyph && n->parent() >= 0)
      declares[std::uint32_t(n->parent())] = true;  // validate_stage: parents come first
  return declares;
}

// Whether the stage sends the library a request for `j` (it refuses the rest before the call).
bool requested(const Job& j) { return !j.tex_engine && j.invalid.empty() && j.size > 0 && std::isfinite(j.size); }

// The stage's request for `j`, pointing into `j`'s strings and markers.
PldTsRequest request_of(const Job& j) {
  PldTsRequest r{};
  r.kind = j.kind;
  r.source = {j.source.data(), j.source.size()};
  if (j.kind == PLD_TS_TEXT) {
    r.flags = j.italic ? PLD_TS_TEXT_ITALIC : 0;
    r.font = {j.font.data(), j.font.size()};
    r.weight = j.weight;
  } else if (j.kind == PLD_TS_TEX) {
    r.environment = {j.environment.data(), j.environment.size()};
    r.markers = j.markers.data();
    r.marker_count = j.markers.size();
  }
  return r;
}

ir::Diagnostic& note(ir::Diagnostics& d, const ir::DiagnosticCode& c, const Job& j, std::string message) {
  ir::Diagnostic& x = d.add(c, j.type_name + " (node " + std::to_string(j.node) + "): " + std::move(message));
  x.node_id = j.node_id;
  x.file = j.file;
  x.line = j.line;
  return x;
}

// One node's items as TypesetResult.items, in the library's emission order (the order the keys'
// ordinals count in): each item's own outline as a resource (item_outline, shared by every item
// of the batch that draws the same outline), placed by its transform scaled to frame units.
// Every item names an outline of the batch (result_of checks this first).
void items(ir::PackageBuild& build, const PldTsResults& arena, const PldTsContent& content, double size,
           std::map<std::uint32_t, std::uint32_t>& resource_of, std::vector<S::TypesetItem>& out) {
  std::vector<std::array<std::uint32_t, 2>> ranges;
  for (std::size_t i = 0; i < content.item_count; ++i)
    ranges.push_back({content.items[i].source_start, content.items[i].source_end});
  const std::vector<eval::GlyphKey> keys = eval::item_keys(ranges);
  for (std::size_t i = 0; i < content.item_count; ++i) {
    const PldTsItem& it = content.items[i];
    auto [slot, fresh] = resource_of.try_emplace(it.outline, 0);
    if (fresh) slot->second = build.add_resource(daemon::item_outline(arena, it));
    std::array<double, 6> m;
    for (std::size_t k = 0; k < 6; ++k) m[k] = size * double(it.transform[k]);
    out.emplace_back(S::ResourceRef(slot->second), flatbuffers::span<const double, 6>(m.data(), 6), it.source_start,
                     it.source_end, keys[i].ordinal, it.flags);
  }
}

// Preserve the same tight Bézier extrema as the SDK's structure query. The
// outline's control box can be larger. Publish only with a successful batch.
void remember_ink(ir::PackageBuild& build, const Job& j, const PldTsContent& content, double units) {
  if (!j.items) return;
  auto& ink = build.glyph_ink[j.node];
  ink.resize(content.item_count);
  for (std::size_t i = 0; i < content.item_count; ++i)
    for (std::size_t k = 0; k < 4; ++k) ink[i][k] = units * double(content.items[i].ink[k]);
}

// One node's outlines in frame units: each item's outline through its transform (em, y up),
// scaled by the font size. Every item names an outline of the batch (result_of checks this first).
std::vector<std::uint8_t> outlines(const PldTsResults& arena, const PldTsContent& content, double size) {
  std::vector<std::uint8_t> verbs;
  std::vector<double> points;
  for (std::size_t i = 0; i < content.item_count; ++i) {
    const PldTsItem& item = content.items[i];
    const PldTsOutline& o = arena.outlines[item.outline];
    const float* t = item.transform;
    for (std::uint32_t v = 0; v < o.verb_count; ++v) verbs.push_back(arena.verbs[o.first_verb + v]);
    for (std::uint32_t p = 0; p < o.point_count; ++p) {
      const double x = arena.points[2 * (o.first_point + p)];
      const double y = arena.points[2 * (o.first_point + p) + 1];
      points.push_back(size * (double(t[0]) * x + double(t[2]) * y + double(t[4])));
      points.push_back(size * (double(t[1]) * x + double(t[3]) * y + double(t[5])));
    }
  }
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::CreatePathDataDirect(fbb, &verbs, &points));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

// What the stage writes for `j` had the library returned `content`: `units` frame units per
// unit of `content` (the font size for a content set alone). Null, with TYPESET_INTERNAL naming
// the node, for an item that names no outline of `arena`: checked for every item before any
// resource is added, with or without Glyph children, so a refusal leaves `build` as it was.
std::unique_ptr<S::TypesetResultT> result_of(ir::PackageBuild& build, const Job& j, const PldTsResults& arena,
                                             const PldTsContent& content, double units,
                                             std::map<std::uint32_t, std::uint32_t>& resource_of,
                                             ir::Diagnostics& diagnostics) {
  for (std::size_t i = 0; i < content.item_count; ++i)
    if (content.items[i].outline >= arena.outline_count) {
      note(diagnostics, ir::code("TYPESET_INTERNAL"), j,
           "the typesetting library returned an item that names no outline");
      return nullptr;
    }
  auto t = std::make_unique<S::TypesetResultT>();
  t->node = j.node;
  t->outlines = std::make_unique<S::ResourceRef>(build.add_resource(outlines(arena, content, units)));
  t->width = units * double(content.width);
  t->height = units * double(content.height);
  t->depth = units * double(content.depth);
  if (j.items) items(build, arena, content, units, resource_of, t->items);
  return t;
}

}  // namespace

namespace detail {

TypesetAsk::TypesetAsk(const TypesetAsk& o)
    : source(o.source), font(o.font), environment(o.environment), markers(o.markers), request(o.request), size(o.size) {
  point();
}

TypesetAsk& TypesetAsk::operator=(const TypesetAsk& o) {
  source = o.source;
  font = o.font;
  environment = o.environment;
  markers = o.markers;
  request = o.request;
  size = o.size;
  point();
  return *this;
}

void TypesetAsk::point() {
  request.source = {source.data(), source.size()};
  if (request.font.len > 0 || request.font.ptr != nullptr) request.font = {font.data(), font.size()};
  if (request.kind == PLD_TS_TEX) {
    request.environment = {environment.data(), environment.size()};
    request.markers = markers.data();
    request.marker_count = markers.size();
  }
}

std::optional<TypesetAsk> typeset_ask(const S::ScenePackage& package, std::uint32_t node) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  if (nodes == nullptr || node >= nodes->size()) return std::nullopt;
  const std::optional<Job> j = job_of(*nodes->Get(node), node, false);
  if (!j || !requested(*j)) return std::nullopt;
  TypesetAsk a;
  a.source = j->source;
  a.font = j->font;
  a.environment = j->environment;
  a.markers = j->markers;
  a.request = request_of(*j);
  a.size = j->size;
  a.point();
  return a;
}

bool rewrite_typeset_results(ir::PackageBuild& build, std::span<const TypesetRewrite> rewrites,
                             ir::Diagnostics& diagnostics) {
  if (rewrites.empty()) return true;  // the package is neither read nor marked changed
  std::vector<Job> jobs;  // copied out of the package: object() below invalidates the view
  jobs.reserve(rewrites.size());
  std::set<std::uint32_t> named;
  {
    const S::ScenePackage& pkg = build.view();
    const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
    const std::vector<bool> declares = nodes ? glyph_parents(*nodes) : std::vector<bool>();
    for (const TypesetRewrite& r : rewrites) {
      std::optional<Job> j;
      if (nodes != nullptr && r.node < nodes->size())
        j = job_of(*nodes->Get(r.node), r.node, declares[r.node]);
      if (!j || !requested(*j)) {
        diagnostics.add(ir::code("TYPESET_INTERNAL"), "node " + std::to_string(r.node) +
                                                          " is not a text the typeset stage sets: its result cannot "
                                                          "be rewritten");
        return false;
      }
      if (!named.insert(r.node).second) {
        note(diagnostics, ir::code("TYPESET_INTERNAL"), *j, "is rewritten twice in one batch");
        return false;
      }
      jobs.push_back(std::move(*j));
    }
  }
  S::ScenePackageT& pkg = build.object();
  std::map<std::uint32_t, std::unique_ptr<S::TypesetResultT>*> slot;
  if (pkg.baked)
    for (auto& r : pkg.baked->typeset)
      if (r && named.contains(r->node)) slot[r->node] = &r;
  for (const Job& j : jobs)
    if (!slot.contains(j.node)) {
      note(diagnostics, ir::code("TYPESET_INTERNAL"), j, "has no typeset result to rewrite");
      return false;
    }
  // Per arena, its outline -> the resource made for it (equal outlines merge again at finish()).
  std::map<const PldTsResults*, std::map<std::uint32_t, std::uint32_t>> resource_of;
  std::vector<std::unique_ptr<S::TypesetResultT>> made;
  made.reserve(jobs.size());
  for (std::size_t i = 0; i < jobs.size(); ++i) {
    const TypesetRewrite& r = rewrites[i];
    made.push_back(result_of(build, jobs[i], *r.arena, *r.content, r.units, resource_of[r.arena], diagnostics));
    if (!made.back()) return false;
  }
  for (std::size_t i = 0; i < jobs.size(); ++i) {
    remember_ink(build, jobs[i], *rewrites[i].content, rewrites[i].units);
    *slot[jobs[i].node] = std::move(made[i]);  // the replaced results' resources stay unreferenced
  }
  return true;
}

}  // namespace detail

std::uint64_t typeset_calls() { return g_typeset_calls.load(std::memory_order_relaxed); }

std::uint64_t typeset_calls_on_this_thread() { return t_typeset_calls; }

bool typeset_stage(ir::PackageBuild& build, ir::Diagnostics& diagnostics, const std::filesystem::path& blobs) {
  std::vector<Job> jobs;
  {
    const S::ScenePackage& pkg = build.view();
    const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
    if (nodes == nullptr) return true;
    const std::vector<bool> declares = glyph_parents(*nodes);
    for (std::uint32_t i = 0; i < nodes->size(); ++i)
      if (std::optional<Job> j = job_of(*nodes->Get(i), i, declares[i])) jobs.push_back(std::move(*j));
  }
  if (jobs.empty()) return true;

  bool ok = true;
  std::vector<PldTsRequest> requests;
  std::vector<std::size_t> sent;  // index into jobs, per request
  for (std::size_t k = 0; k < jobs.size(); ++k) {
    const Job& j = jobs[k];
    if (j.tex_engine) {
      note(diagnostics, ir::code("TYPESET_INVALID"), j,
           "engine=\"tex\" (external TeX, root I1's opt-in) is not built in Phase 1's foundation; use the default "
           "engine");
      ok = false;
      continue;
    }
    if (!j.invalid.empty()) {
      note(diagnostics, ir::code("TYPESET_INVALID"), j, j.invalid);
      ok = false;
      continue;
    }
    if (!(j.size > 0) || !std::isfinite(j.size)) {
      note(diagnostics, ir::code("TYPESET_INVALID"), j, "font_size must be a positive number of frame units");
      ok = false;
      continue;
    }
    if (FontFault fault; !give_font_files(j.font, blobs, fault)) {
      note(diagnostics,
           fault.kind == FontFault::Kind::Missing    ? ir::code("LOCK_BLOB_MISSING")
           : fault.kind == FontFault::Kind::Mismatch ? ir::code("LOCK_BLOB_MISMATCH")
                                                     : ir::code("TYPESET_INVALID"),
           j, std::move(fault.message));
      ok = false;
      continue;
    }
    requests.push_back(request_of(j));
    sent.push_back(k);
  }
  if (!ok) return false;

  Arena arena;
  const std::int32_t status = typeset(requests.data(), requests.size(), &arena.r, [&](std::size_t q) {
    const Job& j = jobs[sent[q]];
    return j.type_name + (j.file.empty() ? "" : " (" + j.file + ":" + std::to_string(j.line) + ")");
  });
  if (status != PLD_TS_OK || arena.r == nullptr || arena.r->result_count != requests.size()) {
    diagnostics.add(ir::code("TYPESET_INTERNAL"),
                    std::string("the typesetting batch failed (") + status_name(status) + ")");
    return false;
  }

  std::vector<std::unique_ptr<S::TypesetResultT>> results;
  std::map<std::uint32_t, std::uint32_t> resource_of;  // the batch's outline -> its resource
  for (std::size_t q = 0; q < requests.size(); ++q) {
    const Job& j = jobs[sent[q]];
    const PldTsResult& r = arena.r->results[q];
    if (r.status != PLD_TS_OK) {
      note(diagnostics, code_of(r.status), j,
           std::string(status_name(r.status)) + ": " + std::string(r.message.ptr ? r.message.ptr : "", r.message.len));
      ok = false;
      continue;
    }
    std::unique_ptr<S::TypesetResultT> t = result_of(build, j, *arena.r, r.content, j.size, resource_of, diagnostics);
    if (!t) {
      ok = false;
      continue;
    }
    results.push_back(std::move(t));
  }
  if (!ok) return false;
  S::ScenePackageT& pkg = build.object();
  if (!pkg.baked) pkg.baked = std::make_unique<S::BakedT>();
  for (std::size_t q = 0; q < requests.size(); ++q) {
    const Job& j = jobs[sent[q]];
    remember_ink(build, j, arena.r->results[q].content, j.size);
  }
  pkg.baked->typeset = std::move(results);
  return true;
}

// ------------------------------------------------------------------ glyphs

bool glyph_stage(ir::PackageBuild& build, ir::Diagnostics& diagnostics) {
  struct Parent {
    std::vector<std::uint32_t> glyphs;  // its Glyph children, in node order
    std::vector<eval::GlyphDecl> declared;
  };
  std::map<std::uint32_t, Parent> parents;
  std::vector<std::pair<std::uint32_t, std::vector<std::uint32_t>>> bound;  // (glyph node, item per choice)
  bool ok = true;
  {
    const S::ScenePackage& pkg = build.view();
    const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
    if (nodes == nullptr) return true;
    for (std::uint32_t i = 0; i < nodes->size(); ++i)
      if (const S::Glyph* g = nodes->Get(i)->kind_as_Glyph(); g && nodes->Get(i)->parent() >= 0) {
        Parent& p = parents[std::uint32_t(nodes->Get(i)->parent())];
        p.glyphs.push_back(i);
        eval::GlyphDecl& decl = p.declared.emplace_back();
        decl.key = {g->source_start(), g->source_end(), g->ordinal()};
        if (g->alternates())  // C3 AD9: further items the glyph may draw, each its own key
          for (const S::GlyphAlt* a : *g->alternates())
            decl.alternates.push_back({a->source_start(), a->source_end(), a->ordinal()});
      }
    if (parents.empty()) return true;
    const eval::TypesetIndex typeset(pkg);
    for (const auto& [parent, p] : parents) {
      const S::Node* n = nodes->Get(parent);
      const std::string name = (n->type_name() ? n->type_name()->str() : std::string("node")) + " (node " +
                               std::to_string(parent) + ")";
      std::vector<eval::GlyphKey> keys;
      if (const S::TypesetResult* r = typeset.of(parent); r && r->items())
        for (const S::TypesetItem* it : *r->items()) keys.push_back({it->source_start(), it->source_end(), it->ordinal()});
      ir::Diagnostics why;
      auto items = eval::bind_glyphs(p.declared, keys, eval::GlyphBinding::Declared, name, why);
      if (!items) {
        // The binding names the typeset node; the report carries its id and source line.
        for (const ir::Diagnostic& x : why.items()) {
          ir::Diagnostic& y = diagnostics.add(*x.code, x.message);
          y.node_id = n->id();
          if (const S::Provenance* pv = n->provenance()) {
            y.file = pv->file() ? pv->file()->str() : "";
            y.line = pv->line();
          }
        }
        ok = false;
        continue;
      }
      for (std::size_t k = 0; k < p.glyphs.size(); ++k) bound.emplace_back(p.glyphs[k], std::move((*items)[k]));
    }
  }
  if (!ok) return false;
  auto& nodes = build.object().composition->nodes;
  for (const auto& [glyph, items] : bound) {
    S::GlyphT& g = *nodes[glyph]->kind.AsGlyph();
    g.item = items[0];
    for (std::size_t c = 1; c < items.size(); ++c) {
      const S::GlyphAlt& a = g.alternates[c - 1];
      g.alternates[c - 1] = S::GlyphAlt(a.source_start(), a.source_end(), a.ordinal(), items[c]);
    }
  }
  return true;
}

// ------------------------------------------------------------------ blobs

std::filesystem::path blob_path(const std::filesystem::path& root, const std::string& id) {
  const std::string hex = id.substr(id.find(':') + 1);
  return root / "sha256" / hex.substr(0, 2) / hex;
}

std::vector<BlobEntry> list_blobs(const schema::ScenePackage& package, const std::filesystem::path& root) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::vector<BlobEntry> out;
  const auto* blobs = package.blobs();
  if (!blobs) return out;
  for (const auto* b : *blobs) {
    BlobEntry e;
    e.id = "sha256:";
    for (const std::uint8_t x : *b->digest()->bytes()) {
      e.id += kHex[x >> 4];
      e.id += kHex[x & 15];
    }
    e.size = b->size();
    if (b->role()) e.role = b->role()->str();
    if (b->name()) e.name = b->name()->str();
    if (!root.empty()) {
      std::error_code ec;
      const std::filesystem::path p = blob_path(root, e.id);
      if (std::filesystem::is_regular_file(p, ec)) {
        e.present = true;
        e.stored = std::filesystem::file_size(p, ec);
      }
    }
    out.push_back(std::move(e));
  }
  return out;
}

namespace {

std::atomic<std::uint64_t> g_blob_hashes{0};
std::atomic<std::int64_t> g_blob_clock_offset{0};

// C6-D8's memo: the digest this process computed for a blob file, by what fstat says of the
// file. Sound because a blob is never modified in place and is replaced only by rename: other
// bytes at a path are another inode, or a new change time, which nothing can set back.
struct FileTime {
  std::int64_t sec = 0, nsec = 0;  // since the epoch, as the file system states it
  auto operator<=>(const FileTime&) const = default;
};

struct FileKey {
  std::uint64_t dev = 0, ino = 0, size = 0;
  FileTime mtime, ctime;
  auto operator<=>(const FileKey&) const = default;
};

FileKey key_of(const struct stat& st) {
  const auto time = [](const struct timespec& t) { return FileTime{std::int64_t(t.tv_sec), std::int64_t(t.tv_nsec)}; };
#ifdef __APPLE__
  return {std::uint64_t(st.st_dev), std::uint64_t(st.st_ino), std::uint64_t(st.st_size), time(st.st_mtimespec),
          time(st.st_ctimespec)};
#else
  return {std::uint64_t(st.st_dev), std::uint64_t(st.st_ino), std::uint64_t(st.st_size), time(st.st_mtim),
          time(st.st_ctim)};
#endif
}

// A digest is remembered only for a file whose times are both this much older than the start
// of its hash (git's racy-clean rule: a write in the same tick of a coarse clock as the hash
// would leave the key unchanged), and whose change time has a non-zero nanosecond part: where
// the file system records whole seconds, a backward clock step can repeat a change time on a
// reused inode, so nothing there is remembered. The memo is emptied when it reaches its cap.
constexpr std::int64_t kRacyMargin = 1'000'000'000;
constexpr std::size_t kMemoCap = 16384;

std::mutex g_memo_mutex;
std::map<FileKey, std::array<std::uint8_t, 32>> g_memo;  // guarded by g_memo_mutex

// The SHA-256 of the file at `path`, read through a read-only mapping (the store's files are
// immutable: C6 writes each under a temporary name and renames it in), or nothing with the
// reason in `error`. `size` is the length of the bytes hashed (fstat of the same descriptor), so
// a size check against it and the digest describe one file. A file whose key the memo holds is
// not read: its remembered digest is returned, to be compared with the id like any other.
std::optional<std::string> file_sha256_hex(const std::filesystem::path& path, std::uint64_t& size,
                                           std::string& error) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    error = std::strerror(errno);
    return std::nullopt;
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0) {
    error = std::strerror(errno);
    ::close(fd);
    return std::nullopt;
  }
  const std::size_t n = std::size_t(st.st_size);
  size = std::uint64_t(st.st_size);
  const FileKey key = key_of(st);
  {
    const std::lock_guard lock(g_memo_mutex);
    if (const auto it = g_memo.find(key); it != g_memo.end()) {
      ::close(fd);
      return curve::to_hex(it->second);
    }
  }
  // The latest time a file may carry to be remembered: the margin before the hash starts.
  const std::int64_t latest =
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch())
          .count() +
      g_blob_clock_offset.load(std::memory_order_relaxed) - kRacyMargin;
  FileTime before{latest / 1'000'000'000, latest % 1'000'000'000};
  if (before.nsec < 0) before = {before.sec - 1, before.nsec + 1'000'000'000};
  void* map = nullptr;
  if (n != 0) {
    map = ::mmap(nullptr, n, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map == MAP_FAILED) {
      error = std::strerror(errno);
      ::close(fd);
      return std::nullopt;
    }
  }
  g_blob_hashes.fetch_add(1, std::memory_order_relaxed);
  const auto digest = curve::sha256(std::span(static_cast<const std::uint8_t*>(map), n));
  if (map) ::munmap(map, n);
  // Remembered only when the file was old enough and did not change while it was hashed.
  struct stat after {};
  const bool unchanged = ::fstat(fd, &after) == 0 && key_of(after) == key;
  ::close(fd);
  if (unchanged && key.ctime.nsec != 0 && key.mtime < before && key.ctime < before) {
    const std::lock_guard lock(g_memo_mutex);
    if (g_memo.size() >= kMemoCap) g_memo.clear();
    g_memo.emplace(key, digest);
  }
  return curve::to_hex(digest);
}

}  // namespace

std::uint64_t blob_hashes() { return g_blob_hashes.load(std::memory_order_relaxed); }

void detail::set_blob_clock_offset(std::chrono::nanoseconds offset) {
  const std::lock_guard lock(g_memo_mutex);
  g_blob_clock_offset.store(offset.count(), std::memory_order_relaxed);
  g_memo.clear();
}

namespace {
class StoredBlobs final : public ir::Blobs {
 public:
  explicit StoredBlobs(std::filesystem::path root) : root_(std::move(root)) {}
  Held open(const ir::Hash& sha256, bool whole) const override {
    const std::string hex = sha256.hex();
    const auto refuse = [&](const std::string& what) { throw std::runtime_error("LOCK_BLOB_MISSING: blob sha256:" + hex + " " + what); };
    if (root_.empty()) refuse("is read by a frame, and the job was given no blob store");
    const std::filesystem::path path = blob_path(root_, "sha256:" + hex);
    if (whole) {
      std::uint64_t size = 0;
      std::string error;
      const auto is = file_sha256_hex(path, size, error);
      if (!is) refuse("could not be read from the store at " + root_.string() + ": " + error);
      if (*is != hex) refuse("in the store at " + root_.string() + " hashes to sha256:" + *is + ", not to its id");
    }
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) refuse("is not in the store at " + root_.string());
    struct stat st {};
    void* map = MAP_FAILED;
    if (::fstat(fd, &st) == 0 && st.st_size > 0) map = ::mmap(nullptr, std::size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (map == MAP_FAILED) refuse("could not be read from the store at " + root_.string());
    const std::size_t n = std::size_t(st.st_size);
    return {{static_cast<const std::uint8_t*>(map), n}, std::shared_ptr<const void>(map, [n](const void* p) { ::munmap(const_cast<void*>(p), n); })};
  }

 private:
  const std::filesystem::path root_;
};
}  // namespace

std::shared_ptr<const ir::Blobs> blobs_at(const std::filesystem::path& root) { return std::make_shared<const StoredBlobs>(root); }

bool blob_stage(ir::PackageBuild& build, const std::filesystem::path& root, ir::Diagnostics& d) {
  bool ok = true;
  for (const BlobEntry& e : list_blobs(build.view(), root)) {
    const std::string what = e.id + (e.role.empty() ? "" : " (" + e.role + (e.name.empty() ? "" : " \"" + e.name + "\"") + ")");
    if (root.empty()) {
      d.add(ir::code("LOCK_BLOB_MISSING"), "the package names blob " + what +
                                                 " and the build was given no blob root: the client sends one "
                                                 "(--blob-root, else $PALLADION_BLOB_ROOT, else "
                                                 "$PALLADION_HOME/blobs, C6's rule)");
      ok = false;
    } else if (!e.present) {
      d.add(ir::code("LOCK_BLOB_MISSING"),
            "the package names blob " + what + ", which is not in the blob store at " + root.string());
      ok = false;
    } else if (e.size != 0 && e.stored != e.size) {
      d.add(ir::code("LOCK_BLOB_MISMATCH"), "blob " + what + " is " + std::to_string(e.stored) +
                                                " bytes in the store at " + root.string() + ", and the package says " +
                                                std::to_string(e.size));
      ok = false;
    } else if (e.role == "shape" || e.role == "field" || e.role == "picture") {
      // A film may name some ten thousand of these and 100 GB: each is hashed when a frame first reads it (blobs_at).
    } else {
      // C6-D8: the daemon checks every named blob's digest when it closes the package, so a
      // corrupt blob of the right size is not packaged under the id it no longer hashes to.
      const std::filesystem::path path = blob_path(root, e.id);
      std::string error;
      std::uint64_t hashed = 0;
      const std::optional<std::string> hex = file_sha256_hex(path, hashed, error);
      if (!hex) {
        d.add(ir::code("LOCK_BLOB_MISMATCH"), "blob " + what + " could not be read from the store at " +
                                                  root.string() + " to check its digest: " + error);
        ok = false;
      } else if (e.size != 0 && hashed != e.size) {  // replaced since it was listed
        d.add(ir::code("LOCK_BLOB_MISMATCH"), "blob " + what + " is " + std::to_string(hashed) +
                                                  " bytes in the store at " + root.string() + ", and the package says " +
                                                  std::to_string(e.size));
        ok = false;
      } else if ("sha256:" + *hex != e.id) {
        d.add(ir::code("LOCK_BLOB_MISMATCH"), "blob " + what + " in the store at " + root.string() +
                                                  " hashes to sha256:" + *hex + ", not to its id");
        ok = false;
      }
    }
  }
  return ok;
}

eval::KeptSentLight& kept_sent_light() {
  static auto* const kept = new eval::KeptSentLight;  // jobs may still run as the process ends
  return *kept;
}
eval::KeptStandIns& kept_stand_ins() {
  static auto* const kept = new eval::KeptStandIns;
  return *kept;
}

std::optional<ir::BuiltPackage> build_package(std::span<const std::uint8_t> wire, ir::Diagnostics& d,
                                              const BuildOptions& options) {
  // Each stage timed when asked (the edit loop's phases); the stages and their order are FD3's.
  auto timed = [&](const char* name, auto&& stage) {
    const auto t0 = std::chrono::steady_clock::now();
    auto ok = stage();
    if (options.stage_seconds)
      options.stage_seconds->emplace_back(
          name, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    return ok;
  };
  std::optional<ir::PackageBuild> build = timed("from_wire", [&] { return ir::PackageBuild::from_wire(wire, d); });
  if (!build) return std::nullopt;
  if (!timed("validate", [&] { return ir::validate_stage(*build, d); })) return std::nullopt;
  detail::ShaderStage shaders(*build);  // compiled beside the stages below, which read nothing of it but for the light
  if (!timed("typeset", [&] { return typeset_stage(*build, d, options.blob_root); })) return std::nullopt;
  if (!timed("glyph", [&] { return glyph_stage(*build, d); })) return std::nullopt;
  if (!timed("solve", [&] { return ir::solve_stage(*build, d); })) return std::nullopt;
  if (!timed("resolve", [&] { return ir::resolve_stage(*build, d); })) return std::nullopt;
  if (!timed("layout", [&] { return layout_stage(*build, d); })) return std::nullopt;
  if (!timed("bake", [&] { return ir::moving_stage(*build, d, options.threads); })) return std::nullopt;
  if (!timed("bakes", [&] { return detail::bakes_stage(*build, options.blob_root, d, options.bakes); })) return std::nullopt;
  if (!timed("shaders", [&] { return shaders.write(*build, d); })) return std::nullopt;
  const std::shared_ptr<const ir::Blobs> blobs = options.blob_root.empty() ? nullptr : blobs_at(options.blob_root);
  const auto says = shaders.says();
  if (!timed("light", [&] { return ir::light_stage(*build, d, {options.threads, blobs.get(), options.kept_light, says.get(), shaders.answers(), options.kept_stands}); })) return std::nullopt;
  if (!timed("blob", [&] { return blob_stage(*build, options.blob_root, d); })) return std::nullopt;
  if (!timed("entity", [&] { return ir::entity_stage(*build, d); })) return std::nullopt;
  std::optional<ir::BuiltPackage> built = timed("finish", [&] { return build->finish(d); });
  if (built && !timed("shader check", [&] { return shaders.check(*built, d); })) return std::nullopt;
  return built;
}

}  // namespace palladion::daemon::jobs
