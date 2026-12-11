// h1mtl: production's Tier 0 strips resolved on Apple GPUs straight to the final colour (a 2D-only frame: the
// overlay over the scene's background, written once, every pixel), against production's Y5 compute form.
//
//   h1mtl check FILE.pdl [--frames LIST|all|every:N] [--scales LIST] [--wide W] [--mode M] [--threads N] [--repeat R]
//       Per frame, every variant against production's CPU mirror: the final colour within one code of
//       round(clamp(c + (1 - a) bg) * 255) (exact count reported), Y5's b_s halves identical and colour halves
//       within one code; --repeat R reruns the frames in shuffled order and requires identical output bytes.
//   h1mtl replay FILE.pdl [--frames ...] [--scales LIST] [--wide W] [--threads N] [--slots K] [--sustain R]
//                         [--samples S] [--workload NAME] [--commit C] [--token T] [--variants LIST]
//       Per variant: GPU time at a sustained clock (command buffer GPU start/end, each sampled frame submitted
//       `sustain` times back to back, median of the second half) and the pipelined rate (CPU strip build, copy into
//       shared buffers, encode, K frames in flight). BRIEF-COMMON's JSON lines.
// Variants: tile (tile shader in a render pass, imageblock to the colour attachment), frag (fragment shader over a
// full-screen triangle), cs8 (compute to an RGBA8 texture), y5 (compute writing production's 16-byte record).
#import <Metal/Metal.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "h1mtl_msl.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"

using namespace palladion;
namespace t0 = palladion::render::tier0;

