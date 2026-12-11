// tier0n-judge: the judge's command line (include/tier0n/judge.h). Figures only on stdout, one JSON object a line.
//
//   tier0n-judge compare FILE.pdl --cand PATTERN [--bs PATTERN --bs-format f32|f16|u8]
//                        [--frames LIST | --every N] [--scales LIST] [--oracle prod,fxp] [--mode hybrid64]
//                        [--threads N] [--bleed] [--where] [--name NAME]
//       The candidate's frames are files: PATTERN with {frame} and {scale} replaced (scale as given in --scales),
//       width * height * 4 bytes of RGBA8 over the background, rows top to bottom; b_s likewise in its format. Per
//       frame, scale and oracle one line (`judge.h` compare: colour and b_s histograms, unwritten pixels; with
//       --bleed the registered F-abut bleed against the exact-area reference), then a summary per scale and oracle.
//       --where adds the worst pixel's position (never for the owner's capture).
//   tier0n-judge oracle FILE.pdl --frame F --scale S [--oracle prod|fxp] [--mode M] --out PREFIX
//       The oracle's own output in the candidate form: PREFIX.rgba8 and PREFIX.bs.f32 (a stand-in candidate for
//       self-tests; the files stay on the host).
//   tier0n-judge hash RGBA8 --size WxH [--bs FILE --bs-format F]
//       frame_hash of a candidate frame held in files.
//   tier0n-judge identity FILE...
//       Lines "key<TAB>hash[<TAB>anything]" or JSON objects with "key" and "hash" strings: every key's hashes must be
//       equal. Prints the counts and every key that disagrees; exit 1 if any does.
//   tier0n-judge anchor DIR [--cand PATTERN] [--forms V0a,V0b,V1,V2]
//       The deep-zoom band (Z-<form>.pdl in DIR, tools/gen_anchor.py) on the candidate's frames (PATTERN with
//       {form}); without --cand, on the production and FXP oracles' own RGBA8 (the check's self-test).
//   tier0n-judge selftest FILE.pdl [--frame F] [--scale S]
//       The oracle against itself (no difference, equal hashes), FXP against production (a distribution), the half
//       rule on its boundary cases.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "tier0n/judge.h"

using namespace palladion;
using namespace tier0n;
namespace t0 = palladion::render::tier0;

namespace {

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> out;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) out.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return out;
}

std::string subst(std::string p, const std::string& key, const std::string& v) {
  for (size_t i; (i = p.find(key)) != std::string::npos;) p.replace(i, key.size(), v);
  return p;
}

