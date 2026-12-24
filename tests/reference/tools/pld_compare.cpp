// pld-compare: the comparisons of C1 FD15 over images on disk, with FD15's tolerances as
// profiles. Exit 0: every check passed (or none was asked for); 1: a check failed; 2: usage
// or input error.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "cli.h"
#include "palladion/reference/compare.h"

using namespace palladion::reference;
namespace fs = std::filesystem;

static const char* kUsage = R"(usage:
  pld-compare image REF CAND [image options] [checks]
      code differences (PSNR over every compared channel, largest code difference, pixels
      beyond 0/1/3/8 codes) and CIEDE2000; with --interior COV, conflation bleed; with
      --entity REF CAND, the entity-buffer difference
  pld-compare dir REFDIR CANDDIR [image options] [checks]
      `image` on every file present in both directories; a file present in one only fails
  pld-compare coverage REFCOV CAND --size WxH [--format F] [--channel K] [--profile f-coverage]
      coverage error of a white-on-black render against exact coverage (pld-exact --coverage)
  pld-compare entity REF CAND --size WxH [--max-fraction X]
  pld-compare yuv SOURCES DECODED --size WxH --pix-fmt nv12|yuv420p|p010 [--timestamps SRC DEC]
                  [--profile decode|decode-scene|lossless] [--min-psnr X] [--search [--window K]]
      decode-and-compare over the encoder's planes, frames concatenated in each file. The
      nearest-source search (each decoded plane against every source's) runs for --profile
      decode or --search; --window K limits it to nearby sources, a diagnostic the decode profile
      refuses. --timestamps: one presentation time per line, 'PTS NUM/DEN' (ffprobe's pts and
      time_base) or 'NUM/DEN' seconds; decode-scene needs them
      --quality-detail: per-plane peak error, sample index and temporal residual RMS, plus
      exact source holds; diagnostic only, never changes a profile
  pld-compare identical A B          byte-for-byte equality

image options:
  --size WxH          for raw inputs
  --format F          png | rgba8 | rgb8 | rgba32f | r32f (default from the extension:
                      .png png, .f32 rgba32f, .rgba rgba8, .rgb rgb8); --ref-format, --cand-format
                      set one side. Float inputs are quantised to codes as floor(clamp(v)*255+0.5)
  --interior COV      exact union coverage (float32 per pixel); --erode N (default 1)
  --entity REF CAND   r32uint entity buffers (raw, --size)
  (--interior and --entity belong to one frame: `image` only, never `dir`)
  --deltae-threshold X  count pixels with dE00 above X (default 1.0)
  --heatmap OUT.png
checks (any number):
  --profile within-1|xbackend-3d|psnr-48|f-abut-white   (C1 FD15; xbackend-3d excepts an isolated
                      pixel from "none beyond 8": no in-image neighbour beyond 8 too; every pixel
                      beyond 8 is listed under "isolated_pixels" or "clustered_pixels"; compare.h
                      states the trade)
  --max-code N  --min-psnr X  --max-fraction-over T:X   (pixels beyond T codes / all <= X)
common: --json OUT (the report; it is always printed to stdout)
)";

