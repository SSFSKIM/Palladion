// s1metal: the S1 prototype on Metal (Apple GPUs). CPU sparse strips -> GPU resolve +
// minimal compositor, timed; optional encode through ffmpeg (hevc_videotoolbox) from NV12.
//
//   s1metal <file.pdl|--capture-in file.s1cap> --shaders <dir of slangc .metal output>
//     [--frames a:b] [--scale s] [--mode mask|hybrid|analytic] [--samples 64|256] [--kf K]
//     [--repeat r] [--out prefix] [--verify] [--pipeline] [--encode out.mp4] [--fmt 0|1]
//
// Default mode times each frame sequentially (CPU strips, upload, GPU) and prints JSON lines.
// --pipeline runs CPU strips of frame f+1 while the GPU renders frame f and reports throughput;
// with --encode the NV12 frames go to ffmpeg concurrently (end-to-end throughput).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <map>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "capture.h"
#include "image_io.h"
#include "resolve_cpu.h"
#include "strips.h"
#include "filter_plan.h"

using namespace s1;

static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static std::string read_file(const std::string& p) {
  std::ifstream f(p); std::stringstream ss; ss << f.rdbuf(); return ss.str();
}

struct FilterU { uint32_t w, h, src_off, dst_off, radius, woff, mode, factor, lw, lh, pad0, pad1; float dx, dy, pad2, pad3; float shadow[4]; };
static_assert(sizeof(FilterU) == 80, "FilterU");

struct Gpu {
  id<MTLDevice> dev;
  id<MTLCommandQueue> q;
  id<MTLComputePipelineState> resolve, simple, down, blur_h, blur_v, finish, nv12;
  size_t live_bytes = 0, peak_bytes = 0;

  id<MTLComputePipelineState> complex_ps() { return resolve; }
  id<MTLComputePipelineState> load(const std::string& path, const char* entry) {
    NSError* err = nil;
    MTLCompileOptions* o = [MTLCompileOptions new];
    o.mathMode = MTLMathModeSafe;
    o.languageVersion = MTLLanguageVersion3_1;
    std::string src = read_file(path);
    id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:src.c_str()] options:o error:&err];
    if (!lib) { fprintf(stderr, "compile %s: %s\n", path.c_str(), err.localizedDescription.UTF8String); exit(1); }
    id<MTLFunction> fn = [lib newFunctionWithName:[NSString stringWithUTF8String:entry]];
    if (!fn) { fprintf(stderr, "no entry %s in %s\n", entry, path.c_str()); exit(1); }
    id<MTLComputePipelineState> ps = [dev newComputePipelineStateWithFunction:fn error:&err];
    if (!ps) { fprintf(stderr, "pipeline %s: %s\n", entry, err.localizedDescription.UTF8String); exit(1); }
    return ps;
  }
};

struct Buf {
  id<MTLBuffer> b = nil;
  size_t cap = 0;
  void ensure(Gpu& g, size_t bytes) {
    bytes = std::max<size_t>(bytes, 16);
    if (bytes <= cap) return;
    size_t n = std::max(bytes, cap + cap / 2);
    n = (n + 4095) & ~size_t(4095);
    if (b) g.live_bytes -= cap;
    b = [g.dev newBufferWithLength:n options:MTLResourceStorageModeShared | MTLResourceHazardTrackingModeTracked];
    cap = n; g.live_bytes += n; g.peak_bytes = std::max(g.peak_bytes, g.live_bytes);
  }
  void* ptr() { return [b contents]; }
};

struct Set {  // one in-flight frame's buffers
  Buf cmds, data, paints, ramps, pool1, pool2, root, t1, t2, weights, nv12, dummy;
  int width = 0, height = 0;
  uint32_t root_words_per_px = 2, root_w = 0;
};