std::vector<uint8_t> read_all(const std::string& path, size_t expect) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot read a candidate file (" + std::to_string(expect) + " bytes expected)");
  std::vector<uint8_t> v((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (v.size() != expect)
    throw std::runtime_error("a candidate file has " + std::to_string(v.size()) + " bytes, " + std::to_string(expect) + " expected");
  return v;
}

t0::Mode parse_mode(const std::string& s) {
  for (t0::Mode m : {t0::Mode::Hybrid64, t0::Mode::Analytic, t0::Mode::Mask64})
    if (s == t0::mode_name(m)) return m;
  throw std::runtime_error("unknown mode " + s);
}

std::string base_name(const std::string& p) { return p.substr(p.find_last_of('/') + 1); }

struct Opts {
  std::vector<std::string> pos;
  std::map<std::string, std::string> kv;
  std::set<std::string> flags;
  std::string get(const std::string& k, const std::string& d = "") const {
    auto it = kv.find(k);
    return it == kv.end() ? d : it->second;
  }
};

Opts parse(int argc, char** argv, const std::set<std::string>& flags) {
  Opts o;
  for (int i = 2; i < argc; ++i) {
    std::string s = argv[i];
    if (s.size() > 2 && s[0] == '-' && s[1] == '-') {
      if (flags.count(s)) o.flags.insert(s);
      else if (i + 1 < argc) o.kv[s] = argv[++i];
      else throw std::runtime_error(s + " needs a value");
    } else {
      o.pos.push_back(s);
    }
  }
  return o;
}

int cmd_compare(const Opts& o) {
  if (o.pos.size() != 1 || o.get("--cand").empty()) throw std::runtime_error("compare needs FILE.pdl and --cand PATTERN");
  const std::string path = o.pos[0];
  const perf::pdl::File file = perf::pdl::read(path);
  std::vector<uint32_t> frames;
  if (!o.get("--frames").empty()) {
    for (auto& s : split(o.get("--frames"))) frames.push_back(uint32_t(std::stoul(s)));
  } else {
    const uint32_t every = uint32_t(std::max(1, std::stoi(o.get("--every", "1"))));
    for (uint32_t f = 0; f < file.frame_count; f += every) frames.push_back(f);
  }
  const judge::BsFormat bsf = judge::parse_bs_format(o.get("--bs-format", o.get("--bs").empty() ? "none" : "f32"));
  std::vector<judge::Oracle> oracles;
  for (auto& s : split(o.get("--oracle", "prod"))) oracles.push_back(judge::parse_oracle(s));
  const t0::Mode mode = parse_mode(o.get("--mode", "hybrid64"));
  const bool where = o.flags.count("--where"), do_bleed = o.flags.count("--bleed");
  const int threads = std::stoi(o.get("--threads", "0"));
  const std::string name = o.get("--name", base_name(path));
  t0::ThreadPool pool(threads);
  for (const auto& sc : split(o.get("--scales", "1"))) {
    const float scale = std::stof(sc);
    std::vector<judge::Result> total(oracles.size());
    uint64_t bleed_short = 0, bleed_interior = 0;
    int bleed_max = 0;
    for (uint32_t fr : frames) {
      const int W = perf::pdl::frame_width(file, scale), H = perf::pdl::frame_height(file, scale);
      const std::string cp = subst(subst(o.get("--cand"), "{frame}", std::to_string(fr)), "{scale}", sc);
      const std::vector<uint8_t> rgba = read_all(cp, 4 * size_t(W) * size_t(H));
      std::vector<uint8_t> bs;
      if (bsf != judge::BsFormat::None) {
        const std::string bp = subst(subst(o.get("--bs"), "{frame}", std::to_string(fr)), "{scale}", sc);
        bs = read_all(bp, judge::bs_bytes_per_pixel(bsf) * size_t(W) * size_t(H));
      }
      const judge::Frame cand{W, H, rgba.data(), bs.empty() ? nullptr : bs.data(), bsf};
      for (size_t k = 0; k < oracles.size(); ++k) {
        const judge::Reference ref = judge::reference(file, fr, scale, oracles[k], pool, mode);
        const judge::Result r = judge::compare(ref, cand);
        judge::accumulate(total[k], r);
        std::printf("{\"workload\": \"%s\", \"frame\": %u, \"scale\": %s, \"oracle\": \"%s\", \"mode\": \"%s\", \"hash\": \"%s\", \"result\": %s}\n",
                    name.c_str(), fr, sc.c_str(), judge::oracle_name(oracles[k]), t0::mode_name(mode), judge::frame_hash(cand).c_str(),
                    judge::to_json(r, where).c_str());
      }
      if (do_bleed) {
        const judge::Bleed b = judge::bleed(path, fr, double(scale), cand, threads);
        bleed_short += b.short_px;
        bleed_interior += b.interior;
        bleed_max = std::max({bleed_max, b.max_code[0], b.max_code[1], b.max_code[2]});
        std::printf("{\"workload\": \"%s\", \"frame\": %u, \"scale\": %s, \"bleed\": %s}\n", name.c_str(), fr, sc.c_str(),
                    judge::to_json(b).c_str());
      }
      std::fflush(stdout);
    }
    for (size_t k = 0; k < oracles.size(); ++k)
      std::printf("{\"workload\": \"%s\", \"summary\": true, \"frames\": %zu, \"scale\": %s, \"oracle\": \"%s\", \"mode\": \"%s\", \"result\": %s}\n",
                  name.c_str(), frames.size(), sc.c_str(), judge::oracle_name(oracles[k]), t0::mode_name(mode),
                  judge::to_json(total[k], where).c_str());
    if (do_bleed)
      std::printf("{\"workload\": \"%s\", \"summary\": true, \"frames\": %zu, \"scale\": %s, \"bleed\": {\"interior\": %llu, \"short_px\": %llu, \"max_code\": %d, \"zero_bleed\": %s}}\n",
                  name.c_str(), frames.size(), sc.c_str(), (unsigned long long)bleed_interior, (unsigned long long)bleed_short, bleed_max,
                  bleed_max == 0 ? "true" : "false");
    std::fflush(stdout);
  }
  return 0;
}

void write_file(const std::string& path, const void* data, size_t n) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) throw std::runtime_error("cannot write " + base_name(path));
  bool ok = std::fwrite(data, 1, n, f) == n;
  ok &= std::fclose(f) == 0;
  if (!ok) throw std::runtime_error("cannot write " + base_name(path));
}

