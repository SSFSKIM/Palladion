// graph-cost's memory arms (memory_arms.h).
#include "memory_arms.h"
#include "frame_admit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "kinds.h"
#include "palladion/shaders/pld_graph_shaders.h"
#include "pushes.h"

namespace palladion::graph::check::memory {
namespace {

namespace sh = palladion::graph::shaders;

constexpr std::uint32_t kTex = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopyDst | gpu::kTexCopySrc;
constexpr std::uint32_t kCycledInBands = 2;
// A contraction toward 0.5 in every component: twenty passes neither overflow nor sink into subnormals.
constexpr std::array<float, 8> kChainMad = {0.5f, 0.75f, 0.875f, 0.9375f, 0.25f, 0.125f, 0.0625f, 0.03125f};

gpu::Format format_of(Width w) { return w == Width::H16 ? gpu::Format::RGBA16Float : gpu::Format::RGBA32Float; }
const char* width_name(Width w) { return w == Width::H16 ? "binary16" : "binary32"; }
std::uint32_t groups(std::uint32_t n, std::uint32_t s) { return s ? (n + s - 1) / s : 0; }

void total(Plan& p) {
  p.bytes = 0;
  for (const Step& s : p.timed) p.bytes += step_bytes(p, s);
}

std::string fmt(const char* f, double v) {
  char b[64];
  std::snprintf(b, sizeof b, f, v);
  return b;
}
std::string mb(double bytes) { return fmt("%.1f MB", bytes / 1e6); }

}  // namespace

std::uint32_t texel_bytes(gpu::Format f) {
  switch (f) {
    case gpu::Format::RGBA32Float: return 16;
    case gpu::Format::RGBA16Float: return 8;
    default: return 0;
  }
}

double step_bytes(const Plan& p, const Step& s) {
  const double w = p.w;
  const double out = texel_bytes(p.products[s.out]);
  switch (s.op) {
    case Op::Source: return w * s.rows * out;
    case Op::Mad: return w * s.rows * (texel_bytes(p.products[s.in]) + out);
    case Op::Filter: {
      const std::uint32_t a = s.y0 >= kRadius ? s.y0 - kRadius : 0, b = std::min(p.h, s.y0 + s.rows + kRadius);
      return w * ((b - a) * double(texel_bytes(p.products[s.in])) + s.rows * out);
    }
  }
  return 0;
}

Plan first_touch(std::uint32_t w, std::uint32_t h, bool distinct) {
  Plan p;
  p.arm = "first touch";
  p.form = distinct ? "distinct buffers" : "same buffers";
  p.w = w, p.h = h, p.width = Width::H16;
  p.mad = link_params("g.mad.h16", 9);  // cost.cpp's rounding case, today's same-buffer form
  const std::uint32_t n = distinct ? kPasses : 1;
  for (std::uint32_t i = 0; i < n; ++i) p.products.push_back(gpu::Format::RGBA32Float);
  for (std::uint32_t i = 0; i < n; ++i) p.products.push_back(gpu::Format::RGBA16Float);
  for (std::uint32_t i = 0; i < n; ++i) p.before.push_back({Op::Source, 0, i, 0, h});
  for (std::uint32_t k = 0; k < kPasses; ++k) {
    const std::uint32_t i = distinct ? k : 0;
    p.timed.push_back({Op::Mad, i, n + i, 0, h});
  }
  for (std::uint32_t i = 0; i < n; ++i) p.outputs.push_back(n + i);
  total(p);
  return p;
}

Plan chain(std::uint32_t w, std::uint32_t h, Width width, std::uint32_t cycled, bool filter) {
  Plan p;
  p.arm = "chain";
  p.form = cycled ? "cycled over " + std::to_string(cycled) : "new products";
  p.w = w, p.h = h, p.width = width;
  p.mad = kChainMad;
  const std::uint32_t between = cycled ? cycled : kPasses - 1;  // the products between the source and the last
  p.products.push_back(gpu::Format::RGBA32Float);
  for (std::uint32_t j = 0; j < between; ++j) p.products.push_back(format_of(width));
  p.products.push_back(format_of(width));
  const std::uint32_t last = between + 1;
  const auto at = [&](std::uint32_t k) { return 1 + (cycled ? k % cycled : k); };
  p.before.push_back({Op::Source, 0, 0, 0, h});
  for (std::uint32_t k = 0; k < kPasses; ++k)
    p.timed.push_back({filter && k == kFilterAt ? Op::Filter : Op::Mad, k == 0 ? 0 : at(k - 1),
                       k + 1 == kPasses ? last : at(k), 0, h});
  p.outputs.push_back(last);
  total(p);
  return p;
}

std::uint64_t strip_budget(std::uint32_t scale) {
  return std::uint64_t(1920) * 1080 * (16 + 8) / 4 / (scale ? scale : 1);
}

Plan bands(std::uint32_t w, std::uint32_t h, Width width, std::uint64_t strip_bytes) {
  Plan p = chain(w, h, width, kCycledInBands, true);
  p.arm = "bands";
  p.form = "whole frame";
  p.strip_rows = h;
  if (!strip_bytes) return p;
  p.form = "banded";
  // A strip touches the source's rows, each cycled product's and the last product's.
  const std::uint64_t per_row = std::uint64_t(w) * (16 + (kCycledInBands + 1) * texel_bytes(format_of(width)));
  const std::uint64_t fit = per_row ? strip_bytes / per_row : 0;
  const std::uint32_t rows0 = fit > 2 * kRadius ? std::uint32_t(std::min<std::uint64_t>(fit - 2 * kRadius, h)) : 1;
  const std::uint32_t n0 = (h + rows0 - 1) / rows0;
  p.strip_rows = (h + n0 - 1) / n0;  // even strips
  p.strips = (h + p.strip_rows - 1) / p.strip_rows;
  p.halo = kRadius;
  p.budget = strip_bytes;
  const std::vector<Step> chain_steps = p.timed;
  p.timed.clear();
  for (std::uint32_t s = 0; s < p.strips; ++s) {
    const std::uint32_t y0 = s * p.strip_rows, y1 = std::min(h, y0 + p.strip_rows);
    const std::uint32_t a = y0 >= kRadius ? y0 - kRadius : 0, b = std::min(h, y1 + kRadius);
    for (std::uint32_t k = 0; k < kPasses; ++k) {
      Step st = chain_steps[k];
      if (k < kFilterAt) st.y0 = a, st.rows = b - a;  // the filter's halo, recomputed by the strip
      else st.y0 = y0, st.rows = y1 - y0;
      p.timed.push_back(st);
    }
  }
  // The most bytes one strip touches: per product, the rows its steps read or write (the filter's reads reach its radius
  // above and below, clipped), the whole width.
  for (std::uint32_t s = 0; s < p.strips; ++s) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> rows(p.products.size(), {h, 0});
    const auto touch = [&](std::uint32_t prod, std::uint32_t y0, std::uint32_t y1) {
      rows[prod].first = std::min(rows[prod].first, y0), rows[prod].second = std::max(rows[prod].second, y1);
    };
    for (std::uint32_t k = 0; k < kPasses; ++k) {
      const Step& st = p.timed[std::size_t(s) * kPasses + k];
      touch(st.out, st.y0, st.y0 + st.rows);
      if (st.op == Op::Filter)
        touch(st.in, st.y0 >= kRadius ? st.y0 - kRadius : 0, std::min(h, st.y0 + st.rows + kRadius));
      else
        touch(st.in, st.y0, st.y0 + st.rows);
    }
    std::uint64_t bytes = 0;
    for (std::size_t q = 0; q < rows.size(); ++q)
      if (rows[q].second > rows[q].first)
        bytes += std::uint64_t(rows[q].second - rows[q].first) * w * texel_bytes(p.products[q]);
    p.strip_set = std::max(p.strip_set, bytes);
  }
  total(p);
  return p;
}

