// h1mtl: production's Tier 0 strips resolved on Apple GPUs straight to the final colour (a 2D-only frame: the
// overlay over the scene's background, written once, every pixel), against production's Y5 compute form.
//
//   h1mtl check FILE.pdl [--frames LIST|all|every:N] [--scales LIST] [--wides LIST] [--mode M] [--threads N]
//                        [--repeat R] [--reuse] [--variants LIST]
//       Per frame and wide-tile width, every variant against production's CPU mirror (Overlay floats):
//         final colour (tile*, frag, cs8*): q(c + (1 - c.a) * bg) per channel, c the mirror's premultiplied
//           sRGB-encoded colour, bg the file's opaque background / 255, float32 without fusion, q(x) =
//           floor(clamp(x, 0, 1) * 255 + 0.5) (round half up: the rule the M2 Pro's RGBA8Unorm store matches);
//           within one code, the exact count reported (and, as diagnostics, under round half even and fused);
//         Y5 (y5): b_s halves identical to production's rounding (to_half) of the mirror, colour within one code.
//       Every variant's output bytes must be identical at every width in --wides (production: output-neutral).
//       --repeat R reruns the frames in a shuffled order R times and requires identical bytes. --reuse: frames
//       whose geometry key equals the previous frame's reuse its strips with the paints rebuilt (the paint-only
//       class); the reused strip buffer must equal a fresh build's (same_content) and is what the GPU resolves.
//   h1mtl replay FILE.pdl [--frames ...] [--scales LIST] [--wides LIST] [--threads N] [--slots K] [--sustain R]
//                         [--samples S] [--workload NAME] [--commit C] [--token T] [--variants LIST] [--reuse]
//       Per width and variant: GPU time at a sustained clock (command buffer GPU start/end, each sampled frame
//       submitted `sustain` times back to back, median of the second half) and the pipelined rate (CPU strip build
//       or reuse, copy into the slot's shared buffers, encode, K frames in flight). BRIEF-COMMON's JSON lines.
//       With --reuse a slot whose strips came from the same geometry receives only the paints.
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

#include "../src/geom.h"
#include "h1mtl_msl.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"

using namespace palladion;
namespace t0 = palladion::render::tier0;
namespace h1 = tier0n::h1;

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
                         variants = "tile,tileb,tile2,frag,cs8,cs8b,y5,y5b,y5c", wides = "64";
  int threads = 0, repeat = 0, slots = 3, sustain = 20, samples = 12;
  bool reuse = false;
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

// prepare()'s paints (strips.cpp) for a list whose geometry key equals the one `sb` was built from.
void refresh_paints(const t0::DisplayList& list, t0::StripBuffer& sb) {
  size_t n = 0;
  for (const t0::Draw& d : list.draws) {
    const auto& c = d.color;
    if (c[3] == 0 || d.path->empty()) continue;
    if (n >= sb.paints.size()) throw std::logic_error("refresh_paints: the visible set grew");
    t0::Paint p;
    p.flags = c[3] == 1.f ? t0::kPaintOpaque : 0;
    p.entity = d.entity;
    for (int k = 0; k < 4; ++k) p.color[k] = c[size_t(k)] == 0.f ? 0.f : c[size_t(k)];
    for (int k = 0; k < 4; ++k) p.fixed[k] = t0::to_fixed(p.color[k]);
    sb.paints[n++] = p;
  }
  if (n != sb.paints.size()) throw std::logic_error("refresh_paints: the visible set shrank");
}