int cmd_oracle(const Opts& o) {
  if (o.pos.size() != 1 || o.get("--out").empty()) throw std::runtime_error("oracle needs FILE.pdl and --out PREFIX");
  const perf::pdl::File file = perf::pdl::read(o.pos[0]);
  t0::ThreadPool pool(std::stoi(o.get("--threads", "0")));
  const judge::Reference r = judge::reference(file, uint32_t(std::stoul(o.get("--frame", "0"))), std::stof(o.get("--scale", "1")),
                                              judge::parse_oracle(o.get("--oracle", "prod")), pool, parse_mode(o.get("--mode", "hybrid64")));
  write_file(o.get("--out") + ".rgba8", r.rgba8.data(), r.rgba8.size());
  write_file(o.get("--out") + ".bs.f32", r.overlay.alpha_at.data(), r.overlay.alpha_at.size() * 4);
  const judge::Frame f{r.width, r.height, r.rgba8.data(), r.overlay.alpha_at.data(), judge::BsFormat::F32};
  std::printf("{\"size\": [%d, %d], \"hash\": \"%s\"}\n", r.width, r.height, judge::frame_hash(f).c_str());
  return 0;
}

int cmd_hash(const Opts& o) {
  if (o.pos.size() != 1 || o.get("--size").empty()) throw std::runtime_error("hash needs RGBA8 and --size WxH");
  const std::string sz = o.get("--size");
  const int W = std::stoi(sz.substr(0, sz.find('x'))), H = std::stoi(sz.substr(sz.find('x') + 1));
  const auto rgba = read_all(o.pos[0], 4 * size_t(W) * size_t(H));
  const judge::BsFormat bsf = judge::parse_bs_format(o.get("--bs-format", o.get("--bs").empty() ? "none" : "f32"));
  std::vector<uint8_t> bs;
  if (bsf != judge::BsFormat::None) bs = read_all(o.get("--bs"), judge::bs_bytes_per_pixel(bsf) * size_t(W) * size_t(H));
  std::printf("%s\n", judge::frame_hash({W, H, rgba.data(), bs.empty() ? nullptr : bs.data(), bsf}).c_str());
  return 0;
}

std::string json_string(const std::string& line, const std::string& key) {
  const std::string k = "\"" + key + "\"";
  size_t i = line.find(k);
  if (i == std::string::npos) return "";
  i = line.find(':', i + k.size());
  if (i == std::string::npos) return "";
  i = line.find('"', i);
  if (i == std::string::npos) return "";
  const size_t j = line.find('"', i + 1);
  return j == std::string::npos ? "" : line.substr(i + 1, j - i - 1);
}