static bool g_exact_filters = false;
static void upload(Gpu& g, Set& s, const FrameBuffers& fb, int fmt, bool want_nv12, std::vector<float>& wscratch) {
  s.cmds.ensure(g, fb.cmds.size() * 4); memcpy(s.cmds.ptr(), fb.cmds.data(), fb.cmds.size() * 4);
  s.data.ensure(g, fb.data.size() * 4); memcpy(s.data.ptr(), fb.data.data(), fb.data.size() * 4);
  s.paints.ensure(g, fb.paints.size() * sizeof(GpuPaint)); memcpy(s.paints.ptr(), fb.paints.data(), fb.paints.size() * sizeof(GpuPaint));
  s.ramps.ensure(g, fb.ramps.size() * 4); memcpy(s.ramps.ptr(), fb.ramps.data(), fb.ramps.size() * 4);
  s.pool1.ensure(g, size_t(fb.pool_words[1]) * 4);
  s.pool2.ensure(g, size_t(fb.pool_words[2]) * 4);
  const Target& R = fb.targets[0];
  s.root_w = uint32_t(R.x1 - R.x0);
  s.root_words_per_px = fmt == 0 ? 2 : 3;
  s.root.ensure(g, size_t(R.x1 - R.x0) * (R.y1 - R.y0) * s.root_words_per_px * 4);
  size_t maxpx = 0;
  wscratch.clear();
  for (int ti : fb.order) {
    const Target& T = fb.targets[ti];
    if (!T.filter) continue;
    FilterPlan P = plan_filter(T, g_exact_filters);
    maxpx = std::max(maxpx, size_t(P.lw) * P.lh);
    gauss_weights(P.sigma_g, P.radius, wscratch);
  }
  s.t1.ensure(g, maxpx * 8); s.t2.ensure(g, maxpx * 8);
  s.weights.ensure(g, wscratch.size() * 4); if (!wscratch.empty()) memcpy(s.weights.ptr(), wscratch.data(), wscratch.size() * 4);
  s.dummy.ensure(g, 64);
  s.width = fb.width; s.height = fb.height;
  if (want_nv12) s.nv12.ensure(g, size_t(fb.width) * fb.height * 3 / 2);
}

