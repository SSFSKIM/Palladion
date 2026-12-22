#include "evidence.h"
#include "frame_admit.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>

#include "pushes.h"

namespace palladion::graph::check {

SpirvReading read_spirv(std::span<const std::uint8_t> bytes) {
  SpirvReading r;
  if (bytes.size() < 20 || bytes.size() % 4) return r;
  std::vector<std::uint32_t> w(bytes.size() / 4);
  std::memcpy(w.data(), bytes.data(), bytes.size());
  if (w[0] != 0x07230203u) return r;
  r.valid = true;
  constexpr std::uint32_t kExtInstImport = 11, kExtInst = 12, kDecorate = 71, kFAdd = 129, kFSub = 131, kFMul = 133,
                          kVectorTimesScalar = 142, kNoContraction = 42, kGlslFma = 50;
  std::set<std::uint32_t> glsl, marked, arithmetic, fma;
  for (std::size_t i = 5; i < w.size();) {
    const std::uint32_t n = w[i] >> 16, op = w[i] & 0xFFFFu;
    if (n == 0 || i + n > w.size()) break;
    if (op == kExtInstImport && n >= 3) {
      const char* name = reinterpret_cast<const char*>(&w[i + 2]);
      if (std::strncmp(name, "GLSL.std.450", (n - 2) * 4) == 0) glsl.insert(w[i + 1]);
    } else if (op == kDecorate && n >= 3 && w[i + 2] == kNoContraction) {
      marked.insert(w[i + 1]);
    } else if ((op == kFAdd || op == kFSub || op == kFMul || op == kVectorTimesScalar) && n >= 3) {
      arithmetic.insert(w[i + 2]);
    } else if (op == kExtInst && n >= 5 && glsl.count(w[i + 3]) && w[i + 4] == kGlslFma) {
      fma.insert(w[i + 2]);
    }
    i += n;
  }
  r.arithmetic = std::uint32_t(arithmetic.size());
  r.fma = std::uint32_t(fma.size());
  for (std::uint32_t id : arithmetic) r.marked += marked.count(id) ? 1u : 0u;
  return r;
}

std::string fma_form(bool metal) { return metal ? "metal fma" : "fma (undecorated)"; }

Reading classify(std::span<const ProbeTriple> triples, std::span<const std::uint32_t> words) {
  Reading out;
  std::size_t once = 0, twice = 0;
  for (std::size_t i = 0; i < triples.size(); ++i) {
    const ProbeTriple& t = triples[i];
    const std::uint32_t got = i < words.size() ? words[i] : 0;
    if (i < words.size() && got == t.once) {
      ++once;
    } else if (i < words.size() && got == t.twice) {
      ++twice;
    } else {
      char line[200];
      std::snprintf(line, sizeof line, "triple %zu (%a, %a, %a): %s 0x%08x, fused 0x%08x, twice-rounded 0x%08x", i,
                    double(t.a), double(t.b), double(t.c), i < words.size() ? "word" : "no word", got, t.once, t.twice);
      out.first = line;
      out.rounding = Rounding::Neither;
      return out;
    }
  }
  out.rounding = once == triples.size() ? Rounding::Once : twice == triples.size() ? Rounding::Twice : Rounding::Mixed;
  return out;
}

const char* rounding_name(Rounding r) {
  switch (r) {
    case Rounding::Once: return "single rounding";
    case Rounding::Twice: return "two roundings";
    case Rounding::Mixed: return "mixed (some triples fused, some twice-rounded)";
    case Rounding::Neither: return "neither word";
  }
  return "?";
}

namespace {

std::uint32_t bits(float f) { return std::bit_cast<std::uint32_t>(f); }
float from_bits(std::uint32_t w) { return std::bit_cast<float>(w); }

/// One column of a probe's words: a*b+c (0) or fma (1).
std::vector<std::uint32_t> column(std::span<const std::uint32_t> w, int c) {
  std::vector<std::uint32_t> out;
  for (std::size_t i = 0; 2 * i + 1 < w.size(); ++i) out.push_back(w[2 * i + std::size_t(c)]);
  return out;
}

std::string said(const Reading& r) {
  return r.rounding == Rounding::Neither ? std::string(rounding_name(r.rounding)) + ": " + r.first
                                         : std::string(rounding_name(r.rounding));
}

}  // namespace

std::string record_head(const std::string& what, const std::string& executor, const std::string& device_class) {
  return "graph-check " + what + ", " + executor + " (" + device_class + "): ";
}

std::string pin_evidence(const std::string& executor, const std::string& device_class, bool metal,
                         std::span<const std::uint32_t> pinned, std::span<const std::uint32_t> free) {
  const auto& t = probe_triples();
  const Reading pinned_mad = classify(t, column(pinned, 0)), pinned_fma = classify(t, column(pinned, 1));
  const Reading free_mad = classify(t, column(free, 0)), free_fma = classify(t, column(free, 1));
  const std::string head = record_head("pin evidence", executor, device_class);
  const std::string fma = fma_form(metal);
  std::string s;
  s += head + "pinned a*b+c: " +
       (pinned_mad.rounding == Rounding::Twice ? std::string("the twice-rounded word, as pinned")
                                               : "NOT the twice-rounded word (" + said(pinned_mad) + ")") +
       "; words " + hex_words(column(pinned, 0)) + "\n";
  s += head + "unmarked a*b+c (the unpinned build): " +
       (free_mad.rounding == Rounding::Once    ? std::string("this driver contracts it (single rounding)")
        : free_mad.rounding == Rounding::Twice ? std::string("this driver does not contract it (two roundings)")
                                               : said(free_mad)) +
       "; words " + hex_words(column(free, 0)) + "\n";
  s += head + fma + " in the pinned build: " + said(pinned_fma) + "; words " + hex_words(column(pinned, 1)) + "\n";
  s += head + fma + " in the unpinned build: " + said(free_fma) + "; words " + hex_words(column(free, 1)) + "\n";
  return s;
}

// ---- The store probes ----------------------------------------------------------------------------------------------

namespace {

/// The binary16 unit in the last place at a value exactly representable in binary16 and normal there.
double half_ulp(double v) {
  int e = 0;
  std::frexp(v == 0 ? 1.0 : v, &e);  // |v| = m * 2^e, m in [0.5, 1)
  return std::ldexp(1.0, e - 1 - 10);
}

/// What each direction makes of `v` in binary16 (normal values only: the probe's are near 1).
struct HalfNeighbours {
  double toward_zero, away;
  bool tie, toward_zero_even;
  bool nearer_toward_zero;
};
HalfNeighbours neighbours(float v) {
  const double x = v, m = std::fabs(x);
  const double tz = double(round_half_toward_zero(float(m)));
  const double up = tz == m ? tz : tz + half_ulp(tz);
  HalfNeighbours n;
  n.toward_zero = std::copysign(tz, x);
  n.away = std::copysign(up, x);
  n.tie = up - m == m - tz;
  n.nearer_toward_zero = m - tz < up - m;
  n.toward_zero_even = std::fmod(tz / half_ulp(tz), 2.0) == 0;
  return n;
}

constexpr std::array<const char*, 6> kHalfDirections{"nearest even", "nearest, ties away", "toward zero",
                                                     "away from zero", "toward -inf", "toward +inf"};

double half_by(float v, std::size_t dir) {
  const HalfNeighbours n = neighbours(v);
  const bool neg = v < 0;
  switch (dir) {
    case 0: return n.tie ? (n.toward_zero_even ? n.toward_zero : n.away) : n.nearer_toward_zero ? n.toward_zero : n.away;
    case 1: return n.tie ? n.away : n.nearer_toward_zero ? n.toward_zero : n.away;
    case 2: return n.toward_zero;
    case 3: return n.away;
    case 4: return neg ? n.away : n.toward_zero;
    default: return neg ? n.toward_zero : n.away;
  }
}

}  // namespace

std::string hex_words(std::span<const std::uint32_t> w) {
  std::string s;
  char b[12];
  for (std::size_t i = 0; i < w.size(); ++i) {
    std::snprintf(b, sizeof b, "%s%08x", i ? " " : "", w[i]);
    s += b;
  }
  return s;
}

const StoreValues& store_values() {
  static const StoreValues v = [] {
    StoreValues r{};
    const float h[4] = {1.0f + std::ldexp(1.0f, -11), 1.0f + 3.0f * std::ldexp(1.0f, -11), 1.0f + std::ldexp(1.0f, -12),
                        1.0f + 3.0f * std::ldexp(1.0f, -12)};
    for (int i = 0; i < 4; ++i) r.half[std::size_t(i)] = h[i], r.half[std::size_t(i) + 4] = -h[i];
    for (int k = 0; k < 2; ++k) {
      const double c = 100 + k;
      const float mid = float((c + 0.5) / 255.0);
      // No binary32 value is the half-way point; the two around it, by which side `mid` fell on.
      const bool below = double(mid) * 255.0 < c + 0.5;
      const float lo = below ? mid : std::nextafter(mid, 0.0f), hi = below ? std::nextafter(mid, 1.0f) : mid;
      const std::size_t at = std::size_t(4 * k);
      r.unorm[at] = float((c + 0.25) / 255.0);
      r.unorm[at + 1] = float((c + 0.75) / 255.0);
      r.unorm[at + 2] = lo;
      r.unorm[at + 3] = hi;
    }
    return r;
  }();
  return v;
}

std::string half_direction(std::span<const std::uint32_t> loaded) {
  const auto& in = store_values().half;
  std::vector<std::uint32_t> in_words;
  for (float f : in) in_words.push_back(bits(f));
  const std::string words = "; in " + hex_words(in_words) + ", out " + hex_words(loaded);
  if (loaded.size() != in.size()) return "no words" + words;
  for (std::size_t dir = 0; dir < kHalfDirections.size(); ++dir) {
    bool all = true;
    for (std::size_t i = 0; i < in.size() && all; ++i) all = double(from_bits(loaded[i])) == half_by(in[i], dir);
    if (all) return kHalfDirections[dir] + words;
  }
  return "none of these" + words;
}

std::string unorm_direction(std::span<const std::uint32_t> loaded) {
  const auto& in = store_values().unorm;
  std::vector<std::uint32_t> in_words, codes;
  for (float f : in) in_words.push_back(bits(f));
  for (std::uint32_t w : loaded) codes.push_back(std::uint32_t(std::lround(double(from_bits(w)) * 255.0)));
  std::string code_list;
  for (std::size_t i = 0; i < codes.size(); ++i) code_list += (i ? " " : "") + std::to_string(codes[i]);
  const std::string words = "; in " + hex_words(in_words) + ", out " + hex_words(loaded) + " (codes " + code_list + ")";
  if (loaded.size() != in.size()) return "no words" + words;
  const char* names[3] = {"nearest", "toward zero (down)", "away from zero (up)"};
  for (int dir = 0; dir < 3; ++dir) {
    bool all = true;
    for (std::size_t i = 0; i < in.size() && all; ++i) {
      const double x = double(in[i]) * 255.0;  // exact: 24 bits times 8
      const double want = dir == 0 ? std::round(x) : dir == 1 ? std::floor(x) : std::ceil(x);
      all = double(codes[i]) == want;  // by code: the decode's own rounding is not what is probed
    }
    if (all) return names[dir] + words;
  }
  return "none of these" + words;
}

std::string pair_finding(std::span<const std::uint32_t> pair, std::span<const std::uint32_t> integer) {
  const auto& in = store_values().half;
  std::vector<std::uint32_t> in_words, cpu;
  for (float f : in) in_words.push_back(bits(f)), cpu.push_back(bits(round_half(f)));
  const auto same = [](std::span<const std::uint32_t> a, std::span<const std::uint32_t> b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
  };
  std::string s;
  if (pair.size() != in.size()) s = "no words";
  else if (same(pair, in_words)) s = "dropped (its result is its input, unrounded)";
  else if (same(pair, integer)) s = "kept (it gives the forms' roundHalf's words on every value)";
  else s = "kept, but rounding " + half_direction(pair).substr(0, half_direction(pair).find(';')) +
             ", not as the forms' roundHalf";
  s += "; the forms' roundHalf on this device: " +
       std::string(integer.size() != cpu.size() ? "no words"
                   : same(integer, cpu)         ? "the CPU model's words (nearest even)"
                                                : "NOT the CPU model's words");
  return s + "; in " + hex_words(in_words) + ", pair " + hex_words(pair) + ", roundHalf " + hex_words(integer);
}

std::string store_evidence(const std::string& executor, const std::string& device_class, bool metal,
                           std::span<const std::uint32_t> loaded, std::span<const std::uint32_t> pair,
                           std::span<const std::uint32_t> fragment) {
  const std::string head = record_head("store evidence", executor, device_class);
  const auto part = [](std::span<const std::uint32_t> w, std::size_t at) {
    return w.size() >= at + 8 ? w.subspan(at, 8) : std::span<const std::uint32_t>{};
  };
  std::string s;
  s += head + "a compute kernel's image store to RGBA16Float rounds " + half_direction(part(loaded, 0)) + "\n";
  s += head + "a compute kernel's image store to RGBA8Unorm rounds " + unorm_direction(part(loaded, 8)) + "\n";
  s += head + "a fragment store (a render pass's colour attachment) to RGBA16Float rounds " +
       half_direction(part(fragment, 0)) + "\n";
  s += head + "a fragment store (a render pass's colour attachment) to RGBA8Unorm rounds " +
       unorm_direction(part(fragment, 8)) + "\n";
  s += head + "the binary16 cast pair " +
       (metal ? std::string("float(half(v))") : std::string("UnpackHalf2x16(PackHalf2x16(v)).x")) +
       " (the same pair as shaders/tier1/half16.slang's, not that file's function): " +
       pair_finding(part(pair, 0), part(pair, 8)) + "\n";
  return s;
}

namespace {

/// Opens every pass as a compute pass.
gpu::PassEncoder* open_compute(gpu::List& l, std::uint32_t p) { return l.compute(p); }

/// One list of `passes`, one segment: runs it once and gives the words of `readbacks`, in order. Its pipelines, frame
/// and recording are let go after the wait on its submission (`settle` in its place on the trace device).
std::vector<std::uint32_t> run_graph(gpu::Device& d, const gpu::PassGraph& g, std::vector<std::uint32_t> readbacks,
                                     std::vector<std::shared_ptr<gpu::Pipeline>> pipes,
                                     const std::function<gpu::PassEncoder*(gpu::List&, std::uint32_t)>& open,
                                     const std::function<void(std::uint32_t, gpu::PassEncoder*)>& record,
                                     const std::function<void()>& settle, const std::string& what, std::string* error) {
  Admitted adm = admitWaiting(d, d.frameBudget(), d.need(g), what + "'s frame");
  if (!adm.frame) {
    *error = adm.error;
    return {};
  }
  std::shared_ptr<gpu::Frame> frame = adm.frame;
  const Readmit again{&d.frameBudget(), d.need(g), nullptr, {}};
  Recorded recorded = recordWaiting(d, frame, g, {}, {}, what, &again);
  if (!recorded.rec) {
    *error = recorded.error;
    if (frame) frame->release();
    return {};
  }
  std::shared_ptr<gpu::Recording> rec = std::move(recorded.rec);
  struct Taken {
    std::mutex m;
    std::vector<std::uint32_t> words;
    bool read = false;
  };
  auto taken = std::make_shared<Taken>();
  const auto let_go = [&] {
    rec.reset();
    frame->release();
    frame.reset();
    pipes.clear();
  };
  gpu::Recording* raw = rec.get();
  rec->onSegment([taken, raw, readbacks](gpu::SegmentEvent&) {
    std::lock_guard<std::mutex> l(taken->m);
    taken->words.clear();
    for (std::uint32_t slot : readbacks) {
      const std::span<const std::byte> b = raw->readback(slot);
      const std::size_t at = taken->words.size();
      taken->words.resize(at + b.size() / 4);
      std::memcpy(taken->words.data() + at, b.data(), (b.size() / 4) * 4);
    }
    taken->read = true;
  });
  gpu::List* list = rec->list(0);
  for (std::uint32_t p = 0; p < g.passes.size(); ++p) {
    gpu::PassEncoder* e = open(*list, p);
    if (!e) break;
    record(p, e);
    e->end();
  }
  if (!list->end()) {
    *error = what + "'s list did not end: " + rec->refusal();
    rec->drop();
    let_go();
    return {};
  }
  const gpu::SegmentRef ref{rec, 0};
  const gpu::Serial serial = d.submit({&ref, 1});
  if (!serial) {
    *error = what + " was not submitted: " + rec->refusal();
    let_go();
    return {};
  }
  std::vector<std::uint32_t> out;
  try {
    if (settle) settle();
    else d.wait(serial);
    std::lock_guard<std::mutex> l(taken->m);
    if (taken->read) out = taken->words;
  } catch (const gpu::SubmissionFailed& f) {
    *error = what + "'s submission " + gpu::outcomeName(f.outcome) + ": " + f.what();
  }
  let_go();
  return out;
}

gpu::UseDecl compute_use(std::uint32_t slot, gpu::Access a) { return {slot, a, gpu::kStageCompute}; }

std::uint32_t pass(gpu::PassGraph& g, std::vector<gpu::UseDecl> uses, gpu::PassKind kind = gpu::PassKind::Compute) {
  gpu::PassDecl p;
  p.kind = kind;
  p.firstUse = std::uint32_t(g.uses.size());
  p.useCount = std::uint32_t(uses.size());
  g.uses.insert(g.uses.end(), uses.begin(), uses.end());
  g.passes.push_back(p);
  return std::uint32_t(g.passes.size() - 1);
}

std::uint32_t slot(gpu::PassGraph& g, gpu::SlotDecl s) {
  s.key = std::uint32_t(g.slots.size() + 1);
  g.slots.push_back(s);
  return std::uint32_t(g.slots.size() - 1);
}

std::uint32_t readback_slot(gpu::PassGraph& g, std::uint64_t bytes) {
  gpu::SlotDecl s;
  s.memory = gpu::Memory::Readback;
  s.bytes = bytes;
  return slot(g, s);
}

std::uint32_t texture_slot(gpu::PassGraph& g, gpu::Format f, std::uint32_t usage = gpu::kTexSampled | gpu::kTexStorage) {
  gpu::SlotDecl s;
  s.kind = gpu::SlotKind::Texture;
  s.texture = {f, 2, 1, 1, 1, 1, usage};
  return slot(g, s);
}

std::shared_ptr<gpu::Pipeline> pipeline(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& m,
                                        const std::string& entry, std::string* error) {
  std::shared_ptr<gpu::Pipeline> pl = d.computePipeline({m, entry, m->id + "." + entry});
  if (!pl && error->empty()) *error = "no pipeline for " + m->id + "." + entry;
  return pl;
}

}  // namespace

std::vector<std::uint32_t> run_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                     const std::function<void()>& settle, std::string* error) {
  std::shared_ptr<gpu::Pipeline> pl = pipeline(d, module, "csProbe", error);
  if (!pl) return {};
  gpu::PassGraph g;
  const std::uint32_t words = readback_slot(g, 32);
  pass(g, {compute_use(words, gpu::Access::Write)});
  g.lists = {{0, 1}};
  g.segments = {{0, 1}};
  gpu::Pipeline* raw = pl.get();
  std::vector<std::uint32_t> out = run_graph(
      d, g, {words}, {pl}, open_compute,
      [raw](std::uint32_t, gpu::PassEncoder* e) {
        const auto& t = probe_triples();
        ProbePush push{};
        for (int i = 0; i < 4; ++i) push.a[i] = t[i].a, push.b[i] = t[i].b, push.c[i] = t[i].c;
        push.words = e->address(0);
        e->dispatch(raw, &push, sizeof push, 1, 1);
      },
      settle, "the probe", error);
  pl.reset();
  if (out.size() != 8 && error->empty()) *error = "the probe's words were never readable";
  return out.size() == 8 ? out : std::vector<std::uint32_t>{};
}