int cmd_identity(const Opts& o) {
  std::map<std::string, std::map<std::string, uint64_t>> seen;
  uint64_t lines = 0;
  for (const auto& p : o.pos) {
    std::ifstream f(p);
    if (!f) throw std::runtime_error("cannot read " + base_name(p));
    for (std::string line; std::getline(f, line);) {
      if (line.empty()) continue;
      std::string key, hash;
      if (line[0] == '{') {
        key = json_string(line, "key");
        hash = json_string(line, "hash");
      } else {
        const size_t t = line.find('\t');
        if (t == std::string::npos) continue;
        key = line.substr(0, t);
        const size_t u = line.find('\t', t + 1);
        hash = line.substr(t + 1, u == std::string::npos ? std::string::npos : u - t - 1);
      }
      if (key.empty() || hash.empty()) continue;
      ++seen[key][hash];
      ++lines;
    }
  }
  uint64_t bad = 0;
  for (const auto& [k, hs] : seen)
    if (hs.size() > 1) {
      ++bad;
      std::printf("{\"key\": \"%s\", \"distinct_hashes\": %zu}\n", k.c_str(), hs.size());
    }
  std::printf("{\"identity\": %s, \"keys\": %zu, \"lines\": %llu, \"keys_disagreeing\": %llu}\n", bad ? "false" : "true", seen.size(),
              (unsigned long long)lines, (unsigned long long)bad);
  return bad ? 1 : 0;
}

int cmd_anchor(const Opts& o) {
  if (o.pos.size() != 1) throw std::runtime_error("anchor needs DIR");
  const std::string dir = o.pos[0];
  for (const auto& form : split(o.get("--forms", "V0a,V0b,V1,V2"))) {
    if (!o.get("--cand").empty()) {
      const perf::pdl::File file = perf::pdl::read(dir + "/Z-" + form + ".pdl");
      const int W = perf::pdl::frame_width(file, 1.f), H = perf::pdl::frame_height(file, 1.f);
      const auto rgba = read_all(subst(o.get("--cand"), "{form}", form), 4 * size_t(W) * size_t(H));
      std::printf("{\"source\": \"candidate\", \"anchor\": %s}\n", judge::to_json(judge::anchor_band(dir, form, {W, H, rgba.data()})).c_str());
      continue;
    }
    const perf::pdl::File file = perf::pdl::read(dir + "/Z-" + form + ".pdl");
    t0::ThreadPool pool(0);
    for (judge::Oracle orc : {judge::Oracle::Production, judge::Oracle::Fxp}) {
      const judge::Reference r = judge::reference(file, 0, 1.f, orc, pool);
      std::printf("{\"source\": \"%s\", \"anchor\": %s}\n", judge::oracle_name(orc),
                  judge::to_json(judge::anchor_band(dir, form, {r.width, r.height, r.rgba8.data()})).c_str());
    }
  }
  return 0;
}