namespace {

struct Opts {
  std::optional<std::pair<int, int>> size;
  std::string ref_format, cand_format, interior, entity_ref, entity_cand, heatmap, json, pix_fmt;
  int erode = 1, channel = 0, window = 0;
  double deltae = 1.0;
  std::vector<std::string> profiles;
  std::optional<int> max_code;
  std::optional<double> min_psnr, max_fraction;
  std::vector<std::pair<int, double>> max_fraction_over;
  bool search = false, quality_detail = false;
  std::string ts_src, ts_dec;
};

std::string ext_format(const std::string& path) {
  std::string e = fs::path(path).extension().string();
  if (e == ".png") return "png";
  if (e == ".f32") return "rgba32f";
  if (e == ".rgba") return "rgba8";
  if (e == ".rgb") return "rgb8";
  return "";
}

const std::pair<int, int>& need_size(const Opts& o, const std::string& path) {
  if (!o.size) throw std::runtime_error(path + ": raw input needs --size WxH");
  return *o.size;
}

ImageU8 load_codes(const std::string& path, std::string format, const Opts& o) {
  if (format.empty()) format = ext_format(path);
  if (format == "png") return read_png(path);
  if (format == "rgba8" || format == "rgb8") {
    auto [w, h] = need_size(o, path);
    return read_raw_u8(path, w, h, format == "rgba8" ? 4 : 3);
  }
  if (format == "rgba32f" || format == "r32f") {
    auto [w, h] = need_size(o, path);
    return to_codes(read_raw_f32(path, w, h, format == "rgba32f" ? 4 : 1));
  }
  throw std::runtime_error(path + ": unknown format '" + format + "' (use --format)");
}

ImageF32 load_float(const std::string& path, std::string format, const Opts& o) {
  if (format.empty()) format = ext_format(path);
  if (format == "png" || format == "rgba8" || format == "rgb8") {
    ImageU8 c = load_codes(path, format, o);
    ImageF32 f{c.width, c.height, c.channels, std::vector<float>(c.v.size())};
    for (size_t i = 0; i < c.v.size(); ++i) f.v[i] = c.v[i] / 255.f;
    return f;
  }
  auto [w, h] = need_size(o, path);
  if (format == "rgba32f") return read_raw_f32(path, w, h, 4);
  if (format == "r32f") return read_raw_f32(path, w, h, 1);
  throw std::runtime_error(path + ": unknown format '" + format + "'");
}

void add_generic_checks(const Opts& o, const CodeDiff& d, Verdict& v) {
  if (o.max_code)
    v.checks.push_back({"max_abs_code <= " + std::to_string(*o.max_code), d.max_abs_code <= *o.max_code, std::to_string(d.max_abs_code)});
  if (o.min_psnr) {
    bool ok = !d.psnr_db || *d.psnr_db >= *o.min_psnr;
    v.checks.push_back({"psnr_db >= " + std::to_string(*o.min_psnr), ok, d.psnr_db ? std::to_string(*d.psnr_db) : "identical"});
  }
  for (auto [t, x] : o.max_fraction_over) {
    size_t over = 0;
    for (auto& [k, n] : d.pixels_over)
      if (k == t) over = n;
    double frac = double(over) / double(size_t(d.width) * size_t(d.height));
    v.checks.push_back({"fraction beyond " + std::to_string(t) + " codes <= " + std::to_string(x), frac <= x, std::to_string(frac)});
  }
}

void write_verdict(cli::Json& j, const Verdict& v) {
  j.key("checks").arr();
  for (const auto& c : v.checks) j.obj().kv("check", c.name).kv("pass", c.pass).kv("value", c.detail).end();
  j.end();
  j.kv("pass", v.pass());
}

// One image comparison into j (an open object). Returns its verdict.
Verdict compare_image(const std::string& ref, const std::string& cand, const Opts& o, cli::Json& j) {
  ImageU8 a = load_codes(ref, o.ref_format, o), b = load_codes(cand, o.cand_format, o);
  std::vector<int> th{0, 1, 3, 8};
  for (auto [t, x] : o.max_fraction_over)
    if (std::find(th.begin(), th.end(), t) == th.end()) th.push_back(t);
  CodeDiff d = diff_codes(a, b, th);
  j.kv("ref", ref).kv("cand", cand);
  j.key("size").arr().val(d.width).val(d.height).end();
  j.kv("channels", d.channels).kv("psnr_db", d.psnr_db).kv("mse_code2", d.mse).kv("max_abs_code", d.max_abs_code);
  j.key("worst_pixel").arr().val(d.worst_x).val(d.worst_y).end();
  j.key("pixels_over").obj();
  for (auto& [t, n] : d.pixels_over) j.kv(std::to_string(t), n);
  j.end();
  std::optional<Bleed> bl;
  std::optional<EntityDiff> en;
  if (a.channels >= 3 && b.channels >= 3) {
    DeltaE de = delta_e2000(a, b, o.deltae);
    j.key("delta_e2000").obj().kv("mean", de.mean).kv("p99", de.p99).kv("max", de.max).kv("threshold", de.threshold)
        .kv("pixels_over", de.over).end();
  }
  if (!o.interior.empty()) {
    ImageF32 cov = read_raw_f32(o.interior, a.width, a.height, 1);
    bl = bleed(a, b, cov, o.erode);
    j.key("bleed").obj().kv("erode_px", bl->erode).kv("interior_pixels", bl->interior_pixels);
    j.key("bleed_code").arr().val(bl->bleed_code[0]).val(bl->bleed_code[1]).val(bl->bleed_code[2]).end();
    j.kv("interior_pixels_uneroded", bl->interior_pixels_uneroded);
    j.key("bleed_code_uneroded").arr().val(bl->bleed_code_uneroded[0]).val(bl->bleed_code_uneroded[1]).val(bl->bleed_code_uneroded[2]).end();
    j.kv("interior_max_abs_code", bl->interior_max_abs_code).kv("zero_bleed", bl->zero_bleed()).end();
  }
  if (!o.entity_ref.empty()) {
    en = entity_diff(read_raw_u32(o.entity_ref, a.width, a.height, 1), read_raw_u32(o.entity_cand, a.width, a.height, 1));
    j.key("entity").obj().kv("pixels", en->pixels).kv("differing", en->differing).kv("fraction", en->fraction()).end();
  }
  if (!o.heatmap.empty()) write_png(o.heatmap, diff_heatmap(a, b));
  // xbackend-3d's isolated pixels: every pixel beyond 8 codes, with its values and whether it is
  // isolated, so a reader sees what the profile let through.
  std::optional<std::vector<IsolatedPixel>> beyond8;
  if (std::find(o.profiles.begin(), o.profiles.end(), "xbackend-3d") != o.profiles.end()) {
    beyond8 = pixels_beyond(a, b);
    j.key("isolated_pixels").arr();
    for (const IsolatedPixel& p : *beyond8) {
      if (!p.isolated) continue;
      j.obj().key("at").arr().val(p.x).val(p.y).end().kv("code", p.code);
      j.key("ref").arr();
      for (int c = 0; c < d.channels; ++c) j.val(p.ref[size_t(c)]);
      j.end().key("cand").arr();
      for (int c = 0; c < d.channels; ++c) j.val(p.cand[size_t(c)]);
      j.end().end();
    }
    j.end();
    j.key("clustered_pixels").arr();
    for (const IsolatedPixel& p : *beyond8)
      if (!p.isolated) j.obj().key("at").arr().val(p.x).val(p.y).end().kv("code", p.code).end();
    j.end();
  }
  Verdict v;
  for (const auto& p : o.profiles)
    if (!apply_image_profile(p, d, bl, en, v, beyond8 ? &*beyond8 : nullptr)) throw std::runtime_error("unknown image profile " + p);
  add_generic_checks(o, d, v);
  write_verdict(j, v);
  return v;
}

std::string read_all(const std::string& p) {
  auto b = read_file(p);
  return std::string(b.begin(), b.end());
}

}  // namespace