std::vector<Line> lines(std::uint32_t scale) {
  const std::uint32_t s = scale ? scale : 1;
  const auto d = [&](std::uint32_t v) { return std::max(1u, v / s); };
  std::vector<Line> out;
  for (const auto& [w, h] : {std::pair{1280u, 720u}, std::pair{1920u, 1080u}})
    out.push_back({"first touch", {first_touch(d(w), d(h), false), first_touch(d(w), d(h), true)}});
  for (const auto& [w, h] : {std::pair{1280u, 720u}, std::pair{1920u, 1080u}, std::pair{2560u, 1440u}})
    for (Width x : {Width::H16, Width::F32})
      out.push_back({"chain", {chain(d(w), d(h), x, 2, false), chain(d(w), d(h), x, 3, false), chain(d(w), d(h), x, 0, false)}});
  out.push_back({"chain", {chain(d(1920), d(1080), Width::H16, 2, true), chain(d(1920), d(1080), Width::H16, 3, true),
                           chain(d(1920), d(1080), Width::H16, 0, true)}});
  for (const auto& [w, h] : {std::pair{2560u, 1440u}, std::pair{3840u, 2160u}})
    for (Width x : {Width::H16, Width::F32})
      out.push_back({"bands", {bands(d(w), d(h), x, 0), bands(d(w), d(h), x, strip_budget(s))}});
  return out;
}