int cmd_selftest(const Opts& o) {
  if (o.pos.size() != 1) throw std::runtime_error("selftest needs FILE.pdl");
  int bad = 0;
  // The half rule at its boundaries (expected values from IEEE 754 binary16).
  const std::pair<float, uint16_t> halves[] = {
      {0.f, 0x0000}, {1.f, 0x3C00}, {0.5f, 0x3800}, {65504.f, 0x7BFF}, {65519.f, 0x7BFF}, {65520.f, 0x7C00},
      {6.103515625e-05f, 0x0400}, {5.9604644775390625e-08f, 0x0001}, {2.98023223876953125e-08f, 0x0000},
      {4.4703483581542969e-08f, 0x0001}, {1.00048828125f, 0x3C00}, {1.00146484375f, 0x3C02}, {-2.f, 0xC000}};
  for (auto [f, h] : halves)
    if (judge::to_half(f) != h) {
      std::printf("{\"selftest\": \"to_half\", \"value\": %.9g, \"got\": %u, \"want\": %u}\n", double(f), judge::to_half(f), h);
      ++bad;
    }
  const perf::pdl::File file = perf::pdl::read(o.pos[0]);
  const uint32_t fr = uint32_t(std::stoul(o.get("--frame", "0")));
  const float scale = std::stof(o.get("--scale", "1"));
  t0::ThreadPool pool(0), one(1);
  const judge::Reference p = judge::reference(file, fr, scale, judge::Oracle::Production, pool);
  const judge::Reference p1 = judge::reference(file, fr, scale, judge::Oracle::Production, one);
  const judge::Reference x = judge::reference(file, fr, scale, judge::Oracle::Fxp, pool);
  std::vector<uint16_t> h16(p.overlay.alpha_at.size());
  std::vector<uint8_t> u8(p.overlay.alpha_at.size());
  for (size_t i = 0; i < h16.size(); ++i) {
    h16[i] = judge::to_half(p.overlay.alpha_at[i]);
    u8[i] = judge::q(p.overlay.alpha_at[i]);
  }
  for (judge::BsFormat f : {judge::BsFormat::F32, judge::BsFormat::F16, judge::BsFormat::U8}) {
    const void* bs = f == judge::BsFormat::F32 ? static_cast<const void*>(p1.overlay.alpha_at.data())
                     : f == judge::BsFormat::F16 ? static_cast<const void*>(h16.data()) : static_cast<const void*>(u8.data());
    const judge::Result r = judge::compare(p, {p1.width, p1.height, p1.rgba8.data(), bs, f});
    const bool ok = r.colour.identical == r.colour.pixels && r.bs.identical == r.bs.pixels && r.unwritten == 0;
    bad += !ok;
    std::printf("{\"selftest\": \"production at 1 thread against itself, b_s %s\", \"ok\": %s, \"result\": %s}\n",
                f == judge::BsFormat::F32 ? "f32" : f == judge::BsFormat::F16 ? "f16" : "u8", ok ? "true" : "false",
                judge::to_json(r).c_str());
  }
  const judge::Frame pf{p.width, p.height, p.rgba8.data(), p.overlay.alpha_at.data(), judge::BsFormat::F32};
  const judge::Frame p1f{p1.width, p1.height, p1.rgba8.data(), p1.overlay.alpha_at.data(), judge::BsFormat::F32};
  const bool hashes = judge::frame_hash(pf) == judge::frame_hash(p1f);
  bad += !hashes;
  std::printf("{\"selftest\": \"hash equal across thread counts\", \"ok\": %s}\n", hashes ? "true" : "false");
  const judge::Result r = judge::compare(p, {x.width, x.height, x.rgba8.data(), x.overlay.alpha_at.data(), judge::BsFormat::F32});
  std::printf("{\"selftest\": \"FXP against production (a distribution, no pass or fail)\", \"result\": %s}\n", judge::to_json(r).c_str());
  std::vector<uint8_t> holed = p.rgba8;
  for (size_t i = 3; i < holed.size(); i += 4 * 997) holed[i] = 0;  // pixels the candidate never wrote
  const judge::Result u = judge::compare(p, {p.width, p.height, holed.data()});
  const uint64_t want = (holed.size() / 4 + 996) / 997;
  bad += u.unwritten != want;
  std::printf("{\"selftest\": \"unwritten pixels counted\", \"ok\": %s, \"unwritten\": %llu, \"want\": %llu}\n",
              u.unwritten == want ? "true" : "false", (unsigned long long)u.unwritten, (unsigned long long)want);
  return bad ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: tier0n-judge compare|oracle|hash|identity|anchor|selftest ... (see the source's head)");
    const std::string cmd = argv[1];
    const Opts o = parse(argc, argv, {"--bleed", "--where"});
    if (cmd == "compare") return cmd_compare(o);
    if (cmd == "oracle") return cmd_oracle(o);
    if (cmd == "hash") return cmd_hash(o);
    if (cmd == "identity") return cmd_identity(o);
    if (cmd == "anchor") return cmd_anchor(o);
    if (cmd == "selftest") return cmd_selftest(o);
    throw std::runtime_error("unknown command " + cmd);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-judge: %s\n", e.what());
    return 2;
  }
}