static bool g_no_filter = false;
// In profile mode every pass gets its own command buffer, so GPU time can be split by pass kind.
struct Prof {
  bool on = false;
  id<MTLCommandQueue> q = nil;
  id<MTLComputeCommandEncoder> enc = nil;
  id<MTLCommandBuffer> cb = nil;
  std::vector<std::pair<std::string, id<MTLCommandBuffer>>> cbs;
  id<MTLComputeCommandEncoder> begin(const char* cat) {
    if (!on) return enc;
    if (enc) { [enc endEncoding]; [cb commit]; }
    cb = [q commandBuffer]; enc = [cb computeCommandEncoder];
    cbs.push_back({cat, cb});
    return enc;
  }
  void end() { if (on && enc) { [enc endEncoding]; [cb commit]; [cb waitUntilCompleted]; enc = nil; } }
};
static Prof g_prof;
static void encode_frame(Gpu& g, Set& s, const FrameBuffers& fb, int fmt, bool want_nv12, id<MTLComputeCommandEncoder> enc0) {
  id<MTLComputeCommandEncoder> enc = enc0;
  uint32_t woff = 0;
  for (int ti : fb.order) {
    const Target& T = fb.targets[ti];
    GpuUniforms u; memset(&u, 0, sizeof u);
    u.tiles_x = uint32_t(T.tiles_x); u.tiles_y = uint32_t(T.tiles_y);
    u.px_x0 = uint32_t(T.x0); u.px_y0 = uint32_t(T.y0);
    u.tile_base = T.tile_base;
    u.out_offset = ti == 0 ? 0 : T.out_offset;
    u.out_format = ti == 0 ? uint32_t(fmt) : 0;
    u.msaa_bits = fb.msaa_bits;
    if (ti == 0) memcpy(u.init_color, fb.background, 16);
    u.frame_w = uint32_t(fb.width); u.frame_h = uint32_t(fb.height);
    [enc setBuffer:s.cmds.b offset:0 atIndex:1];
    [enc setBuffer:s.data.b offset:0 atIndex:2];
    [enc setBuffer:s.paints.b offset:0 atIndex:3];
    [enc setBuffer:s.ramps.b offset:0 atIndex:4];
    Buf& img = T.depth == 0 ? s.pool1 : T.depth == 1 ? s.pool2 : s.dummy;
    [enc setBuffer:img.b offset:0 atIndex:5];
    Buf& out = T.depth == 0 ? s.root : T.depth == 1 ? s.pool1 : s.pool2;
    [enc setBuffer:out.b offset:0 atIndex:6];
    auto bind_resolve = [&]() {
      [enc setBuffer:s.cmds.b offset:0 atIndex:1];
      [enc setBuffer:s.data.b offset:0 atIndex:2];
      [enc setBuffer:s.paints.b offset:0 atIndex:3];
      [enc setBuffer:s.ramps.b offset:0 atIndex:4];
      [enc setBuffer:img.b offset:0 atIndex:5];
      [enc setBuffer:out.b offset:0 atIndex:6];
    };
    auto dispatch_list = [&](id<MTLComputePipelineState> ps, uint32_t base, uint32_t n) {
      if (n == 0) return;
      if (g_prof.on) { enc = g_prof.begin(ti == 0 ? (ps == g.simple ? "root_simple" : "root_complex") : (ps == g.simple ? "layer_simple" : "layer_complex")); bind_resolve(); }
      u.list_base = base; u.pad1 = n;
      [enc setComputePipelineState:ps];
      [enc setBytes:&u length:sizeof u atIndex:0];
      uint32_t tpw = 64 / fb.wide_w, groups = (n + tpw - 1) / tpw;
      [enc dispatchThreadgroups:MTLSizeMake(std::min<uint32_t>(groups, 65535), (groups + 65534) / 65535, 1) threadsPerThreadgroup:MTLSizeMake(fb.wide_w, 4, tpw)];
    };
    if (fb.mode == Mode::Analytic) {
      u.list_base = 0xFFFFFFFFu;
      [enc setComputePipelineState:g.simple];
      [enc setBytes:&u length:sizeof u atIndex:0];
      uint32_t tpw = 64 / fb.wide_w;
      [enc dispatchThreadgroups:MTLSizeMake((T.tiles_x + tpw - 1) / tpw, T.tiles_y, 1) threadsPerThreadgroup:MTLSizeMake(fb.wide_w, 4, tpw)];
    } else {
      dispatch_list(g.simple, T.simple_base, T.n_simple);
      dispatch_list(g.complex_ps(), T.complex_base, T.n_complex);
    }
    if (T.filter && !g_no_filter) {
      FilterPlan P = plan_filter(T, g_exact_filters);
      FilterU f; memset(&f, 0, sizeof f);
      f.w = uint32_t(P.w); f.h = uint32_t(P.h); f.lw = uint32_t(P.lw); f.lh = uint32_t(P.lh);
      f.factor = uint32_t(P.factor); f.radius = uint32_t(P.radius); f.woff = woff; f.mode = T.filter == 1 ? 0 : 1;
      f.dx = T.dx_px; f.dy = T.dy_px; memcpy(f.shadow, T.shadow, 16);
      MTLSize tg = MTLSizeMake(64, 4, 1);
      MTLSize lgrid = MTLSizeMake((P.lw + 63) / 64, (P.lh + 3) / 4, 1), grid = MTLSizeMake((P.w + 63) / 64, (P.h + 3) / 4, 1);
      auto pass = [&](id<MTLComputePipelineState> ps, Buf& src, uint32_t so, Buf& dst, uint32_t dof, MTLSize gr) {
        f.src_off = so; f.dst_off = dof;
        if (g_prof.on) enc = g_prof.begin(ps == g.down ? "filter_down" : ps == g.finish ? "filter_finish" : "filter_blur");
        [enc setComputePipelineState:ps];
        [enc setBytes:&f length:sizeof f atIndex:0];
        [enc setBuffer:src.b offset:0 atIndex:1];
        [enc setBuffer:s.weights.b offset:0 atIndex:2];
        [enc setBuffer:dst.b offset:0 atIndex:3];
        [enc dispatchThreadgroups:gr threadsPerThreadgroup:tg];
      };
      pass(g.down, out, T.out_offset, s.t1, 0, lgrid);      // pool -> t1 (decimated)
      pass(g.blur_h, s.t1, 0, s.t2, 0, lgrid);              // t1 -> t2
      pass(g.blur_v, s.t2, 0, s.t1, 0, lgrid);              // t2 -> t1
      pass(g.finish, s.t1, 0, out, T.out_offset, grid);     // t1 (+ content) -> pool
      woff += uint32_t(2 * P.radius + 1);
    }
  }
  if (want_nv12) {
    if (g_prof.on) enc = g_prof.begin("nv12");
    FilterU f; memset(&f, 0, sizeof f);
    f.w = uint32_t(fb.width); f.h = uint32_t(fb.height); f.radius = s.root_words_per_px; f.lw = s.root_w;
    [enc setComputePipelineState:g.nv12];
    [enc setBytes:&f length:sizeof f atIndex:0];
    [enc setBuffer:s.root.b offset:0 atIndex:1];
    [enc setBuffer:s.nv12.b offset:0 atIndex:3];
    [enc dispatchThreadgroups:MTLSizeMake((fb.width / 4 + 63) / 64, (fb.height / 2 + 3) / 4, 1) threadsPerThreadgroup:MTLSizeMake(64, 4, 1)];
  }
}