std::vector<std::uint32_t> run_store_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                           const std::function<void()>& settle, std::string* error) {
  std::shared_ptr<gpu::Pipeline> store = pipeline(d, module, "csStoreProbe", error);
  std::shared_ptr<gpu::Pipeline> load = pipeline(d, module, "csLoadProbe", error);
  if (!store || !load) return {};
  gpu::PassGraph g;
  const std::uint32_t t16 = texture_slot(g, gpu::Format::RGBA16Float), t8 = texture_slot(g, gpu::Format::RGBA8Unorm);
  const std::uint32_t pair = readback_slot(g, 64), loaded = readback_slot(g, 64);
  pass(g, {compute_use(t16, gpu::Access::Write), compute_use(t8, gpu::Access::Write),
           compute_use(pair, gpu::Access::Write)});
  pass(g, {compute_use(t16, gpu::Access::Read), compute_use(t8, gpu::Access::Read),
           compute_use(loaded, gpu::Access::Write)});
  g.lists = {{0, 2}};
  g.segments = {{0, 1}};
  gpu::Pipeline* s = store.get();
  gpu::Pipeline* l = load.get();
  std::vector<std::uint32_t> out = run_graph(
      d, g, {loaded, pair}, {store, load}, open_compute,
      [s, l](std::uint32_t p, gpu::PassEncoder* e) {
        const StoreValues& v = store_values();
        if (p == 0) {
          StoreProbePush push{};
          std::memcpy(push.half, v.half.data(), sizeof push.half);
          std::memcpy(push.unorm, v.unorm.data(), sizeof push.unorm);
          push.pair = e->address(2);
          push.out16 = e->handle(0);
          push.out8 = e->handle(1);
          e->dispatch(s, &push, sizeof push, 1, 1);
        } else {
          LoadProbePush push{};
          push.words = e->address(2);
          push.in16 = e->handle(0);
          push.in8 = e->handle(1);
          e->dispatch(l, &push, sizeof push, 1, 1);
        }
      },
      settle, "the store probe", error);
  store.reset();
  load.reset();
  if (out.size() != 32 && error->empty()) *error = "the store probe's words were never readable";
  return out.size() == 32 ? out : std::vector<std::uint32_t>{};
}