std::vector<Line> lines_of(const std::string& arm, std::uint32_t scale) {
  std::vector<Line> out;
  for (Line& l : lines(scale))
    if (l.arm == arm) out.push_back(std::move(l));
  return out;
}

gpu::PassGraph graph_of(const Plan& p, std::vector<std::uint32_t>* readbacks) {
  gpu::PassGraph g;
  const auto slot = [&](gpu::SlotDecl s) {
    s.key = std::uint32_t(g.slots.size() + 1);
    g.slots.push_back(s);
    return std::uint32_t(g.slots.size() - 1);
  };
  for (gpu::Format f : p.products) {
    gpu::SlotDecl s;
    s.kind = gpu::SlotKind::Texture;
    s.texture = {f, p.w, p.h, 1, 1, 1, kTex};  // not kTexTransient: every product holds memory of its own
    slot(s);
  }
  const auto pass = [&](gpu::PassKind k, std::vector<gpu::UseDecl> uses, std::uint32_t flags) {
    gpu::PassDecl d;
    d.kind = k;
    d.firstUse = std::uint32_t(g.uses.size());
    d.useCount = std::uint32_t(uses.size());
    d.flags = flags;
    g.uses.insert(g.uses.end(), uses.begin(), uses.end());
    g.passes.push_back(d);
  };
  const auto step = [&](const Step& s) {
    if (s.op == Op::Source) {
      pass(gpu::PassKind::Compute, {{s.out, gpu::Access::Write, gpu::kStageCompute}}, 0);
      return;
    }
    pass(gpu::PassKind::Compute,
         {{s.in, gpu::Access::Read, gpu::kStageCompute}, {s.out, gpu::Access::Write, gpu::kStageCompute}},
         s.op == Op::Filter ? std::uint32_t(gpu::kPassNoAddress) : 0u);
  };
  for (const Step& s : p.before) step(s);
  pass(gpu::PassKind::Timestamp, {}, 0);
  for (const Step& s : p.timed) step(s);
  pass(gpu::PassKind::Timestamp, {}, 0);
  if (readbacks) readbacks->clear();
  for (std::uint32_t o : p.outputs) {
    gpu::SlotDecl s;
    s.memory = gpu::Memory::Readback;
    s.bytes = std::uint64_t(p.w) * p.h * texel_bytes(p.products[o]);
    const std::uint32_t rb = slot(s);
    if (readbacks) readbacks->push_back(rb);
    pass(gpu::PassKind::Copy, {{o, gpu::Access::Read, gpu::kStageCopy}, {rb, gpu::Access::Write, gpu::kStageCopy}}, 0);
  }
  g.lists = {{0, std::uint32_t(g.passes.size())}};
  g.segments = {{0, 1}};
  return g;
}

Kernels kernels(gpu::Device& d) {
  Kernels k;
  const auto get = [&](const std::shared_ptr<const gpu::ShaderModule>& m, const char* entry,
                       std::array<std::uint32_t, 2>& t) -> gpu::Pipeline* {
    gpu::ComputePipelineDesc desc{m, entry, m->id + "." + entry};
    std::shared_ptr<gpu::Pipeline> p = d.computePipeline(desc);
    if (!p) {
      if (k.error.empty()) k.error = "the device made no pipeline for " + desc.label;
      return nullptr;
    }
    const Threads th = threads(m, entry);
    t = {th[0], th[1]};
    k.made.push_back(p);
    return p.get();
  };
  k.source = get(sh::kinds(), "csSource", k.source_t);
  k.mad_h16 = get(sh::ops(), "csMad_h16", k.mad_h16_t);
  k.mad_f32 = get(sh::ops(), "csMad_f32", k.mad_f32_t);
  k.filter = get(sh::pkg_filter(), "csFrameFilter", k.filter_t);
  return k;
}