namespace {

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) v.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return v;
}
double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}
uint16_t to_half(float f) {  // production's rule (gpu_resolve.cpp)
  uint32_t x = std::bit_cast<uint32_t>(f);
  uint32_t sign = (x >> 16) & 0x8000u;
  int e = int((x >> 23) & 0xFFu) - 112;
  uint32_t m = x & 0x7FFFFFu;
  if (e >= 31) return uint16_t(sign | 0x7C00u);
  if (e <= 0) {
    if (e < -10) return uint16_t(sign);
    m |= 0x800000u;
    uint32_t shift = uint32_t(14 - e);
    uint32_t h = m >> shift, rem = m & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
    if (rem > halfway || (rem == halfway && (h & 1u) != 0u)) h++;
    return uint16_t(sign | h);
  }
  uint32_t h = (uint32_t(e) << 10) | (m >> 13);
  uint32_t rem = m & 0x1FFFu;
  if (rem > 0x1000u || (rem == 0x1000u && (h & 1u) != 0u)) h++;
  return uint16_t(sign | h);
}
float half_to_float(uint16_t h) {
  uint32_t sign = uint32_t(h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 1023u;
  if (e == 0) {
    float v = float(m) * 5.9604644775390625e-8f;
    return sign ? -v : v;
  }
  if (e == 31) return std::bit_cast<float>(sign | 0x7F800000u | (m << 13));
  return std::bit_cast<float>(sign | ((e + 112) << 23) | (m << 13));
}
uint64_t fnv(const void* p, size_t n) {
  const uint8_t* b = static_cast<const uint8_t*>(p);
  uint64_t h = 1469598103934665603ull;
  for (size_t i = 0; i < n; ++i) {
    h ^= b[i];
    h *= 1099511628211ull;
  }
  return h;
}

struct Uniforms {
  uint32_t tiles_x, wide_w, width, height;
  float bg[4];
  uint32_t sample_bits, pad[3];
};

struct Args {
  std::string cmd, file, frames = "every:4", scales = "1", mode = "hybrid64", workload, commit, token,
                         variants = "tile,frag,cs8,y5";
  int wide = 64, threads = 0, repeat = 0, slots = 3, sustain = 20, samples = 12;
};

std::vector<uint32_t> frame_list(const std::string& spec, uint32_t count) {
  std::vector<uint32_t> fl;
  if (spec.rfind("every:", 0) == 0) {
    uint32_t n = uint32_t(std::stoul(spec.substr(6)));
    for (uint32_t f = 0; f < count; f += n) fl.push_back(f);
  } else if (spec == "all") {
    for (uint32_t f = 0; f < count; ++f) fl.push_back(f);
  } else {
    for (auto& s : split(spec)) fl.push_back(uint32_t(std::stoul(s)));
  }
  return fl;
}

t0::Mode parse_mode(const std::string& m) {
  if (m == "hybrid64") return t0::Mode::Hybrid64;
  if (m == "mask64") return t0::Mode::Mask64;
  if (m == "analytic") return t0::Mode::Analytic;
  throw std::runtime_error("unknown mode " + m);
}

class Gpu {
 public:
  id<MTLDevice> dev;
  id<MTLCommandQueue> q;
  id<MTLRenderPipelineState> tile_pso, frag_pso;
  id<MTLComputePipelineState> cs8_pso, y5_pso;
  struct Slot {
    id<MTLBuffer> buf[5];  // uniforms, tiles, commands, data, paints (shared: the CPU writes them in place)
    id<MTLCommandBuffer> cb = nil;
  };
  std::vector<Slot> slots;
  id<MTLTexture> target = nil;
  id<MTLBuffer> y5 = nil, readback = nil;
  uint32_t W = 0, H = 0;

  explicit Gpu(uint32_t nslots) : slots(nslots) {
    dev = MTLCreateSystemDefaultDevice();
    if (!dev) throw std::runtime_error("no Metal device");
    q = [dev newCommandQueue];
    NSError* err = nil;
    MTLCompileOptions* opt = [MTLCompileOptions new];
    opt.mathMode = MTLMathModeSafe;
    id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:kH1MtlSource] options:opt error:&err];
    if (!lib) throw std::runtime_error(std::string("MSL: ") + err.localizedDescription.UTF8String);
    MTLTileRenderPipelineDescriptor* td = [MTLTileRenderPipelineDescriptor new];
    td.tileFunction = [lib newFunctionWithName:@"tile_resolve"];
    td.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    td.threadgroupSizeMatchesTileSize = YES;
    tile_pso = [dev newRenderPipelineStateWithTileDescriptor:td options:MTLPipelineOptionNone reflection:nil error:&err];
    if (!tile_pso) throw std::runtime_error(std::string("tile pipeline: ") + err.localizedDescription.UTF8String);
    MTLRenderPipelineDescriptor* rd = [MTLRenderPipelineDescriptor new];
    rd.vertexFunction = [lib newFunctionWithName:@"fullscreen_vertex"];
    rd.fragmentFunction = [lib newFunctionWithName:@"frag_resolve"];
    rd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    frag_pso = [dev newRenderPipelineStateWithDescriptor:rd error:&err];
    if (!frag_pso) throw std::runtime_error(std::string("fragment pipeline: ") + err.localizedDescription.UTF8String);
    cs8_pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cs_rgba8"] error:&err];
    y5_pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cs_y5"] error:&err];
    if (!cs8_pso || !y5_pso) throw std::runtime_error("compute pipelines");
  }

  void ensure_target(uint32_t w, uint32_t h) {
    if (w == W && h == H) return;
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                 width:w height:h mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    target = [dev newTextureWithDescriptor:d];
    y5 = [dev newBufferWithLength:size_t(w) * h * 16 options:MTLResourceStorageModePrivate];
    readback = [dev newBufferWithLength:size_t(w) * h * 16 options:MTLResourceStorageModeShared];
    W = w;
    H = h;
  }

  // Writes the strip buffer into the slot's shared buffers (growing them).
  void stage(uint32_t s, const t0::StripBuffer& sb, const std::array<float, 4>& bg) {
    Slot& sl = slots[s];
    if (sl.cb) [sl.cb waitUntilCompleted];
    Uniforms u{};
    u.tiles_x = uint32_t(sb.tiles_x);
    u.wide_w = uint32_t(sb.wide_w);
    u.width = uint32_t(sb.width);
    u.height = uint32_t(sb.height);
    for (int k = 0; k < 4; ++k) u.bg[k] = bg[size_t(k)];
    u.sample_bits = sb.sample_bits;
    const void* src[5] = {&u, sb.tiles.data(), sb.commands.data(), sb.data.data(), sb.paints.data()};
    const size_t n[5] = {sizeof u, sb.tiles.size() * 4, sb.commands.size() * 4, sb.data.size() * 4, sb.paints.size() * 48};
    for (int k = 0; k < 5; ++k) {
      if (!sl.buf[k] || sl.buf[k].length < std::max<size_t>(n[k], 16)) {
        size_t cap = 4096;
        while (cap < n[k]) cap <<= 1;
        sl.buf[k] = [dev newBufferWithLength:cap options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined];
      }
      if (n[k]) std::memcpy(sl.buf[k].contents, src[k], n[k]);
    }
  }

  // Records the variant for slot s and commits; returns the command buffer.
  id<MTLCommandBuffer> run(uint32_t s, const std::string& variant, bool readback_out) {
    Slot& sl = slots[s];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    if (variant == "tile" || variant == "frag") {
      MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
      rp.colorAttachments[0].texture = target;
      rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
      rp.colorAttachments[0].storeAction = MTLStoreActionStore;
      if (variant == "tile") {
        rp.tileWidth = 32;
        rp.tileHeight = 32;
      }
      id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
      if (variant == "tile") {
        [e setRenderPipelineState:tile_pso];
        for (int k = 0; k < 5; ++k) [e setTileBuffer:sl.buf[k] offset:0 atIndex:NSUInteger(k)];
        [e dispatchThreadsPerTile:MTLSizeMake(32, 32, 1)];
      } else {
        [e setRenderPipelineState:frag_pso];
        for (int k = 0; k < 5; ++k) [e setFragmentBuffer:sl.buf[k] offset:0 atIndex:NSUInteger(k)];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
      }
      [e endEncoding];
    } else {
      id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
      [e setComputePipelineState:variant == "cs8" ? cs8_pso : y5_pso];
      for (int k = 0; k < 5; ++k) [e setBuffer:sl.buf[k] offset:0 atIndex:NSUInteger(k)];
      if (variant == "cs8") [e setTexture:target atIndex:0];
      else [e setBuffer:y5 offset:0 atIndex:5];
      [e dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(32, 8, 1)];
      [e endEncoding];
    }
    if (readback_out) {
      id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
      if (variant == "y5") [b copyFromBuffer:y5 sourceOffset:0 toBuffer:readback destinationOffset:0 size:size_t(W) * H * 16];
      else
        [b copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
                  toBuffer:readback destinationOffset:0 destinationBytesPerRow:size_t(W) * 4 destinationBytesPerImage:size_t(W) * H * 4];
      [b endEncoding];
    }
    [cb commit];
    sl.cb = cb;
    return cb;
  }
};

