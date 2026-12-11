// tier0n-fd15-shim: lets perf/tools/pdl/judge_fixtures.py judge any candidate that can render a frame. Linked as
// `pld-tier0` in a bin directory beside `pld-exact` and `pld-compare` (tools/judge_bin.sh), it answers the one
// call the script makes:
//
//   pld-tier0 render PDL --out PREFIX --frames F --scales S --mode M --threads T
//
// For each frame and scale it obtains the candidate's RGBA8 (width * height * 4 bytes, the frame over its
// background, rows top to bottom), writes PREFIX_f<F>_s<S>.f32 from it (judge.h write_fd15_frame) and prints one
// JSON line with "overflows" and "complex_tiles" (0) and the frame's hash. The RGBA8 comes from:
//   TIER0N_CANDIDATE   a shell command template run once per frame and scale; {pdl}, {frame}, {scale}, {mode},
//                      {threads} and {out} are replaced ({out}: the RGBA8 file the command must write). Its stdout
//                      goes to stderr, so the script reads only the shim's line.
//   TIER0N_SHIM_ORACLE prod | fxp: the judge's own oracle composited to RGBA8 (the adapter's self-test: production
//                      through the 8-bit form must still meet FD15; FXP's rule likewise).
// Options the script never passes (--wide, --repeat, --tolerance, --overlay) are refused, so a judged run cannot
// silently mean something else.
#include <cstdio>
#include <cstdlib>
#include <fstream>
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

std::string quote(const std::string& s) {  // for sh
  std::string o = "'";
  for (char c : s) o += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return o + "'";
}

std::string fmt_scale(float s) {  // as pld-tier0 names its files
  char b[32];
  std::snprintf(b, sizeof b, "%g", double(s));
  return b;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    std::vector<std::string> v(argv + 1, argv + argc);
    if (v.empty() || v[0] != "render") throw std::runtime_error("only `render` is provided (the call judge_fixtures.py makes)");
    std::string pdl_path, out, frames, scales = "1", mode = "hybrid64", threads = "0";
    for (size_t i = 1; i < v.size(); ++i) {
      const std::string& s = v[i];
      auto next = [&]() -> const std::string& {
        if (i + 1 >= v.size()) throw std::runtime_error(s + " needs a value");
        return v[++i];
      };
      if (s == "--out") out = next();
      else if (s == "--frames") frames = next();
      else if (s == "--scales") scales = next();
      else if (s == "--mode") mode = next();
      else if (s == "--threads") threads = next();
      else if (!s.empty() && s[0] == '-') throw std::runtime_error("option " + s + " is not part of the judged call");
      else if (pdl_path.empty()) pdl_path = s;
      else throw std::runtime_error("one PDL file");
    }
    if (pdl_path.empty() || out.empty() || frames.empty()) throw std::runtime_error("render needs PDL, --out and --frames");
    const char* cand = std::getenv("TIER0N_CANDIDATE");
    const char* oracle = std::getenv("TIER0N_SHIM_ORACLE");
    if (!cand && !oracle) throw std::runtime_error("set TIER0N_CANDIDATE (a command template) or TIER0N_SHIM_ORACLE (prod|fxp)");
    const perf::pdl::File file = perf::pdl::read(pdl_path);
    t0::ThreadPool pool(std::stoi(threads));
    for (const auto& sc : split(scales)) {
      const float scale = std::stof(sc);
      const std::string stext = fmt_scale(scale);
      const int W = perf::pdl::frame_width(file, scale), H = perf::pdl::frame_height(file, scale);
      for (const auto& fs : split(frames)) {
        const uint32_t fr = uint32_t(std::stoul(fs));
        std::vector<uint8_t> rgba;
        std::string who;
        if (cand) {
          const std::string tmp = out + "_f" + std::to_string(fr) + "_s" + stext + ".rgba8";
          std::string cmd = cand;
          cmd = subst(cmd, "{pdl}", quote(pdl_path));
          cmd = subst(cmd, "{frame}", std::to_string(fr));
          cmd = subst(cmd, "{scale}", stext);
          cmd = subst(cmd, "{mode}", mode);
          cmd = subst(cmd, "{threads}", threads);
          cmd = subst(cmd, "{out}", quote(tmp));
          const int rc = std::system(("( " + cmd + " ) 1>&2").c_str());
          if (rc != 0) throw std::runtime_error("the candidate command failed (status " + std::to_string(rc) + ")");
          std::ifstream f(tmp, std::ios::binary);
          rgba.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
          std::remove(tmp.c_str());
          if (rgba.size() != 4 * size_t(W) * size_t(H))
            throw std::runtime_error("the candidate wrote " + std::to_string(rgba.size()) + " bytes, " +
                                     std::to_string(4 * size_t(W) * size_t(H)) + " expected");
          who = "command";
        } else {
          const judge::Reference r = judge::reference(file, fr, scale, judge::parse_oracle(oracle), pool);
          rgba = r.rgba8;
          who = std::string("oracle:") + oracle;
        }
        const judge::Frame f{W, H, rgba.data()};
        judge::write_fd15_frame(out, fr, stext, f);
        std::printf("%s\n", judge::fd15_line(who, fr, stext, f).c_str());
        std::fflush(stdout);
      }
    }
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-fd15-shim: %s\n", e.what());
    return 2;
  }
}