Ran run(gpu::Device& d, const Kernels& k, const Plan& p, const std::function<void()>& complete) {
  Ran out;
  if (!k.error.empty()) {
    out.error = k.error;
    return out;
  }
  std::vector<std::uint32_t> readbacks;
  const gpu::PassGraph g = graph_of(p, &readbacks);
  const std::string invalid = gpu::validate(g);
  if (!invalid.empty()) {
    out.error = p.arm + " (" + p.form + "): the graph breaks " + invalid;
    return out;
  }
  Admitted adm = admitWaiting(d, d.frameBudget(), d.need(g), p.arm + " (" + p.form + ")");
  out.waits += adm.waits;
  if (!adm.frame) {
    out.error = adm.error;
    return out;
  }
  std::shared_ptr<gpu::Frame> f = adm.frame;
  const Readmit again{&d.frameBudget(), d.need(g), nullptr, {}};
  Recorded recorded = recordWaiting(d, f, g, {}, {}, p.arm + " (" + p.form + ")", &again);
  out.waits += recorded.waits;
  if (!recorded.rec) {
    out.error = recorded.error;
    if (f) f->release();
    return out;
  }
  std::shared_ptr<gpu::Recording> r = std::move(recorded.rec);
  const auto let_go = [&] {
    r.reset();
    f->release();
  };
  // The outputs are readable inside the hook of the segment that wrote them (gpu.h, Recording::readback); after the
  // wait the recording may have let its memory go.
  struct Taken {
    std::mutex m;
    std::vector<std::vector<std::uint8_t>> outputs;
    bool read = false;
  };
  auto taken = std::make_shared<Taken>();
  gpu::Recording* raw = r.get();
  r->onSegment([taken, raw, readbacks](gpu::SegmentEvent&) {
    std::lock_guard<std::mutex> lk(taken->m);
    taken->outputs.clear();
    for (std::uint32_t rb : readbacks) {
      const std::span<const std::byte> b = raw->readback(rb);
      const auto* c = reinterpret_cast<const std::uint8_t*>(b.data());
      taken->outputs.emplace_back(c, c + b.size());
    }
    taken->read = true;
  });
  gpu::List* l = r->list(0);
  std::vector<std::uint32_t> stamps;
  std::uint32_t pass = 0;
  const auto step = [&](const Step& s) {
    gpu::PassEncoder* e = l->compute(pass++);
    if (!e) return;
    const std::uint32_t w = p.w;
    switch (s.op) {
      case Op::Source: {
        SourcePush q{{0, s.y0}, {w, s.rows}, 1, 0, e->handle(0)};
        e->dispatch(k.source, &q, sizeof q, groups(w, k.source_t[0]), groups(s.rows, k.source_t[1]));
        break;
      }
      case Op::Mad: {
        const bool h16 = p.products[s.out] == gpu::Format::RGBA16Float;
        gpu::Pipeline* pl = h16 ? k.mad_h16 : k.mad_f32;
        const auto& t = h16 ? k.mad_h16_t : k.mad_f32_t;
        OpPush q{{p.mad[0], p.mad[1], p.mad[2], p.mad[3]}, {p.mad[4], p.mad[5], p.mad[6], p.mad[7]}, {0, s.y0},
                 {w, s.rows}, e->handle(0), e->handle(1)};
        e->dispatch(pl, &q, sizeof q, groups(w, t[0]), groups(s.rows, t[1]));
        break;
      }
      case Op::Filter: {
        // The region is the step's rows; `size`, where the filter clamps, is the frame's whole extent.
        PackagePush<MaxFilterParams> q{{0, s.y0}, {w, s.rows}, {w, p.h}, 0, kRadius, {std::int32_t(kRadius), 0},
                                       e->handle(1), e->handle(0)};
        e->dispatch(k.filter, &q, sizeof q, groups(w, k.filter_t[0]), groups(s.rows, k.filter_t[1]));
        break;
      }
    }
    e->end();
  };
  for (const Step& s : p.before) step(s);
  l->timestamp(pass), stamps.push_back(pass++);
  for (const Step& s : p.timed) step(s);
  l->timestamp(pass), stamps.push_back(pass++);
  for (std::uint32_t o : p.outputs) {
    const std::uint32_t tb = texel_bytes(p.products[o]);
    l->copy(pass++, 0, 0, std::uint64_t(p.w) * p.h * tb, 0, p.w * tb);
  }
  if (!l->end()) {
    out.error = p.arm + " (" + p.form + "): the list did not end: " + r->refusal();
    let_go();
    return out;
  }
  const gpu::SegmentRef ref{r, 0};
  const gpu::Serial serial = d.submit({&ref, 1});
  if (!serial) {
    out.error = p.arm + " (" + p.form + "): the segment was not submitted: " + r->refusal();
    let_go();
    return out;
  }
  if (complete) complete();
  try {
    d.wait(serial);
    const Measured<std::uint64_t> m =
        readBracket("its bracket", BracketKind::Work, *r, stamps.front(), stamps.back(), gpu::kTimestampNotYet);
    if (m.value) out.ns = double(*m.value) / p.passes;
    else out.interval_error = m.error;
    {
      std::lock_guard<std::mutex> lk(taken->m);
      if (taken->read) out.outputs = std::move(taken->outputs);
    }
    std::string why;
    out.digest = form_digest(out.outputs, &why);
    if (out.outputs.size() != readbacks.size()) out.error = p.arm + " (" + p.form + "): its outputs were not read back";
    else if (!why.empty()) out.error = p.arm + " (" + p.form + "): " + why;
  } catch (const gpu::SubmissionFailed& e) {
    out.error = p.arm + " (" + p.form + "): " + e.what();
  }
  let_go();
  return out;
}