std::vector<std::uint32_t> run_fragment_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                              const std::function<void()>& settle, std::string* error) {
  gpu::RenderPipelineDesc rd;
  rd.module = module;
  rd.vertex = "vsFragProbe";
  rd.fragment = "fsFragProbe";
  rd.colors = {{gpu::Format::RGBA16Float}, {gpu::Format::RGBA8Unorm}};  // no blend: the value as written
  rd.label = module->id + ".fsFragProbe";
  std::shared_ptr<gpu::Pipeline> draw = d.renderPipeline(rd);
  if (!draw && error->empty()) *error = "no render pipeline for " + rd.label;
  std::shared_ptr<gpu::Pipeline> load = pipeline(d, module, "csLoadProbe", error);
  if (!draw || !load) return {};
  gpu::PassGraph g;
  const std::uint32_t usage = gpu::kTexSampled | gpu::kTexColorTarget;
  const std::uint32_t t16 = texture_slot(g, gpu::Format::RGBA16Float, usage);
  const std::uint32_t t8 = texture_slot(g, gpu::Format::RGBA8Unorm, usage);
  const std::uint32_t loaded = readback_slot(g, 64);
  pass(g, {{t16, gpu::Access::Write, gpu::kStageColorTarget}, {t8, gpu::Access::Write, gpu::kStageColorTarget}},
       gpu::PassKind::Render);
  pass(g, {compute_use(t16, gpu::Access::Read), compute_use(t8, gpu::Access::Read),
           compute_use(loaded, gpu::Access::Write)});
  g.lists = {{0, 2}};
  g.segments = {{0, 1}};
  gpu::Pipeline* r = draw.get();
  gpu::Pipeline* l = load.get();
  std::vector<std::uint32_t> out = run_graph(
      d, g, {loaded}, {draw, load},
      [](gpu::List& list, std::uint32_t p) -> gpu::PassEncoder* {
        if (p != 0) return list.compute(p);
        // Both attachments cleared (a Write at a target stage), then every texel drawn over.
        std::array<gpu::Attachment, 2> a{};
        a[0].use = 0;
        a[1].use = 1;
        return list.render(p, a);
      },
      [r, l](std::uint32_t p, gpu::PassEncoder* e) {
        const StoreValues& v = store_values();
        if (p == 0) {
          FragProbePush push{};
          std::memcpy(push.half, v.half.data(), sizeof push.half);
          std::memcpy(push.unorm, v.unorm.data(), sizeof push.unorm);
          e->draw(r, &push, sizeof push, 3);
        } else {
          LoadProbePush push{};
          push.words = e->address(2);
          push.in16 = e->handle(0);
          push.in8 = e->handle(1);
          e->dispatch(l, &push, sizeof push, 1, 1);
        }
      },
      settle, "the fragment probe", error);
  draw.reset();
  load.reset();
  if (out.size() != 16 && error->empty()) *error = "the fragment probe's words were never readable";
  return out.size() == 16 ? out : std::vector<std::uint32_t>{};
}

