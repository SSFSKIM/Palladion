// pld-ocio-check: OpenColorIO's CPU processor on the registered patch set (C1 FD15).
#include <cstdio>

#include "cli.h"
#include "palladion/reference/ocio_check.h"

using namespace palladion::reference;

static const char* kUsage = R"(usage:
  pld-ocio-check patches --out PATCHES.f32
      the registered patch set as RGBA float32 (scene-linear, Rec.709 primaries), 64 wide;
      prints its name, size and the group of each row range
  pld-ocio-check expect VIEW --out EXPECTED.png
  pld-ocio-check compare VIEW --candidate CAND [--size WxH --format rgba8|rgb8] [--max-code N] [--json OUT]
      CAND: the GPU's 8-bit output for PATCHES (PNG, or raw with --size); passes when every
      patch is within N codes (default 1) of the expectation and the view defines every patch
  pld-ocio-check list --config C
VIEW: --config PATH|ocio://NAME --input-space S --display D --view V
)";

int main(int argc, char** argv) {
  try {
    cli::Args a{std::vector<std::string>(argv + 1, argv + argc)};
    if (!a.more() || a.peek() == "-h" || a.peek() == "--help") {
      std::fputs(kUsage, a.more() ? stdout : stderr);
      return a.more() ? 0 : 2;
    }
    std::string mode = a.next("mode"), out, cand, format, json;
    ocio::View v;
    std::optional<std::pair<int, int>> size;
    int max_code = 1;
    while (a.more()) {
      std::string s = a.next("argument");
      if (s == "--config") v.config = a.next("--config");
      else if (s == "--input-space") v.input_space = a.next("--input-space");
      else if (s == "--display") v.display = a.next("--display");
      else if (s == "--view") v.view = a.next("--view");
      else if (s == "--out") out = a.next("--out");
      else if (s == "--candidate") cand = a.next("--candidate");
      else if (s == "--size") size = cli::parse_size(a.next("--size"));
      else if (s == "--format") format = a.next("--format");
      else if (s == "--max-code") max_code = std::stoi(a.next("--max-code"));
      else if (s == "--json") json = a.next("--json");
      else throw std::runtime_error("unexpected argument " + s);
    }
    auto need_view = [&]() {
      if (v.config.empty() || v.input_space.empty() || v.display.empty() || v.view.empty())
        throw std::runtime_error("--config, --input-space, --display and --view are all required");
    };
    cli::Json j;
    j.obj().kv("tool", "pld-ocio-check").kv("mode", mode).kv("patch_set", ocio::kPatchSet);
    bool pass = true;
    if (mode == "patches") {
      if (out.empty()) throw std::runtime_error("--out required");
      ImageF32 img = ocio::patch_image();
      write_raw(out, img.v.data(), img.v.size() * 4);
      j.key("size").arr().val(img.width).val(img.height).end();
      auto p = ocio::patches();
      j.key("groups").arr();
      for (size_t i = 0; i < p.size();) {
        size_t k = i;
        while (k < p.size() && p[k].group == p[i].group) ++k;
        j.obj().kv("group", p[i].group).kv("first", i).kv("count", k - i).end();
        i = k;
      }
      j.end();
    } else if (mode == "list") {
      if (v.config.empty()) throw std::runtime_error("--config required");
      std::fputs(ocio::describe(v.config).c_str(), stdout);
      return 0;
    } else if (mode == "expect" || mode == "compare") {
      need_view();
      ocio::Expected e = ocio::expected_codes(v);
      ocio::Provenance pv = ocio::provenance(v);
      j.kv("config", v.config).kv("input_space", v.input_space).kv("display", v.display).kv("view", v.view);
      j.kv("ocio_version", pv.ocio_version).kv("config_cache_id", pv.config_cache_id).kv("processor_cache_id", pv.processor_cache_id);
      j.key("non_finite_patches").arr();
      for (int i : e.non_finite) j.val(i);
      j.end();
      if (mode == "expect") {
        if (out.empty()) throw std::runtime_error("--out required");
        write_png(out, e.codes);
      } else {
        if (cand.empty()) throw std::runtime_error("--candidate required");
        ImageU8 c;
        if (format.empty() || format == "png") {
          c = read_png(cand);
        } else {
          if (!size) throw std::runtime_error("raw candidate needs --size");
          c = read_raw_u8(cand, size->first, size->second, format == "rgba8" ? 4 : 3);
        }
        ocio::Comparison r = ocio::compare(e, c);
        // A patch the view leaves undefined is a failed comparison, not an agreeing one.
        pass = r.max_abs_code <= max_code && e.non_finite.empty();
        j.kv("candidate", cand).kv("patches_compared", r.patches_compared).kv("max_abs_code", r.max_abs_code)
            .kv("patches_beyond_1", r.patches_beyond_1).kv("worst_patch", r.worst_patch);
        if (r.worst_patch >= 0) {
          const ocio::Patch p = ocio::patches()[size_t(r.worst_patch)];
          j.key("worst_patch_rgb").arr().val(double(p.rgb[0])).val(double(p.rgb[1])).val(double(p.rgb[2])).end();
          j.kv("worst_patch_group", p.group);
        }
        j.kv("max_code", max_code).kv("pass", pass);
      }
    } else {
      throw std::runtime_error("unknown mode " + mode);
    }
    j.end();
    std::puts(j.text().c_str());
    if (!json.empty()) cli::write_text(json, j.text());
    return pass ? 0 : 1;
  } catch (std::exception& e) {
    std::fprintf(stderr, "pld-ocio-check: error: %s\n", e.what());
    return 2;
  }
}