std::uint64_t digest_of(const std::vector<std::uint8_t>& bytes) {
  std::uint64_t h = 0xcbf29ce484222325ull;
  for (std::uint8_t c : bytes) h = (h ^ c) * 0x100000001b3ull;
  return h;
}

std::uint64_t form_digest(const std::vector<std::vector<std::uint8_t>>& outputs, std::string* why) {
  if (why) why->clear();
  if (outputs.empty()) return 0;
  for (std::size_t i = 1; i < outputs.size(); ++i)
    if (outputs[i] != outputs[0]) {
      if (why) *why = "output " + std::to_string(i) + " differs from output 0";
      break;
    }
  return digest_of(outputs[0]);
}

std::vector<std::vector<std::array<float, 4>>> model(const Plan& p) {
  using T = std::array<float, 4>;
  constexpr float kPoison = 12345.0f;  // what a product holds where no step wrote: it reaches an output that reads it
  std::vector<std::vector<T>> prod(p.products.size(), std::vector<T>(std::size_t(p.w) * p.h, T{kPoison, kPoison, kPoison, kPoison}));
  const auto half = [](float v) {  // to 11 significant bits, nearest (binary16's precision in its normal range)
    int e = 0;
    const float m = std::frexp(v, &e);
    return std::ldexp(std::nearbyint(std::ldexp(m, 11)), e - 11);
  };
  const auto apply = [&](const Step& s) {
    std::vector<T>& o = prod[s.out];
    const bool h16 = p.products[s.out] == gpu::Format::RGBA16Float;
    for (std::uint32_t y = s.y0; y < s.y0 + s.rows; ++y)
      for (std::uint32_t x = 0; x < p.w; ++x) {
        T v{};
        switch (s.op) {
          case Op::Source:
            for (std::uint32_t c = 0; c < 4; ++c) {
              std::uint32_t z = x * 0x9E3779B1u ^ (y + 1) * 0x85EBCA77u ^ (c + 1) * 0xC2B2AE3Du;
              z ^= z >> 15, z *= 0x2C1B3C6Du, z ^= z >> 12;
              v[c] = float(z >> 8) / float(1u << 24);
            }
            break;
          case Op::Mad:
            for (std::uint32_t c = 0; c < 4; ++c) v[c] = prod[s.in][std::size_t(y) * p.w + x][c] * p.mad[c] + p.mad[4 + c];
            break;
          case Op::Filter: {
            v = prod[s.in][std::size_t(y) * p.w + x];
            for (int dy = -int(kRadius); dy <= int(kRadius); ++dy)
              for (int dx = -int(kRadius); dx <= int(kRadius); ++dx) {
                const int yy = std::clamp(int(y) + dy, 0, int(p.h) - 1), xx = std::clamp(int(x) + dx, 0, int(p.w) - 1);
                const T& q = prod[s.in][std::size_t(yy) * p.w + std::size_t(xx)];
                for (std::uint32_t c = 0; c < 4; ++c) v[c] = std::max(v[c], q[c]);
              }
            break;
          }
        }
        if (h16 && s.op != Op::Filter)
          for (float& c : v) c = half(c);
        o[std::size_t(y) * p.w + x] = v;
      }
  };
  for (const Step& s : p.before) apply(s);
  for (const Step& s : p.timed) apply(s);
  std::vector<std::vector<T>> out;
  for (std::uint32_t o : p.outputs) out.push_back(prod[o]);
  return out;
}

