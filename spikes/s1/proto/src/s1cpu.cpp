// s1cpu: build the strip buffer for frames of a PDL file and resolve them on the CPU.
//   s1cpu <file.pdl> [--frames a:b] [--scale s] [--mode mask|hybrid|analytic] [--samples 64|256]
//         [--kf K] [--threads n] [--repeat r] [--out prefix] [--capture file] [--no-resolve]
// Prints per-frame CPU strip timings (JSON lines) and writes <prefix>_f<frame>.{f32,png,b4.f32}.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "capture.h"
#include "image_io.h"
#include "resolve_cpu.h"
#include "strips.h"

using namespace s1;

int main(int argc, char** argv) {
  if (argc < 2) { fprintf(stderr, "usage: s1cpu file.pdl [options]\n"); return 2; }
  std::string file = argv[1], out, capture;
  int f0 = 0, f1 = 1, kf = 6, repeat = 1, stride = 1;
  float scale = 1;
  bool resolve = true, exact = false, transparent = false;
  Config cfg;
  for (int i = 2; i < argc; i++) {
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
    else if (a == "--capture") capture = next();
    else if (a == "--no-resolve") resolve = false;
    else if (a == "--exact-filters") exact = true;
    else if (a == "--transparent-root") transparent = true;
    else if (a == "--tol") cfg.tolerance = float(atof(next().c_str()));
    else if (a == "--stride") stride = atoi(next().c_str());
    else { fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
  }
  pdl::DisplayList dl = pdl::load(file);
  if (f1 > int(dl.frame_count)) f1 = int(dl.frame_count);
  StripBuilder sb(dl, cfg);
  FrameBuffers fb;
  for (int f = f0; f < f1; f += stride) {
    double best = 1e30, sum = 0;
    for (int r = 0; r < repeat; r++) {
      sb.build(f, scale, fb);
      if (transparent) for (float& c : fb.background) c = 0;  // resolve as an overlay (Screen composite input)
      best = std::min(best, fb.t_total_ms); sum += fb.t_total_ms;
    }
    printf("{\"frame\":%d,\"scale\":%g,\"mode\":\"%s\",\"samples\":%d,\"threads\":%d,\"strip_ms_min\":%.3f,\"strip_ms_mean\":%.3f,"
           "\"flatten_ms\":%.3f,\"rows_ms\":%.3f,\"assemble_ms\":%.3f,\"segments\":%llu,\"cmd_words\":%llu,\"data_words\":%zu,"
           "\"mask_px\":%llu,\"alpha_px\":%llu,\"fill_px\":%llu,\"targets\":%zu,\"paints\":%zu,\"gap_violations\":%llu",
           f, scale, mode_name(cfg.mode), cfg.samples, sb.pool().size(), best, sum / repeat, fb.t_flatten_ms, fb.t_rows_ms,
           fb.t_assemble_ms, (unsigned long long)fb.n_segments, (unsigned long long)fb.n_cmds, fb.data.size(),
           (unsigned long long)fb.n_mask_px, (unsigned long long)fb.n_alpha_px, (unsigned long long)fb.n_fill_px,
           fb.targets.size(), fb.paints.size(), (unsigned long long)fb.n_gap_violations);
    if (!capture.empty() && f == f0) write_capture(capture, fb);
    if (resolve) {
      std::vector<float> rgba, b4; uint64_t ovf = 0;
      auto t0 = std::chrono::steady_clock::now();
      resolve_frame_cpu(fb, kf, rgba, b4, &ovf, &sb.pool(), exact);
      double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      printf(",\"cpu_resolve_ms\":%.1f,\"kf\":%d,\"overflows\":%llu", ms, kf, (unsigned long long)ovf);
      if (!out.empty()) {
        // root target rect is the aligned frame; crop to width x height
        const Target& T = fb.targets[0];
        int tw = T.x1 - T.x0;
        std::vector<float> img(size_t(fb.width) * fb.height * 4), ib4(img.size());
        for (int y = 0; y < fb.height; y++) {
          memcpy(&img[size_t(y) * fb.width * 4], &rgba[size_t(y) * tw * 4], size_t(fb.width) * 16);
          memcpy(&ib4[size_t(y) * fb.width * 4], &b4[size_t(y) * tw * 4], size_t(fb.width) * 16);
        }
        char suf[32]; snprintf(suf, sizeof suf, "_f%d", f);
        write_f32(out + suf + ".f32", img);
        write_f32(out + suf + ".b4.f32", ib4);
        write_png(out + suf + ".png", img, fb.width, fb.height);
      }
    }
    printf("}\n");
    fflush(stdout);
  }
  return 0;
}