int cmd_check(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  const std::array<float, 4> bg = perf::pdl::background(file);
  t0::ThreadPool pool(a.threads);
  t0::StripBuilder builder(pool);
  Gpu g(1);
  std::fprintf(stderr, "device: %s\n", g.dev.name.UTF8String);
  int bad = 0;
  const auto variants = split(a.variants);
  for (auto& ss : split(a.scales)) {
    const float scale = std::stof(ss);
    const auto fl = frame_list(a.frames, file.frame_count);
    std::vector<std::vector<uint64_t>> first(fl.size(), std::vector<uint64_t>(variants.size(), 0));
    for (int pass = 0; pass <= a.repeat; ++pass) {
      std::vector<size_t> order(fl.size());
      for (size_t i = 0; i < order.size(); ++i) order[i] = i;
      if (pass) std::shuffle(order.begin(), order.end(), std::mt19937(uint32_t(77 + pass)));
      for (size_t oi : order) {
        const uint32_t f = fl[oi];
        t0::DisplayList dl = perf::pdl::frame(file, f, scale);
        t0::StripBuffer sb;
        t0::Config cfg;
        cfg.mode = parse_mode(a.mode);
        cfg.wide_w = a.wide;
        builder.build(dl, cfg, sb);
        g.ensure_target(uint32_t(sb.width), uint32_t(sb.height));
        t0::Overlay exp;
        if (pass == 0) t0::resolve(sb, pool, exp);
        g.stage(0, sb, bg);
        for (size_t vi = 0; vi < variants.size(); ++vi) {
          const std::string& v = variants[vi];
          id<MTLCommandBuffer> cb = g.run(0, v, true);
          [cb waitUntilCompleted];
          if (cb.status != MTLCommandBufferStatusCompleted) throw std::runtime_error("command buffer failed: " + v);
          const size_t n = size_t(sb.width) * size_t(sb.height);
          const size_t bytes = v == "y5" ? n * 16 : n * 4;
          const uint64_t h = fnv(g.readback.contents, bytes);
          if (pass > 0) {
            if (h != first[oi][vi]) {
              ++bad;
              std::printf("{\"frame\": %u, \"scale\": %s, \"variant\": \"%s\", \"pass\": %d, \"repeat\": \"output differs\"}\n", f,
                          ss.c_str(), v.c_str(), pass);
            }
            continue;
          }
          first[oi][vi] = h;
          uint64_t exact = 0, off1 = 0, worse = 0, bs_diff = 0;
          int maxd = 0;
          if (v == "y5") {
            const uint16_t* hp = static_cast<const uint16_t*>(g.readback.contents);
            for (size_t q = 0; q < n; ++q) {
              int d = 0;
              for (int k = 0; k < 4; ++k) {
                float gv = half_to_float(hp[8 * q + size_t(k)]);
                auto code = [](float x) { return int(std::floor(std::clamp(x, 0.f, 1.f) * 255.f + 0.5f)); };
                d = std::max(d, std::abs(code(gv) - code(exp.rgba[4 * q + size_t(k)])));
              }
              bool bsd = false;
              for (int k = 0; k < 4; ++k) bsd |= hp[8 * q + 4 + size_t(k)] != to_half(exp.alpha_at[4 * q + size_t(k)]);
              bs_diff += bsd;
              maxd = std::max(maxd, d);
              (d == 0 ? exact : d == 1 ? off1 : worse)++;
            }
          } else {
            const uint8_t* px = static_cast<const uint8_t*>(g.readback.contents);
            for (size_t q = 0; q < n; ++q) {
              int d = 0;
              const float* c = &exp.rgba[4 * q];
              for (int k = 0; k < 4; ++k) {
                float fv = c[k] + (1.f - c[3]) * bg[size_t(k)];
                int ref = int(std::nearbyint(std::clamp(fv, 0.f, 1.f) * 255.f));
                d = std::max(d, std::abs(int(px[4 * q + size_t(k)]) - ref));
              }
              maxd = std::max(maxd, d);
              (d == 0 ? exact : d == 1 ? off1 : worse)++;
            }
          }
          const bool ok = worse == 0 && bs_diff == 0;
          bad += !ok;
          std::printf("{\"frame\": %u, \"scale\": %s, \"mode\": \"%s\", \"wide\": %d, \"variant\": \"%s\", \"pixels\": %zu, "
                      "\"exact\": %llu, \"one_code\": %llu, \"worse\": %llu, \"max_code\": %d, \"bs_diff\": %llu, \"hash\": \"%016llx\"}\n",
                      f, ss.c_str(), a.mode.c_str(), a.wide, v.c_str(), n, (unsigned long long)exact, (unsigned long long)off1,
                      (unsigned long long)worse, maxd, (unsigned long long)bs_diff, (unsigned long long)h);
          std::fflush(stdout);
        }
      }
    }
    if (a.repeat)
      std::printf("{\"scale\": %s, \"repeats\": %d, \"order\": \"shuffled\", \"repeat_identity\": \"%s\"}\n", ss.c_str(), a.repeat,
                  bad ? "see above" : "every frame and variant identical");
  }
  return bad ? 1 : 0;
}