int main(int argc, char** argv) {
  try {
    cli::Args a{std::vector<std::string>(argv + 1, argv + argc)};
    if (!a.more() || a.peek() == "-h" || a.peek() == "--help") {
      std::fputs(kUsage, a.more() ? stdout : stderr);
      return a.more() ? 0 : 2;
    }
    std::string mode = a.next("mode");
    std::set<std::string> given;
    std::vector<std::string> pos;
    Opts o;
    while (a.more()) {
      std::string s = a.next("argument");
      if (!s.empty() && s[0] == '-') given.insert(s);
      if (s == "--size") o.size = cli::parse_size(a.next("--size"));
      else if (s == "--format") o.ref_format = o.cand_format = a.next("--format");
      else if (s == "--ref-format") o.ref_format = a.next("--ref-format");
      else if (s == "--cand-format") o.cand_format = a.next("--cand-format");
      else if (s == "--interior") o.interior = a.next("--interior");
      else if (s == "--erode") o.erode = std::stoi(a.next("--erode"));
      else if (s == "--entity") { o.entity_ref = a.next("--entity REF"); o.entity_cand = a.next("--entity CAND"); }
      else if (s == "--deltae-threshold") o.deltae = std::stod(a.next("--deltae-threshold"));
      else if (s == "--heatmap") o.heatmap = a.next("--heatmap");
      else if (s == "--json") o.json = a.next("--json");
      else if (s == "--profile") o.profiles.push_back(a.next("--profile"));
      else if (s == "--max-code") o.max_code = std::stoi(a.next("--max-code"));
      else if (s == "--min-psnr") o.min_psnr = std::stod(a.next("--min-psnr"));
      else if (s == "--max-fraction") o.max_fraction = std::stod(a.next("--max-fraction"));
      else if (s == "--max-fraction-over") {
        std::string t = a.next("--max-fraction-over");
        size_t c = t.find(':');
        if (c == std::string::npos) throw std::runtime_error("--max-fraction-over T:X");
        o.max_fraction_over.push_back({std::stoi(t.substr(0, c)), std::stod(t.substr(c + 1))});
      } else if (s == "--channel") o.channel = std::stoi(a.next("--channel"));
      else if (s == "--pix-fmt") o.pix_fmt = a.next("--pix-fmt");
      else if (s == "--window") o.window = std::stoi(a.next("--window"));
      else if (s == "--search") o.search = true;
      else if (s == "--quality-detail") o.quality_detail = true;
      else if (s == "--timestamps") { o.ts_src = a.next("--timestamps SRC"); o.ts_dec = a.next("--timestamps DEC"); }
      else if (!s.empty() && s[0] == '-') throw std::runtime_error("unknown option " + s);
      else pos.push_back(s);
    }
    if (pos.size() != 2) throw std::runtime_error(mode + ": two inputs expected");
    // An option a mode would not apply is an error, so a miswired gate cannot pass by measuring
    // nothing.
    const std::set<std::string> image_opts{"--size", "--format", "--ref-format", "--cand-format", "--interior", "--erode",
                                           "--entity", "--deltae-threshold", "--heatmap", "--json", "--profile",
                                           "--max-code", "--min-psnr", "--max-fraction-over"};
    const std::map<std::string, std::set<std::string>> allowed{
        {"image", image_opts},
        {"dir", {"--size", "--format", "--ref-format", "--cand-format", "--deltae-threshold", "--json", "--profile",
                 "--max-code", "--min-psnr", "--max-fraction-over"}},
        {"coverage", {"--size", "--format", "--cand-format", "--channel", "--profile", "--json"}},
        {"entity", {"--size", "--max-fraction", "--json"}},
        {"yuv", {"--size", "--pix-fmt", "--window", "--search", "--quality-detail", "--timestamps", "--profile", "--min-psnr", "--json"}},
        {"identical", {"--json"}}};
    auto it = allowed.find(mode);
    if (it == allowed.end()) throw std::runtime_error("unknown mode " + mode);
    if (given.count("--erode") && o.interior.empty()) throw std::runtime_error("--erode applies to the bleed measure: add --interior");
    for (const auto& g : given)
      if (!it->second.count(g)) throw std::runtime_error("option " + g + " does not apply to mode " + mode);
    cli::Json j;
    bool pass = true;
    j.obj().kv("tool", "pld-compare").kv("mode", mode);
    if (mode == "image") {
      pass = compare_image(pos[0], pos[1], o, j).pass();
    } else if (mode == "dir") {
      std::set<std::string> A, B;
      for (auto& e : fs::directory_iterator(pos[0])) if (e.is_regular_file()) A.insert(e.path().filename().string());
      for (auto& e : fs::directory_iterator(pos[1])) if (e.is_regular_file()) B.insert(e.path().filename().string());
      std::vector<std::string> only;
      for (auto& n : A) if (!B.count(n)) only.push_back(pos[0] + "/" + n);
      for (auto& n : B) if (!A.count(n)) only.push_back(pos[1] + "/" + n);
      j.key("only_in_one").arr();
      for (auto& n : only) j.val(n);
      j.end();
      pass = only.empty() && !A.empty();
      j.key("files").obj();
      for (auto& n : A) {
        if (!B.count(n)) continue;
        j.key(n).obj();
        pass = compare_image(pos[0] + "/" + n, pos[1] + "/" + n, o, j).pass() && pass;
        j.end();
      }
      j.end();
      j.kv("pass", pass);
    } else if (mode == "coverage") {
      auto [w, h] = need_size(o, pos[0]);
      ImageF32 ref = read_raw_f32(pos[0], w, h, 1);
      ImageF32 cand = load_float(pos[1], o.cand_format, o);
      CoverageError c = coverage_error(ref, cand, o.channel);
      j.kv("ref", pos[0]).kv("cand", pos[1]).kv("channel", o.channel).kv("max", c.max).kv("rms_edge", c.rms_edge)
          .kv("p999_edge", c.p999_edge).kv("edge_pixels", c.edge_pixels);
      j.key("worst_pixel").arr().val(c.worst_x).val(c.worst_y).end();
      Verdict v;
      for (const auto& p : o.profiles)
        if (!apply_coverage_profile(p, c, v)) throw std::runtime_error("unknown coverage profile " + p);
      write_verdict(j, v);
      pass = v.pass();
    } else if (mode == "entity") {
      auto [w, h] = need_size(o, pos[0]);
      EntityDiff e = entity_diff(read_raw_u32(pos[0], w, h, 1), read_raw_u32(pos[1], w, h, 1));
      j.kv("pixels", e.pixels).kv("differing", e.differing).kv("fraction", e.fraction());
      Verdict v;
      if (o.max_fraction) v.checks.push_back({"fraction differing <= " + std::to_string(*o.max_fraction), e.fraction() <= *o.max_fraction, std::to_string(e.fraction())});
      write_verdict(j, v);
      pass = v.pass();
    } else if (mode == "yuv") {
      auto [w, h] = need_size(o, pos[0]);
      YuvLayout layout = o.pix_fmt == "nv12" ? YuvLayout::NV12 : o.pix_fmt == "yuv420p" ? YuvLayout::YUV420P
                         : o.pix_fmt == "p010" ? YuvLayout::P010 : throw std::runtime_error("--pix-fmt nv12|yuv420p|p010");
      bool search = o.search || std::find(o.profiles.begin(), o.profiles.end(), "decode") != o.profiles.end();
      if (o.window && !search) throw std::runtime_error("--window limits the search; add --search");
      DecodeCompare d = decode_compare(read_yuv_frames(pos[0], w, h, layout), read_yuv_frames(pos[1], w, h, layout),
                                       search, o.window, 0, o.quality_detail);
      if (!o.ts_src.empty()) {
        auto ts = read_timestamps(o.ts_src), td = read_timestamps(o.ts_dec);
        d.timestamps_equal = ts == td && ts.size() == d.source_frames && td.size() == d.decoded_frames;
        j.kv("source_timestamps", ts.size()).kv("decoded_timestamps", td.size());
      }
      j.kv("source_frames", d.source_frames).kv("decoded_frames", d.decoded_frames).kv("min_plane_psnr_db", d.min_plane_psnr_db)
          .kv("bit_exact", d.bit_exact).kv("searched", d.searched).kv("window", d.window);
      if (d.searched) j.kv("all_nearest_own", d.all_nearest_own);
      if (d.timestamps_equal) j.kv("timestamps_equal", *d.timestamps_equal);
      j.key("frames").arr();
      for (size_t i = 0; i < d.frames.size(); ++i) {
        const auto& F = d.frames[i];
        j.obj().key("plane_psnr_db").arr().val(F.plane_psnr_db[0]).val(F.plane_psnr_db[1]).val(F.plane_psnr_db[2]).end();
        if (o.quality_detail) {
          const auto& q = d.quality[i];
          j.key("quality").obj().key("source_held");
          if (q.source_held) j.val(*q.source_held);
          else j.null();
          auto triple = [&](const char* key, const auto& values) {
            j.key(key).arr().val(values[0]).val(values[1]).val(values[2]).end();
          };
          triple("peak_code", q.peak_code);
          triple("peak_sample", q.peak_sample);
          triple("residual_delta_rms", q.residual_delta_rms);
          j.end();
        }
        if (d.searched) {
          j.key("nearest_source").arr().val(F.nearest_source[0]).val(F.nearest_source[1]).val(F.nearest_source[2]).end();
          j.key("own_mse").arr().val(F.own_mse[0]).val(F.own_mse[1]).val(F.own_mse[2]).end();
          j.key("best_other_mse").arr().val(F.best_other_mse[0]).val(F.best_other_mse[1]).val(F.best_other_mse[2]).end();
        }
        j.end();
      }
      j.end();
      Verdict v;
      for (const auto& p : o.profiles)
        if (!apply_decode_profile(p, d, v)) throw std::runtime_error("unknown decode profile " + p);
      if (o.min_psnr) {
        bool ok = d.decoded_frames > 0 && (!d.min_plane_psnr_db || *d.min_plane_psnr_db >= *o.min_psnr);
        v.checks.push_back({"every plane >= " + std::to_string(*o.min_psnr) + " dB", ok, ""});
      }
      write_verdict(j, v);
      pass = v.pass();
    } else if (mode == "identical") {
      pass = read_all(pos[0]) == read_all(pos[1]);
      j.kv("a", pos[0]).kv("b", pos[1]).kv("identical", pass).kv("pass", pass);
    }
    j.end();
    std::puts(j.text().c_str());
    if (!o.json.empty()) cli::write_text(o.json, j.text());
    return pass ? 0 : 1;
  } catch (std::exception& e) {
    std::fprintf(stderr, "pld-compare: error: %s\n", e.what());
    return 2;
  }
}