static void readback(Set& s, const FrameBuffers& fb, int fmt, std::vector<float>& rgba, std::vector<float>& b4) {
  rgba.assign(size_t(fb.width) * fb.height * 4, 0); b4.assign(rgba.size(), 0);
  const uint32_t* p = (const uint32_t*)s.root.ptr();
  auto un8 = [](uint32_t v, float* c) { for (int i = 0; i < 4; i++) c[i] = float((v >> (8 * i)) & 255) / 255.f; };
  for (int y = 0; y < fb.height; y++) for (int x = 0; x < fb.width; x++) {
    size_t i = size_t(y) * s.root_w + x, o = (size_t(y) * fb.width + x) * 4;
    if (fmt == 0) { un8(p[2 * i], &rgba[o]); un8(p[2 * i + 1], &b4[o]); }
    else {
      uint32_t a = p[3 * i], b = p[3 * i + 1];
      __fp16 h[4]; memcpy(&h[0], &a, 4); memcpy(&h[2], &b, 4);
      for (int k = 0; k < 4; k++) rgba[o + k] = float(h[k]);
      un8(p[3 * i + 2], &b4[o]);
    }
  }
}

int main(int argc, char** argv) {
  @autoreleasepool {
    std::string file, capin, out, shaders, encode_path;
    int f0 = 0, f1 = 1, kf = 6, repeat = 1, fmt = 0, stride = 1;
    float scale = 1;
    bool verify = false, pipeline = false;
    Config cfg;
    for (int i = 1; i < argc; i++) {
      std::string a = argv[i];
      auto next = [&]() { if (i + 1 >= argc) { fprintf(stderr, "missing value for %s\n", a.c_str()); exit(2); } return std::string(argv[++i]); };
      if (a == "--frames") { std::string v = next(); auto c = v.find(':'); f0 = atoi(v.substr(0, c).c_str()); f1 = c == std::string::npos ? f0 + 1 : atoi(v.substr(c + 1).c_str()); }
      else if (a == "--scale") scale = float(atof(next().c_str()));
      else if (a == "--mode") { std::string m = next(); cfg.mode = m == "mask" ? Mode::Mask : m == "hybrid" ? Mode::Hybrid : Mode::Analytic; }
      else if (a == "--samples") cfg.samples = atoi(next().c_str());
      else if (a == "--kf") kf = atoi(next().c_str());
      else if (a == "--threads") cfg.threads = atoi(next().c_str());
      else if (a == "--wide") cfg.wide_w = atoi(next().c_str());
      else if (a == "--repeat") repeat = atoi(next().c_str());
      else if (a == "--out") out = next();
      else if (a == "--shaders") shaders = next();
      else if (a == "--capture-in") capin = next();
      else if (a == "--verify") verify = true;
      else if (a == "--pipeline") pipeline = true;
      else if (a == "--encode") encode_path = next();
      else if (a == "--fmt") fmt = atoi(next().c_str());
      else if (a == "--no-filter") g_no_filter = true;
      else if (a == "--stride") stride = atoi(next().c_str());
      else if (a == "--profile") g_prof.on = true;
      else if (a == "--exact-filters") g_exact_filters = true;
      else if (a[0] != '-') file = a;
      else { fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
    }
    Gpu g;
    g.dev = MTLCreateSystemDefaultDevice();
    g.q = [g.dev newCommandQueue];
    // pipelines (variant chosen by mode/samples/kf; files produced by build_shaders.sh)
    std::string variant;
    if (!capin.empty()) {
      FrameBuffers t = read_capture(capin);
      cfg.mode = t.mode; cfg.samples = t.samples; cfg.wide_w = t.wide_w;
    }
    std::string wsuf = "_w" + std::to_string(cfg.wide_w) + ".metal";
    variant = "resolve_s" + std::to_string(cfg.samples == 256 ? 256 : 64) + "_k" + std::to_string(kf) + wsuf;
    g.resolve = g.load(shaders + "/" + variant, "resolve");
    g.simple = g.load(shaders + "/resolve_simple_s" + std::to_string(cfg.samples == 256 ? 256 : 64) + wsuf, "resolve");
    g.down = g.load(shaders + "/down.metal", "down");
    g.blur_h = g.load(shaders + "/blur_h.metal", "blur_h");
    g.blur_v = g.load(shaders + "/blur_v.metal", "blur_v");
    g.finish = g.load(shaders + "/finish.metal", "finish");
    g.nv12 = g.load(shaders + "/to_nv12.metal", "to_nv12");

    std::unique_ptr<pdl::DisplayList> dl;
    std::unique_ptr<StripBuilder> sb;
    if (capin.empty()) {
      dl.reset(new pdl::DisplayList(pdl::load(file)));
      if (f1 > int(dl->frame_count)) f1 = int(dl->frame_count);
      sb.reset(new StripBuilder(*dl, cfg));
    } else { f0 = 0; f1 = 1; }
    ThreadPool* tp = sb ? &sb->pool() : nullptr;
    std::unique_ptr<ThreadPool> own_pool;
    if (!tp) { own_pool.reset(new ThreadPool(0)); tp = own_pool.get(); }

    std::vector<float> wscratch;
    if (!pipeline) {
      Set s;
      FrameBuffers fb;
      std::map<std::string, double> prof_acc;
      for (int f = f0; f < f1; f += stride) {
        double strip_best = 1e30, up_best = 1e30, gpu_best = 1e30, gpu_sum = 0, wall_best = 1e30;
        std::vector<double> gpus;
        for (int r = 0; r < repeat; r++) {
          double t0 = now_ms();
          if (capin.empty()) sb->build(f, scale, fb); else fb = read_capture(capin);
          double t1 = now_ms();
          upload(g, s, fb, fmt, !encode_path.empty(), wscratch);
          double t2 = now_ms();
          id<MTLCommandBuffer> cb = [g.q commandBuffer];
          id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
          if (g_prof.on) { [enc endEncoding]; [cb commit]; g_prof.q = g.q; g_prof.cbs.clear(); g_prof.enc = nil; }
          encode_frame(g, s, fb, fmt, !encode_path.empty(), g_prof.on ? nil : enc);
          if (g_prof.on) g_prof.end(); else { [enc endEncoding]; [cb commit]; }
          [cb waitUntilCompleted];
          double t3 = now_ms();
          if (g_prof.on) {
            prof_acc.clear();
            for (auto& pc : g_prof.cbs) prof_acc[pc.first] += (pc.second.GPUEndTime - pc.second.GPUStartTime) * 1000.0;
          }
          if (cb.status != MTLCommandBufferStatusCompleted) { fprintf(stderr, "GPU error: %s\n", cb.error.localizedDescription.UTF8String); return 1; }
          double gms = (cb.GPUEndTime - cb.GPUStartTime) * 1000.0;
          if (g_prof.on) { gms = 0; for (auto& kv : prof_acc) gms += kv.second; }
          strip_best = std::min(strip_best, capin.empty() ? fb.t_total_ms : t1 - t0);
          up_best = std::min(up_best, t2 - t1);
          gpu_best = std::min(gpu_best, gms); gpu_sum += gms; gpus.push_back(gms);
          wall_best = std::min(wall_best, t3 - t0);
        }
        std::sort(gpus.begin(), gpus.end());
        if (g_prof.on) { printf("{\"profile_ms\":{"); bool first = true; for (auto& kv : prof_acc) { printf("%s\"%s\":%.3f", first ? "" : ",", kv.first.c_str(), kv.second); first = false; } printf("}}\n"); }
        printf("{\"frame\":%d,\"scale\":%g,\"mode\":\"%s\",\"samples\":%d,\"kf\":%d,\"strip_ms\":%.3f,\"upload_ms\":%.3f,"
               "\"gpu_ms_min\":%.3f,\"gpu_ms_med\":%.3f,\"gpu_ms_max\":%.3f,\"wall_ms\":%.3f,\"targets\":%zu,\"gpu_peak_mb\":%.1f,"
               "\"cmd_mb\":%.2f,\"data_mb\":%.2f,\"mask_px\":%llu,\"alpha_px\":%llu,\"device_alloc_mb\":%.1f,\"complex_tiles\":%llu,\"tiles\":%llu",
               f, scale, mode_name(cfg.mode), cfg.samples, kf, strip_best, up_best, gpu_best, gpus[gpus.size() / 2], gpus.back(),
               wall_best, fb.targets.size(), g.peak_bytes / 1048576.0, fb.cmds.size() * 4 / 1048576.0, fb.data.size() * 4 / 1048576.0,
               (unsigned long long)fb.n_mask_px, (unsigned long long)fb.n_alpha_px, [g.dev currentAllocatedSize] / 1048576.0,
               (unsigned long long)fb.n_complex_tiles, (unsigned long long)fb.n_tiles);
        if (verify || !out.empty()) {
          std::vector<float> rgba, b4;
          readback(s, fb, fmt, rgba, b4);
          if (!out.empty()) {
            char suf[32]; snprintf(suf, sizeof suf, "_f%d", f);
            write_f32(out + suf + ".f32", rgba); write_f32(out + suf + ".b4.f32", b4);
            write_png(out + suf + ".png", rgba, fb.width, fb.height);
          }
          if (verify) {
            std::vector<float> c, cb4; uint64_t ovf = 0;
            resolve_frame_cpu(fb, kf, c, cb4, &ovf, tp, g_exact_filters);
            int tw = fb.targets[0].x1 - fb.targets[0].x0;
            double maxd = 0, maxb = 0; size_t ndiff = 0;
            for (int y = 0; y < fb.height; y++) for (int x = 0; x < fb.width; x++) for (int k = 0; k < 4; k++) {
              float a = rgba[(size_t(y) * fb.width + x) * 4 + k], b = c[(size_t(y) * tw + x) * 4 + k];
              double d = std::fabs(std::round(a * 255) - std::round(b * 255));
              if (fmt == 1) d = std::fabs(a - b) * 255;
              maxd = std::max(maxd, d); if (d >= 1) ndiff++;
              double db = std::fabs(std::round(b4[(size_t(y) * fb.width + x) * 4 + k] * 255) - std::round(cb4[(size_t(y) * tw + x) * 4 + k] * 255));
              maxb = std::max(maxb, db);
            }
            printf(",\"verify_max_code_diff\":%.2f,\"verify_ndiff\":%zu,\"verify_b4_max_diff\":%.0f,\"cpu_overflows\":%llu", maxd, ndiff, maxb, (unsigned long long)ovf);
          }
        }
        printf("}\n");
        fflush(stdout);
      }
      return 0;
    }

    // ---------------- pipelined throughput (CPU strips || GPU || encoder)
    const int NSET = 3;
    Set sets[NSET];
    FrameBuffers fbs[NSET];
    dispatch_semaphore_t free_sets = dispatch_semaphore_create(NSET);
    FILE* ff = nullptr;
    std::mutex qm; std::condition_variable qcv; std::deque<std::vector<uint8_t>> q; bool done = false;
    std::thread writer;
    double enc_write_ms = 0;
    if (!encode_path.empty()) {
      int W = int(std::lround(dl->width * scale)), H = int(std::lround(dl->height * scale));
      char cmd[1024];
      snprintf(cmd, sizeof cmd, "ffmpeg -loglevel error -y -f rawvideo -pix_fmt nv12 -s %dx%d -r %g -i - -c:v hevc_videotoolbox -q:v 65 -tag:v hvc1 %s",
               W, H, dl->fps, encode_path.c_str());
      bool raw = encode_path.size() > 5 && encode_path.substr(encode_path.size() - 5) == ".nv12";
      ff = raw ? fopen(encode_path.c_str(), "wb") : popen(cmd, "w");  // .nv12: raw frames for encode-only timing
      writer = std::thread([&] {
        for (;;) {
          std::vector<uint8_t> v;
          { std::unique_lock<std::mutex> l(qm); qcv.wait(l, [&] { return !q.empty() || done; }); if (q.empty()) return; v.swap(q.front()); q.pop_front(); }
          double t = now_ms();
          fwrite(v.data(), 1, v.size(), ff);
          enc_write_ms += now_ms() - t;
        }
      });
    }
    double t_start = now_ms(), strip_sum = 0, gpu_sum = 0; (void)gpu_sum;
    std::vector<double> gpu_times(f1 - f0, 0);
    int nframes = 0;
    for (int it = 0; it < repeat; it++) {
      for (int f = f0; f < f1; f++, nframes++) {
        dispatch_semaphore_wait(free_sets, DISPATCH_TIME_FOREVER);
        int si = nframes % NSET;
        sb->build(f, scale, fbs[si]);
        strip_sum += fbs[si].t_total_ms;
        upload(g, sets[si], fbs[si], fmt, ff != nullptr, wscratch);
        id<MTLCommandBuffer> cb = [g.q commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
        encode_frame(g, sets[si], fbs[si], fmt, ff != nullptr, enc);
        [enc endEncoding];
        Set* sp = &sets[si];
        int fi = f - f0;
        std::vector<double>* gt = &gpu_times;
        std::mutex* qmp = &qm; std::condition_variable* qcvp = &qcv; std::deque<std::vector<uint8_t>>* qp = &q;
        bool enc_on = ff != nullptr;
        [cb addCompletedHandler:^(id<MTLCommandBuffer> c) {
          (*gt)[fi] = (c.GPUEndTime - c.GPUStartTime) * 1000.0;
          if (enc_on) {
            size_t n = size_t(sp->width) * sp->height * 3 / 2;
            std::vector<uint8_t> v((uint8_t*)sp->nv12.ptr(), (uint8_t*)sp->nv12.ptr() + n);
            { std::lock_guard<std::mutex> l(*qmp); qp->push_back(std::move(v)); }
            qcvp->notify_one();
          }
          dispatch_semaphore_signal(free_sets);
        }];
        [cb commit];
      }
    }
    for (int i = 0; i < NSET; i++) dispatch_semaphore_wait(free_sets, DISPATCH_TIME_FOREVER);
    double t_render = now_ms();
    for (int i = 0; i < NSET; i++) dispatch_semaphore_signal(free_sets);  // libdispatch traps if disposed below its initial value
    if (ff) {
      { std::lock_guard<std::mutex> l(qm); done = true; } qcv.notify_all();
      writer.join();
      if (encode_path.size() > 5 && encode_path.substr(encode_path.size() - 5) == ".nv12") fclose(ff); else pclose(ff);
    }
    double t_end = now_ms();
    for (double v : gpu_times) gpu_sum += v;
    printf("{\"pipeline\":true,\"frames\":%d,\"scale\":%g,\"mode\":\"%s\",\"samples\":%d,\"kf\":%d,\"render_fps\":%.2f,"
           "\"render_ms_per_frame\":%.3f,\"e2e_fps\":%.2f,\"strip_ms_mean\":%.3f,\"gpu_ms_mean_last_pass\":%.3f,\"gpu_peak_mb\":%.1f,\"encode\":%s}\n",
           nframes, scale, mode_name(cfg.mode), cfg.samples, kf, nframes / ((t_render - t_start) / 1000.0), (t_render - t_start) / nframes,
           nframes / ((t_end - t_start) / 1000.0), strip_sum / nframes, gpu_sum / (f1 - f0), g.peak_bytes / 1048576.0, ff ? "true" : "false");
  }
  return 0;
}