// Strips for one frame: built, or (reuse) the previous frame's with the paints rebuilt when the geometry key holds.
struct Strips {
  t0::StripBuilder* builder;
  bool reuse = false;
  t0::StripBuffer sb;
  h1::GeomKey key;
  uint64_t generation = 0;  // changes whenever the strip words change
  bool have = false, reused = false;
  double build_ms = 0;
  void make(const t0::DisplayList& dl, const t0::Config& cfg) {
    const double t0m = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    reused = false;
    if (reuse) {
      h1::GeomKey k = h1::geom_key(dl);
      if (have && k == key) {
        refresh_paints(dl, sb);
        reused = true;
      } else {
        builder->build(dl, cfg, sb);
        key = std::move(k);
        ++generation;
      }
    } else {
      builder->build(dl, cfg, sb);
      ++generation;
    }
    have = true;
    build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count() - t0m;
  }
  void reset() { have = false; }
};

class Gpu {
 public:
  id<MTLDevice> dev;
  id<MTLCommandQueue> q;
  id<MTLRenderPipelineState> tile_pso, tileb_pso, frag_pso, tile_simple_pso, tile_complex_pso, tile_bg_pso;
  id<MTLComputePipelineState> cs8_pso, y5_pso, cs8b_pso, y5b_pso, compose_pso;
  struct Slot {
    id<MTLBuffer> buf[5];  // uniforms, tiles, commands, data, paints (shared: the CPU writes them in place)
    id<MTLCommandBuffer> cb = nil;
    uint64_t generation = 0;  // the strip words this slot holds (Strips::generation; 0: none)
  };
  uint32_t tile_w = 32, tile_h = 32;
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
    td.tileFunction = [lib newFunctionWithName:@"tile_resolve_b"];
    tileb_pso = [dev newRenderPipelineStateWithTileDescriptor:td options:MTLPipelineOptionNone reflection:nil error:&err];
    if (!tileb_pso) throw std::runtime_error(std::string("tile_b pipeline: ") + err.localizedDescription.UTF8String);
    td.tileFunction = [lib newFunctionWithName:@"tile_simple_b"];
    tile_simple_pso = [dev newRenderPipelineStateWithTileDescriptor:td options:MTLPipelineOptionNone reflection:nil error:&err];
    td.tileFunction = [lib newFunctionWithName:@"tile_complex_b"];
    tile_complex_pso = [dev newRenderPipelineStateWithTileDescriptor:td options:MTLPipelineOptionNone reflection:nil error:&err];
    td.tileFunction = [lib newFunctionWithName:@"tile_bg"];
    tile_bg_pso = [dev newRenderPipelineStateWithTileDescriptor:td options:MTLPipelineOptionNone reflection:nil error:&err];
    if (!tile_simple_pso || !tile_complex_pso || !tile_bg_pso) throw std::runtime_error("tile2 pipelines");
    // The threadgroup is the tile: as tall as the pipeline's thread limit allows (32 x 32, 32 x 16 or 16 x 16).
    const NSUInteger mt = std::min({tile_pso.maxTotalThreadsPerThreadgroup, tileb_pso.maxTotalThreadsPerThreadgroup,
                                    tile_complex_pso.maxTotalThreadsPerThreadgroup, tile_simple_pso.maxTotalThreadsPerThreadgroup});
    if (mt >= 1024) { tile_w = 32; tile_h = 32; }
    else if (mt >= 512) { tile_w = 32; tile_h = 16; }
    else if (mt >= 256) { tile_w = 16; tile_h = 16; }
    else throw std::runtime_error("tile pipeline allows fewer than 256 threads");
    MTLRenderPipelineDescriptor* rd = [MTLRenderPipelineDescriptor new];
    rd.vertexFunction = [lib newFunctionWithName:@"fullscreen_vertex"];
    rd.fragmentFunction = [lib newFunctionWithName:@"frag_resolve"];
    rd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    frag_pso = [dev newRenderPipelineStateWithDescriptor:rd error:&err];
    if (!frag_pso) throw std::runtime_error(std::string("fragment pipeline: ") + err.localizedDescription.UTF8String);
    cs8_pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cs_rgba8"] error:&err];
    y5_pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cs_y5"] error:&err];
    cs8b_pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cs_rgba8_b"] error:&err];
    y5b_pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cs_y5_b"] error:&err];
    compose_pso = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"cs_compose"] error:&err];
    if (!cs8_pso || !y5_pso || !cs8b_pso || !y5b_pso || !compose_pso) throw std::runtime_error("compute pipelines");
    if (cs8b_pso.maxTotalThreadsPerThreadgroup < 256 || y5b_pso.maxTotalThreadsPerThreadgroup < 256)
      throw std::runtime_error("compute pipelines allow fewer than 256 threads");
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

  // Writes the strip buffer into the slot's shared buffers (growing them); only the uniforms and paints when the
  // slot already holds this generation's strip words. Returns the bytes written.
  size_t stage(uint32_t s, const t0::StripBuffer& sb, const std::array<float, 4>& bg, uint64_t generation) {
    Slot& sl = slots[s];
    if (sl.cb) [sl.cb waitUntilCompleted];
    const bool words = generation == 0 || sl.generation != generation;
    Uniforms u{};
    u.tiles_x = uint32_t(sb.tiles_x);
    u.wide_w = uint32_t(sb.wide_w);
    u.width = uint32_t(sb.width);
    u.height = uint32_t(sb.height);
    for (int k = 0; k < 4; ++k) u.bg[k] = bg[size_t(k)];
    u.sample_bits = sb.sample_bits;
    const void* src[5] = {&u, sb.tiles.data(), sb.commands.data(), sb.data.data(), sb.paints.data()};
    const size_t n[5] = {sizeof u, sb.tiles.size() * 4, sb.commands.size() * 4, sb.data.size() * 4, sb.paints.size() * 48};
    size_t bytes = 0;
    for (int k = 0; k < 5; ++k) {
      if (!words && k >= 1 && k <= 3) continue;
      bytes += n[k];
      if (!sl.buf[k] || sl.buf[k].length < std::max<size_t>(n[k], 16)) {
        size_t cap = 4096;
        while (cap < n[k]) cap <<= 1;
        sl.buf[k] = [dev newBufferWithLength:cap options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined];
      }
      if (n[k]) std::memcpy(sl.buf[k].contents, src[k], n[k]);
    }
    sl.generation = generation;
    return bytes;
  }

  // Records the variant for slot s and commits; returns the command buffer.
  id<MTLCommandBuffer> run(uint32_t s, const std::string& variant, bool readback_out) {
    Slot& sl = slots[s];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    const bool two = variant == "tile2", y5c = variant == "y5c", bgonly = variant == "tilebg";
    const bool blk = two || y5c || (variant.size() > 1 && variant.back() == 'b');
    const std::string base = (two || bgonly) ? "tile" : y5c ? "y5" : blk ? variant.substr(0, variant.size() - 1) : variant;
    if (base == "tile" || base == "frag") {
      MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
      rp.colorAttachments[0].texture = target;
      rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
      rp.colorAttachments[0].storeAction = MTLStoreActionStore;
      if (base == "tile") {
        rp.tileWidth = tile_w;
        rp.tileHeight = tile_h;
      }
      id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
      if (bgonly) {
        [e setRenderPipelineState:tile_bg_pso];
        [e setTileBuffer:sl.buf[0] offset:0 atIndex:0];
        [e dispatchThreadsPerTile:MTLSizeMake(tile_w, tile_h, 1)];
      } else if (two) {
        for (int k = 0; k < 5; ++k) [e setTileBuffer:sl.buf[k] offset:0 atIndex:NSUInteger(k)];
        [e setRenderPipelineState:tile_simple_pso];
        [e dispatchThreadsPerTile:MTLSizeMake(tile_w, tile_h, 1)];
        [e setRenderPipelineState:tile_complex_pso];
        [e dispatchThreadsPerTile:MTLSizeMake(tile_w, tile_h, 1)];
      } else if (base == "tile") {
        [e setRenderPipelineState:blk ? tileb_pso : tile_pso];
        for (int k = 0; k < 5; ++k) [e setTileBuffer:sl.buf[k] offset:0 atIndex:NSUInteger(k)];
        [e dispatchThreadsPerTile:MTLSizeMake(tile_w, tile_h, 1)];
      } else {
        [e setRenderPipelineState:frag_pso];
        for (int k = 0; k < 5; ++k) [e setFragmentBuffer:sl.buf[k] offset:0 atIndex:NSUInteger(k)];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
      }
      [e endEncoding];
    } else {
      id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
      if (base != "cs8" && base != "y5") throw std::runtime_error("unknown variant " + variant);
      [e setComputePipelineState:base == "cs8" ? (blk ? cs8b_pso : cs8_pso) : (blk ? y5b_pso : y5_pso)];
      for (int k = 0; k < 5; ++k) [e setBuffer:sl.buf[k] offset:0 atIndex:NSUInteger(k)];
      if (base == "cs8") [e setTexture:target atIndex:0];
      else [e setBuffer:y5 offset:0 atIndex:5];
      if (blk)  // whole groups: a thread's pixel is not its grid position
        [e dispatchThreadgroups:MTLSizeMake((W + 31) / 32, (H + 7) / 8, 1) threadsPerThreadgroup:MTLSizeMake(32, 8, 1)];
      else
        [e dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(32, 8, 1)];
      if (y5c) {  // the composite reads every record the resolve wrote
        [e memoryBarrierWithScope:MTLBarrierScopeBuffers];
        [e setComputePipelineState:compose_pso];
        [e setTexture:target atIndex:0];
        [e dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(32, 8, 1)];
      }
      [e endEncoding];
    }
    if (readback_out) {
      id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
      if (base == "y5" && !y5c) [b copyFromBuffer:y5 sourceOffset:0 toBuffer:readback destinationOffset:0 size:size_t(W) * H * 16];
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

std::string load_average() {
  double l[3] = {0, 0, 0};
  getloadavg(l, 3);
  char b[96];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}
std::string os_version() {
  return std::string(NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String);
}

// One frame's output compared with the mirror; returns whether it passes.
struct Cmp {
  uint64_t exact = 0, off1 = 0, worse = 0, bs_diff = 0;
  int maxd = 0;
  // Diagnostics for the final colour: exact matches under other candidate rules (fused c + (1 - a) bg; round half
  // up instead of half even), to name the device's rule.
  uint64_t exact_fma = 0, exact_rne = 0, exact_fma_rne = 0;
};
Cmp compare(const std::string& vv, const void* out, const t0::Overlay& exp, size_t n, const std::array<float, 4>& bg) {
  Cmp r;
  const std::string v = vv == "y5b" ? "y5" : vv;
  auto code_rne = [](float x) { return int(std::nearbyint(std::clamp(x, 0.f, 1.f) * 255.f)); };
  if (v == "y5") {
    const uint16_t* hp = static_cast<const uint16_t*>(out);
    for (size_t q = 0; q < n; ++q) {
      int d = 0;
      for (int k = 0; k < 4; ++k)
        d = std::max(d, std::abs(code_rne(half_to_float(hp[8 * q + size_t(k)])) - code_rne(exp.rgba[4 * q + size_t(k)])));
      bool bsd = false;
      for (int k = 0; k < 4; ++k) bsd |= hp[8 * q + 4 + size_t(k)] != to_half(exp.alpha_at[4 * q + size_t(k)]);
      r.bs_diff += bsd;
      r.maxd = std::max(r.maxd, d);
      (d == 0 ? r.exact : d == 1 ? r.off1 : r.worse)++;
    }
  } else {
    const uint8_t* px = static_cast<const uint8_t*>(out);
    auto code_rhu = [](float x) { return int(std::floor(std::clamp(x, 0.f, 1.f) * 255.f + 0.5f)); };
    for (size_t q = 0; q < n; ++q) {
      int d = 0;
      bool e_fma = true, e_rne = true, e_fr = true;
      const float* c = &exp.rgba[4 * q];
      for (int k = 0; k < 4; ++k) {
        volatile float om = 1.f - c[3];
        volatile float prod = om * bg[size_t(k)];
        const float fv = c[k] + prod;  // no fusion: the product is rounded on its own
        const float ff = std::fmaf(1.f - c[3], bg[size_t(k)], c[k]);
        const int g = int(px[4 * q + size_t(k)]);
        d = std::max(d, std::abs(g - code_rhu(fv)));
        e_fma &= g == code_rhu(ff);
        e_rne &= g == code_rne(fv);
        e_fr &= g == code_rne(ff);
      }
      r.exact_fma += e_fma;
      r.exact_rne += e_rne;
      r.exact_fma_rne += e_fr;
      r.maxd = std::max(r.maxd, d);
      (d == 0 ? r.exact : d == 1 ? r.off1 : r.worse)++;
    }
  }
  return r;
}

int cmd_check(const Args& a) {
  perf::pdl::File file = perf::pdl::read(a.file);
  const std::array<float, 4> bg = perf::pdl::background(file);
  t0::ThreadPool pool(a.threads);
  t0::StripBuilder builder(pool);
  Gpu g(1);
  std::fprintf(stderr, "device: %s, tile %ux%u (max %lu threads)\n", g.dev.name.UTF8String, g.tile_w, g.tile_h,
               (unsigned long)g.tile_pso.maxTotalThreadsPerThreadgroup);
  int bad = 0;
  const auto variants = split(a.variants);
  const auto wides = split(a.wides);
  for (auto& ss : split(a.scales)) {
    const float scale = std::stof(ss);
    const auto fl = frame_list(a.frames, file.frame_count);
    // first[frame][variant]: the output hash every width and every repeat must reproduce.
    std::vector<std::vector<uint64_t>> first(fl.size(), std::vector<uint64_t>(variants.size(), 0));
    uint64_t reused_frames = 0;
    for (size_t wi = 0; wi < wides.size(); ++wi) {
      t0::Config cfg;
      cfg.mode = parse_mode(a.mode);
      cfg.wide_w = std::stoi(wides[wi]);
      for (int pass = 0; pass <= a.repeat; ++pass) {
        std::vector<size_t> order(fl.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        if (pass) std::shuffle(order.begin(), order.end(), std::mt19937(uint32_t(77 + pass)));
        Strips st{&builder, a.reuse && pass == 0};
        for (size_t oi : order) {
          const uint32_t f = fl[oi];
          t0::DisplayList dl = perf::pdl::frame(file, f, scale);
          st.make(dl, cfg);
          const size_t n = size_t(st.sb.width) * size_t(st.sb.height);
          t0::Overlay exp;
          const bool full = pass == 0 && wi == 0;
          if (st.reused) {
            t0::StripBuffer fresh;
            builder.build(dl, cfg, fresh);
            if (!st.sb.same_content(fresh)) {
              ++bad;
              std::printf("{\"frame\": %u, \"scale\": %s, \"wide\": %d, \"reuse\": \"reused strips differ from a fresh build\"}\n", f,
                          ss.c_str(), cfg.wide_w);
            }
            ++reused_frames;
          }
          if (full) t0::resolve(st.sb, pool, exp);
          g.ensure_target(uint32_t(st.sb.width), uint32_t(st.sb.height));
          g.stage(0, st.sb, bg, 0);
          for (size_t vi = 0; vi < variants.size(); ++vi) {
            const std::string& v = variants[vi];
            id<MTLCommandBuffer> cb = g.run(0, v, true);
            [cb waitUntilCompleted];
            if (cb.status != MTLCommandBufferStatusCompleted)
              throw std::runtime_error("command buffer failed: " + v + (cb.error ? std::string(" ") + cb.error.localizedDescription.UTF8String : ""));
            const size_t bytes = (v == "y5" || v == "y5b") ? n * 16 : n * 4;
            const uint64_t h = fnv(g.readback.contents, bytes);
            if (!full) {
              if (h != first[oi][vi]) {
                ++bad;
                std::printf("{\"frame\": %u, \"scale\": %s, \"wide\": %d, \"variant\": \"%s\", \"pass\": %d, \"identity\": \"%s\"}\n", f,
                            ss.c_str(), cfg.wide_w, v.c_str(), pass, pass ? "differs on a repeat" : "differs from the first width");
              }
              continue;
            }
            first[oi][vi] = h;
            const Cmp r = compare(v, g.readback.contents, exp, n, bg);
            const bool ok = r.worse == 0 && r.bs_diff == 0;
            bad += !ok;
            // Every final-colour variant runs the same per-pixel arithmetic: their bytes must agree; so must y5 and y5b.
            // y5c's colour passes through halves: its own group.
            auto group = [](const std::string& x) { return x == "y5" || x == "y5b" ? 1 : x == "y5c" ? 2 : 0; };
            for (size_t wj = 0; wj < vi; ++wj) {
              if (group(v) == group(variants[wj]) && first[oi][wj] != h) {
                ++bad;
                std::printf("{\"frame\": %u, \"scale\": %s, \"variant\": \"%s\", \"identity\": \"differs from %s\"}\n", f, ss.c_str(),
                            v.c_str(), variants[wj].c_str());
              }
            }
            std::printf("{\"frame\": %u, \"scale\": %s, \"mode\": \"%s\", \"wide\": %d, \"variant\": \"%s\", \"reused\": %s, "
                        "\"pixels\": %zu, \"exact\": %llu, \"one_code\": %llu, \"worse\": %llu, \"max_code\": %d, \"bs_diff\": %llu, "
                        "\"exact_fma\": %llu, \"exact_rne\": %llu, \"exact_fma_rne\": %llu, \"hash\": \"%016llx\"}\n",
                        f, ss.c_str(), a.mode.c_str(), cfg.wide_w, v.c_str(), st.reused ? "true" : "false", n,
                        (unsigned long long)r.exact, (unsigned long long)r.off1, (unsigned long long)r.worse, r.maxd,
                        (unsigned long long)r.bs_diff, (unsigned long long)r.exact_fma, (unsigned long long)r.exact_rne,
                        (unsigned long long)r.exact_fma_rne, (unsigned long long)h);
            std::fflush(stdout);
          }
        }
      }
    }
    std::printf("{\"scale\": %s, \"frames\": %zu, \"wides\": \"%s\", \"repeats\": %d, \"reused_frames\": %llu, \"summary\": \"%s\"}\n",
                ss.c_str(), fl.size(), a.wides.c_str(), a.repeat, (unsigned long long)reused_frames,
                bad ? "FAILURES above" : "every variant within one code (b_s identical); identical across widths and repeats");
    std::fflush(stdout);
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
  const std::string adapter = g.dev.name.UTF8String, driver = os_version();
  for (auto& ss : split(a.scales)) {
    const float scale = std::stof(ss);
    const auto fl = frame_list(a.frames, file.frame_count);
    for (const std::string& ws : split(a.wides)) {
      t0::Config cfg;
      cfg.mode = parse_mode(a.mode);
      cfg.wide_w = std::stoi(ws);
      for (const std::string& v : split(a.variants)) {
        // GPU at a sustained clock: each sampled frame's strips resolved `sustain` times back to back.
        std::vector<double> gpu, gpu_rate;  // per command buffer span; back-to-back throughput (spans can overlap)
        const size_t samples = std::min(fl.size(), size_t(std::max(1, a.samples)));
        Strips st{&builder, false};
        for (size_t k = 0; k < samples; ++k) {
          st.make(perf::pdl::frame(file, fl[k * fl.size() / samples], scale), cfg);
          g.ensure_target(uint32_t(st.sb.width), uint32_t(st.sb.height));
          g.stage(0, st.sb, bg, 0);
          std::vector<id<MTLCommandBuffer>> cbs;
          for (int r = 0; r < std::max(2, a.sustain); ++r) cbs.push_back(g.run(0, v, false));
          [cbs.back() waitUntilCompleted];
          std::vector<double> t;
          for (size_t i = cbs.size() / 2; i < cbs.size(); ++i) {
            if (cbs[i].status != MTLCommandBufferStatusCompleted) throw std::runtime_error("command buffer failed: " + v);
            t.push_back((cbs[i].GPUEndTime - cbs[i].GPUStartTime) * 1e3);
          }
          gpu.push_back(median(t));
          const size_t h = cbs.size() / 2;
          gpu_rate.push_back((cbs.back().GPUEndTime - cbs[h].GPUStartTime) * 1e3 / double(cbs.size() - h));
        }
        for (auto& sl : g.slots) sl.generation = 0;
        // Pipelined: strips (built, or reused under --reuse), copied into the slot's shared buffers, resolved, K in flight.
        Strips sp{&builder, a.reuse};
        std::vector<double> strip_ms, copy_ms;
        double bytes = 0;
        uint64_t reused = 0;
        const double t0p = now_ms();
        uint32_t slot = 0;
        for (uint32_t f : fl) {
          const double ta = now_ms();
          t0::DisplayList dl = perf::pdl::frame(file, f, scale);
          sp.make(dl, cfg);
          const double tb = now_ms();
          bytes += double(g.stage(slot, sp.sb, bg, sp.generation));
          const double tc = now_ms();
          g.run(slot, v, false);
          strip_ms.push_back(tb - ta);
          copy_ms.push_back(tc - tb);
          reused += sp.reused;
          slot = (slot + 1) % K;
        }
        for (auto& sl : g.slots)
          if (sl.cb) [sl.cb waitUntilCompleted];
        const double wall = now_ms() - t0p;
        for (auto& sl : g.slots) sl.generation = 0;
        const double cpu_total = median(strip_ms) + median(copy_ms);
        std::printf("{\"ws\": \"h1\", \"variant\": \"metal-%s\", \"regime\": \"per-frame\", \"class\": \"%s\", \"workload\": \"%s\", "
                    "\"width\": %d, \"height\": %d, \"frames\": %zu, \"batch\": 1, \"threads\": %d, \"mode\": \"%s\", \"wide\": %d, "
                    "\"tile\": \"%ux%u\", \"geometry_reused_frames\": %llu, "
                    "\"cpu_ms\": {\"display_list_and_strips\": %.3f}, \"cpu_total_ms\": %.3f, \"upload_bytes\": %.0f, "
                    "\"upload_ms\": %.3f, \"gpu_ms\": {\"resolve\": %.4f}, \"gpu_total_ms\": %.4f, \"gpu_rate_ms\": %.4f, \"pipelined_fps\": %.1f, "
                    "\"slots\": %u, \"backend\": \"metal\", \"adapter\": \"%s\", \"driver\": \"%s\", \"load\": %s, "
                    "\"commit\": \"%s\", \"uptime_token\": \"%s\"}\n",
                    v.c_str(), a.reuse ? "paint-only" : "geometry-changed", a.workload.c_str(), st.sb.width, st.sb.height,
                    fl.size(), pool.size(), a.mode.c_str(), cfg.wide_w, g.tile_w, g.tile_h, (unsigned long long)reused,
                    median(strip_ms), cpu_total, bytes / double(fl.size()), median(copy_ms), median(gpu), median(gpu), median(gpu_rate),
                    double(fl.size()) * 1000.0 / wall, K, adapter.c_str(), driver.c_str(), load_average().c_str(),
                    a.commit.c_str(), a.token.c_str());
        std::fflush(stdout);
      }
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
        else if (k == "--wides" || k == "--wide") a.wides = next();
        else if (k == "--reuse") a.reuse = true;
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