std::vector<std::uint32_t> run_unorm8_probe(gpu::Device& d, const std::shared_ptr<const gpu::ShaderModule>& module,
                                            std::span<const float> inputs, const std::function<void()>& settle,
                                            std::string* error) {
  if (inputs.empty() || inputs.size() % 4) {
    *error = "the 8-bit probe takes whole float4s of inputs";
    return {};
  }
  std::shared_ptr<gpu::Pipeline> pl = pipeline(d, module, "csUnorm8", error);
  if (!pl) return {};
  gpu::PassGraph g;
  const std::uint32_t words = readback_slot(g, inputs.size() * 8);
  pass(g, {compute_use(words, gpu::Access::Write)});
  g.lists = {{0, 1}};
  g.segments = {{0, 1}};
  gpu::Pipeline* raw = pl.get();
  const std::vector<float> in(inputs.begin(), inputs.end());
  std::vector<std::uint32_t> out = run_graph(
      d, g, {words}, {pl}, open_compute,
      [raw, &in](std::uint32_t, gpu::PassEncoder* e) {
        // Six float4s a dispatch (the pushed block's 96 bytes of inputs), each thread one float4.
        for (std::size_t at = 0; at < in.size(); at += 24) {
          Unorm8Push push{};
          const std::size_t n = std::min<std::size_t>(24, in.size() - at);
          std::memcpy(push.x, in.data() + at, n * 4);
          push.first = std::uint32_t(at);
          push.count = std::uint32_t(n / 4);
          push.words = e->address(0);
          e->dispatch(raw, &push, sizeof push, 1, 1);
        }
      },
      settle, "the 8-bit probe", error);
  pl.reset();
  if (out.size() != inputs.size() * 2) {
    if (error->empty()) *error = "the 8-bit probe's words were never readable";
    return {};
  }
  return out;
}

std::string unorm8_mismatches(std::span<const float> inputs, std::span<const std::uint32_t> words) {
  if (words.size() != inputs.size() * 2)
    return std::to_string(words.size()) + " words for " + std::to_string(inputs.size()) + " inputs";
  std::uint64_t n = 0;
  std::string first;
  for (std::size_t j = 0; j < inputs.size(); ++j) {
    const std::uint32_t code = unorm8_code(inputs[j]), value = std::bit_cast<std::uint32_t>(round_unorm8(inputs[j]));
    if (words[2 * j] == code && words[2 * j + 1] == value) continue;
    if (!n++) {
      char line[192];
      std::snprintf(line, sizeof line, "input %08x: the device's code %u and value %08x, the model's %u and %08x",
                    std::bit_cast<std::uint32_t>(inputs[j]), words[2 * j], words[2 * j + 1], code, value);
      first = line;
    }
  }
  return n ? std::to_string(n) + " of " + std::to_string(inputs.size()) + " inputs differ from the model; first: " + first
           : std::string();
}

}  // namespace palladion::graph::check
