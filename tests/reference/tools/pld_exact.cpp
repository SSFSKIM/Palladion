// pld-exact: the exact-area 2D reference image (and exact coverage) of PDL v1 frames.
#include <chrono>
#include <cstdio>
#include <set>

#include "cli.h"
#include "palladion/reference/exact.h"
#include "palladion/reference/image.h"

using namespace palladion::reference;

static const char* kUsage =
    "usage: pld-exact <file.pdl> --out PREFIX [--frames LIST] [--scales LIST] [--crop X Y W H]\n"
    "                 [--coverage] [--threads N] [--tolerance PX]\n"
    "\n"
    "For each frame and scale writes PREFIX_f<frame>_s<scale>.f32 (premultiplied RGBA float32 in\n"
    "sRGB-encoded values, row-major), .png (8-bit) and .json. With --coverage also .cov.f32 (one\n"
    "float32 per pixel: the summed exact coverage of the draws touching it) and .owner.u32 (the\n"
    "node index of the only draw touching the pixel, 0xFFFFFFFE for several, 0xFFFFFFFF for none).\n"
    "LIST: comma-separated values or ranges (0-3). Default frames: all; scales: 1.\n"
    "Supported: solid fills, nonzero and even-odd, opacities, layers without filter or clip.\n";

static std::vector<double> parse_list(const std::string& s) {
  std::vector<double> out;
  size_t p = 0;
  while (p <= s.size()) {
    size_t c = s.find(',', p);
    std::string t = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
    size_t d = t.find('-', 1);
    if (d != std::string::npos) {
      for (int k = std::stoi(t.substr(0, d)); k <= std::stoi(t.substr(d + 1)); ++k) out.push_back(k);
    } else if (!t.empty()) {
      out.push_back(std::stod(t));
    }
    if (c == std::string::npos) break;
    p = c + 1;
  }
  return out;
}

static std::string num(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%g", v);
  return b;
}

int main(int argc, char** argv) {
  try {
    cli::Args a{std::vector<std::string>(argv + 1, argv + argc)};
    std::string file, prefix, frames_s, scales_s = "1";
    std::optional<PixelRect> crop;
    bool coverage = false;
    ExactOptions opt;
    while (a.more()) {
      std::string s = a.next("argument");
      if (s == "--out") prefix = a.next("--out");
      else if (s == "--frames") frames_s = a.next("--frames");
      else if (s == "--scales") scales_s = a.next("--scales");
      else if (s == "--coverage") coverage = true;
      else if (s == "--threads") opt.threads = std::stoi(a.next("--threads"));
      else if (s == "--tolerance") opt.flatten_tolerance_px = std::stod(a.next("--tolerance"));
      else if (s == "--crop") {
        int x = std::stoi(a.next("x")), y = std::stoi(a.next("y")), w = std::stoi(a.next("w")), h = std::stoi(a.next("h"));
        crop = PixelRect{x, y, x + w, y + h};
      } else if (s == "-h" || s == "--help") {
        std::fputs(kUsage, stdout);
        return 0;
      } else if (!s.empty() && s[0] != '-' && file.empty()) file = s;
      else throw std::runtime_error("unexpected argument " + s);
    }
    if (file.empty() || prefix.empty()) {
      std::fputs(kUsage, stderr);
      return 2;
    }
    pdl::DisplayList dl = pdl::load(file);
    std::vector<double> frames = frames_s.empty() ? std::vector<double>{} : parse_list(frames_s);
    if (frames_s.empty())
      for (uint32_t f = 0; f < dl.frame_count; ++f) frames.push_back(f);
    if (crop && coverage) throw std::runtime_error("--coverage covers the whole frame; drop --crop");
    for (double sc : parse_list(scales_s))
      for (double fr : frames) {
        uint32_t f = uint32_t(fr);
        std::string base = prefix + "_f" + std::to_string(f) + "_s" + num(sc);
        auto t0 = std::chrono::steady_clock::now();
        RgbaImage img = render_exact(dl, f, sc, opt, crop);
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        write_raw(base + ".f32", img.px.data(), img.px.size() * 4);
        ImageU8 png{img.width, img.height, 4, std::vector<uint8_t>(img.px.size())};
        for (size_t p = 0; p < size_t(img.width) * size_t(img.height); ++p) {
          const float* v = &img.px[p * 4];
          float al = v[3];
          for (int c = 0; c < 3; ++c) png.v[p * 4 + size_t(c)] = to_code(al >= 1.f ? v[c] : al > 0 ? v[c] / al : 0.f);
          png.v[p * 4 + 3] = to_code(al);
        }
        write_png(base + ".png", png);
        cli::Json j;
        j.obj().kv("tool", "pld-exact").kv("file", file).kv("frame", int(f)).kv("scale", sc);
        j.key("frame_size").arr().val(frame_width(dl, sc)).val(frame_height(dl, sc)).end();
        PixelRect r = crop.value_or(PixelRect{0, 0, frame_width(dl, sc), frame_height(dl, sc)});
        j.key("crop").arr().val(r.x0).val(r.y0).val(r.w()).val(r.h()).end();
        j.kv("flatten_tolerance_px", opt.flatten_tolerance_px).kv("render_s", secs);
        if (coverage) {
          CoverageResult cov = exact_coverage(dl, f, sc, opt);
          write_raw(base + ".cov.f32", cov.coverage.data(), cov.coverage.size() * 4);
          write_raw(base + ".owner.u32", cov.owner.data(), cov.owner.size() * 4);
          float over1 = 0;
          for (float v : cov.coverage) over1 = std::max(over1, v - 1.f);
          j.key("coverage").obj().kv("pixels_touched_by_several_draws", cov.pixels_touched_by_several)
              .kv("max_coverage_minus_1", double(over1)).end();
        }
        j.end();
        cli::write_text(base + ".json", j.text());
        std::fprintf(stderr, "pld-exact: %s f%u s%s %dx%d %.2fs\n", file.c_str(), f, num(sc).c_str(), img.width, img.height, secs);
      }
  } catch (std::exception& e) {
    std::fprintf(stderr, "pld-exact: error: %s\n", e.what());
    return 2;
  }
  return 0;
}