std::string line_text(const Line& line, const std::vector<double>& ns, const std::vector<std::uint64_t>& digests) {
  if (line.forms.empty()) return "";
  const Plan& p0 = line.forms.front();
  const std::string size = std::to_string(p0.w) + "x" + std::to_string(p0.h);
  const char* per = p0.arm == "first touch" ? "a dispatch" : "a pass";
  std::string s = p0.arm + " " + size;
  if (p0.arm == "first touch") {
    s += " (g.mad.h16, " + std::to_string(kPasses) + " dispatches, RGBA32F read and RGBA16F written: 16 + 8 bytes a texel)";
  } else {
    const bool filter = std::any_of(p0.timed.begin(), p0.timed.end(), [](const Step& x) { return x.op == Op::Filter; });
    s += std::string(" ") + width_name(p0.width) + " (" + std::to_string(kPasses) + " passes of g.mad." +
         (p0.width == Width::H16 ? "h16" : "f32");
    if (filter)
      s += ", the package frame filter (the max over radius " + std::to_string(kRadius) + ") at pass " +
           std::to_string(kFilterAt);
    s += "; the source RGBA32F, the products " + std::string(p0.width == Width::H16 ? "RGBA16F" : "RGBA32F") +
         ", the last pass writing a product outside any cycle";
    if (p0.arm == "bands") s += "; cycled over " + std::to_string(kCycledInBands);
    s += ")";
  }
  s += ":";
  for (std::size_t i = 0; i < line.forms.size(); ++i) {
    const Plan& p = line.forms[i];
    const double bytes = p.bytes / p.passes;
    s += (i ? ", " : " ") + p.form + " ";
    if (i < ns.size() && ns[i] > 0) {
      s += fmt("%.1f us ", ns[i] / 1e3) + per + fmt(", %.0f GB/s", bytes / ns[i]);
      if (i && ns[0] > 0) s += fmt(" (%+.1f%%)", (ns[i] / ns[0] - 1) * 100);
    } else {
      s += std::string("- us ") + per + ", - GB/s";
    }
  }
  s += "; bytes read and written " + std::string(per == std::string("a pass") ? "per pass" : "per dispatch") + " ";
  if (p0.arm == "first touch") {
    s += mb(p0.bytes / p0.passes) + "; every input written before the first timestamp, the distinct form's " +
         std::to_string(kPasses) + " (" + mb(double(p0.w) * p0.h * 16 * kPasses) +
         " together) each read once between the timestamps";
  } else if (p0.arm == "chain") {
    s += mb(p0.bytes / p0.passes) + " (the chain's " + mb(p0.bytes) + " over " + std::to_string(kPasses) +
         " passes); products between the source and the last: ";
    for (std::size_t i = 0; i < line.forms.size(); ++i)
      s += (i ? ", " : "") + std::to_string(line.forms[i].products.size() - 2);
    s += " of " + mb(double(p0.w) * p0.h * texel_bytes(p0.products[1])) + " each";
  } else {
    const Plan& b = line.forms.back();
    const std::uint32_t last = b.h - (b.strips - 1) * b.strip_rows;
    s += "with the halo " + mb(b.bytes / b.passes) + ", without it (the whole frame) " + mb(p0.bytes / p0.passes) +
         fmt(" (%+.1f%%)", p0.bytes > 0 ? (b.bytes / p0.bytes - 1) * 100 : 0.0) + "; " + std::to_string(b.strips) +
         " strips of " + std::to_string(b.strip_rows) + " rows (the last " + std::to_string(last) +
         "), each taken through the " + std::to_string(kPasses) + " passes before the next: " +
         std::to_string(b.timed.size()) + " dispatches against " + std::to_string(p0.timed.size()) + "; halo " +
         std::to_string(b.halo) + " texels above and below (the filter's radius), the passes before the filter " +
         "covering it, clipped at the frame's edges, where the filter clamps; the most bytes one strip touches, its halo " +
         "in, " + std::to_string(b.strip_set) + ", sized within " + std::to_string(b.budget) +
         " (a quarter of the bytes one 1920x1080 g.mad.h16 dispatch reads and writes)";
  }
  s += "; memory apart: each product a slot of its own in one graph, none transient (the layer never puts two slots "
       "of a graph in the same memory)";
  if (!digests.empty()) {
    s += "; digests";
    bool equal = true;
    for (std::size_t i = 0; i < digests.size(); ++i) {
      char b[24];
      std::snprintf(b, sizeof b, "%016llx", (unsigned long long)digests[i]);
      s += std::string(i ? ", " : " ") + b;
      equal = equal && digests[i] == digests[0];
    }
    s += equal ? " (equal)" : " (differ)";
  }
  return s;
}

}  // namespace palladion::graph::check::memory