int cmd_replay(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  const std::array<float, 4> bg = perf::pdl::background(file);
  t0::ThreadPool pool(a.threads);
  t0::StripBuilder builder(pool);
  const uint32_t K = uint32_t(std::max(1, a.slots));
  Gpu g(K);
  for (auto& ss : split(a.scales)) {
    const float scale = std::stof(ss);
    const auto fl = frame_list(a.frames, file.frame_count);
    t0::Config cfg;
    cfg.mode = parse_mode(a.mode);
    cfg.wide_w = a.wide;
    for (const std::string& v : split(a.variants)) {
      std::vector<double> gpu;
      const size_t samples = std::min(fl.size(), size_t(std::max(1, a.samples)));
      t0::StripBuffer sb;
      for (size_t k = 0; k < samples; ++k) {
        builder.build(perf::pdl::frame(file, fl[k * fl.size() / samples], scale), cfg, sb);
        g.ensure_target(uint32_t(sb.width), uint32_t(sb.height));
        g.stage(0, sb, bg);
        std::vector<id<MTLCommandBuffer>> cbs;
        for (int r = 0; r < std::max(2, a.sustain); ++r) cbs.push_back(g.run(0, v, false));
        [cbs.back() waitUntilCompleted];
        std::vector<double> t;
        for (size_t i = cbs.size() / 2; i < cbs.size(); ++i) t.push_back((cbs[i].GPUEndTime - cbs[i].GPUStartTime) * 1e3);
        gpu.push_back(median(t));
      }
      std::vector<double> strip_ms, copy_ms;
      double t0p = now_ms();
      uint32_t slot = 0;
      for (uint32_t f : fl) {
        double ta = now_ms();
        builder.build(perf::pdl::frame(file, f, scale), cfg, sb);
        double tb = now_ms();
        g.stage(slot, sb, bg);
        double tc = now_ms();
        g.run(slot, v, false);
        strip_ms.push_back(tb - ta);
        copy_ms.push_back(tc - tb);
        slot = (slot + 1) % K;
      }
      for (auto& sl : g.slots)
        if (sl.cb) [sl.cb waitUntilCompleted];
      const double wall = now_ms() - t0p;
      std::printf("{\"ws\": \"h1\", \"variant\": \"metal-%s\", \"regime\": \"per-frame\", \"workload\": \"%s\", \"width\": %d, "
                  "\"height\": %d, \"frames\": %zu, \"batch\": 1, \"threads\": %d, \"mode\": \"%s\", \"wide\": %d, "
                  "\"cpu_ms\": {\"strips_and_display_list\": %.3f, \"copy_to_shared\": %.3f}, \"cpu_total_ms\": %.3f, "
                  "\"gpu_ms\": {\"resolve\": %.4f}, \"gpu_total_ms\": %.4f, \"pipelined_fps\": %.1f, \"slots\": %u, "
                  "\"backend\": \"metal\", \"adapter\": \"%s\", \"commit\": \"%s\", \"uptime_token\": \"%s\"}\n",
                  v.c_str(), a.workload.c_str(), sb.width, sb.height, fl.size(), pool.size(), a.mode.c_str(), a.wide,
                  median(strip_ms), median(copy_ms), median(strip_ms) + median(copy_ms), median(gpu), median(gpu),
                  double(fl.size()) * 1000.0 / wall, K, g.dev.name.UTF8String, a.commit.c_str(), a.token.c_str());
      std::fflush(stdout);
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  @autoreleasepool {
    try {
      if (argc < 3) {
        std::fprintf(stderr, "usage: h1mtl check|replay FILE.pdl [options] (see the source header)\n");
        return 2;
      }
      Args a;
      a.cmd = argv[1];
      a.file = argv[2];
      for (int i = 3; i < argc; ++i) {
        std::string k = argv[i];
        auto next = [&]() -> std::string {
          if (i + 1 >= argc) throw std::runtime_error("missing value for " + k);
          return argv[++i];
        };
        if (k == "--frames") a.frames = next();
        else if (k == "--scales") a.scales = next();
        else if (k == "--wide") a.wide = std::stoi(next());
        else if (k == "--mode") a.mode = next();
        else if (k == "--threads") a.threads = std::stoi(next());
        else if (k == "--repeat") a.repeat = std::stoi(next());
        else if (k == "--slots") a.slots = std::stoi(next());
        else if (k == "--sustain") a.sustain = std::stoi(next());
        else if (k == "--samples") a.samples = std::stoi(next());
        else if (k == "--workload") a.workload = next();
        else if (k == "--commit") a.commit = next();
        else if (k == "--token") a.token = next();
        else if (k == "--variants") a.variants = next();
        else throw std::runtime_error("unknown option " + k);
      }
      if (a.cmd == "check") return cmd_check(a);
      if (a.cmd == "replay") return cmd_replay(a);
      throw std::runtime_error("unknown command " + a.cmd);
    } catch (const std::exception& e) {
      std::fprintf(stderr, "h1mtl: %s\n", e.what());
      return 2;
    }
  }
}
