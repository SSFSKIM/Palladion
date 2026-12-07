// The closed-form runner's JSON and command line (C1 K4.b).
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>

#include "../../tools/cli.h"
#include "palladion/ir/schema.h"
#include "palladion/reference/closedform.h"

namespace palladion::reference::closedform {

namespace fs = std::filesystem;

std::string to_json(const std::vector<Result>& results) {
  size_t passed = 0;
  for (const Result& r : results) passed += r.pass;
  cli::Json j;
  j.obj().kv("fixtures", results.size()).kv("passed", passed).kv("failed", results.size() - passed);
  j.key("results").arr();
  for (const Result& r : results) {
    j.obj().kv("name", r.name).kv("pass", r.pass);
    if (!r.error.empty()) j.kv("error", r.error);
    j.key("snapshot_diagnostics").arr();
    for (const std::string& d : r.snapshot_diagnostics) j.val(d);
    j.end();
    j.kv("width", (unsigned long long)r.width).kv("height", (unsigned long long)r.height);
    j.kv("tolerance_codes", r.tolerance_codes).kv("max_code_diff", r.max_code_diff);
    j.kv("pixels_beyond_tolerance", (unsigned long long)r.pixels_beyond_tolerance);
    j.key("entity").obj().kv("checked", (unsigned long long)r.entity_checked);
    j.kv("mismatches", (unsigned long long)r.entity_mismatches).kv("missing", r.entity_missing).end();
    j.key("worst").arr();
    for (const WorstPixel& w : r.worst)
      j.obj().kv("x", (unsigned long long)w.x).kv("y", (unsigned long long)w.y).kv("channel", w.channel)
          .kv("expected_code", w.expected_code).kv("expected", w.expected).kv("got", w.got).end();
    j.end();
    j.key("expected_values").arr();
    for (const auto& [code, count] : r.expected_values) {
      j.obj().key("code").arr().val(code[0]).val(code[1]).val(code[2]).end();
      j.kv("pixels", (unsigned long long)count).end();
    }
    j.end().end();
  }
  j.end().end();
  return j.text();
}

namespace {

void write_bytes(const fs::path& p, const Bytes& b) {
  fs::path tmp = p;
  tmp += ".tmp";
  std::ofstream f(tmp, std::ios::binary);
  f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
  f.close();
  if (!f) throw std::runtime_error("cannot write " + p.string());
  fs::rename(tmp, p);
}

std::optional<Bytes> read_bytes(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return std::nullopt;
  Bytes b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (f.bad()) throw std::runtime_error("cannot read " + p.string());
  return b;
}

const char* kUsage =
    "usage: pld-closedform list\n"
    "       pld-closedform export DIR [NAME...]\n"
    "       pld-closedform check RENDERED_DIR [--json OUT] [NAME...]\n"
    "export writes per fixture NAME.snapshot.bin (FrameSnapshot), NAME.preset.bin (Preset) and\n"
    "resources/<blake3 hex>; a renderer writes NAME.rgba8 (RGBA8, sRGB-encoded, top row first) and,\n"
    "if it has them, NAME.entity.u32 (little-endian) into RENDERED_DIR; check judges them.\n"
    "Exit status: 0 every fixture passes, 1 one fails, 2 error.\n";

bool selected(const std::vector<std::string>& names, const std::string& n) {
  return names.empty() || std::find(names.begin(), names.end(), n) != names.end();
}

void check_names(const std::vector<std::string>& names) {
  for (const std::string& n : names) {
    bool found = false;
    for (const Fixture& f : fixtures()) found = found || f.name == n;
    if (!found) throw std::runtime_error("unknown fixture " + n);
  }
}

}  // namespace

int cli_main(int argc, char** argv) {
  try {
    cli::Args a;
    for (int i = 1; i < argc; ++i) a.v.push_back(argv[i]);
    if (!a.more()) {
      std::fputs(kUsage, stderr);
      return 2;
    }
    const std::string mode = a.next("mode");
    if (mode == "list") {
      for (const Fixture& f : fixtures()) std::printf("%s\t%s\n", f.name.c_str(), f.summary.c_str());
      return 0;
    }
    if (mode == "export") {
      const fs::path dir = a.next("DIR");
      std::vector<std::string> names(a.v.begin() + long(a.i), a.v.end());
      check_names(names);
      fs::create_directories(dir / "resources");
      for (const Fixture& f : fixtures()) {
        if (!selected(names, f.name)) continue;
        Built b = f.build();
        Result r = prepare(f, b);
        if (!r.error.empty()) throw std::runtime_error(f.name + ": " + r.error);
        write_bytes(dir / (f.name + ".snapshot.bin"), b.snapshot);
        write_bytes(dir / (f.name + ".preset.bin"), b.preset);
        for (const auto& [h, bytes] : b.resources) write_bytes(dir / "resources" / h.hex(), bytes);
      }
      return 0;
    }
    if (mode == "check") {
      const fs::path rendered = a.next("RENDERED_DIR");
      std::string json_out;
      std::vector<std::string> names;
      while (a.more()) {
        std::string s = a.next("argument");
        if (s == "--json")
          json_out = a.next("--json OUT");
        else if (s.rfind("--", 0) == 0)
          throw std::runtime_error("unknown option " + s);
        else
          names.push_back(s);
      }
      check_names(names);
      std::vector<Result> results = run(
          [&](const RenderInput& in) {
            auto rgba = read_bytes(rendered / (in.name + ".rgba8"));
            if (!rgba) throw std::runtime_error("no " + in.name + ".rgba8 in " + rendered.string());
            const auto* settings = flatbuffers::GetRoot<palladion::schema::Preset>(in.preset.data())->settings();
            Rendered out;
            out.width = settings->output_width();
            out.height = settings->output_height();
            out.rgba8 = std::move(*rgba);
            if (auto ent = read_bytes(rendered / (in.name + ".entity.u32"))) {
              if (ent->size() % 4) throw std::runtime_error(in.name + ".entity.u32 is not a whole number of u32");
              std::vector<std::uint32_t> ids(ent->size() / 4);
              for (size_t i = 0; i < ids.size(); ++i)
                ids[i] = std::uint32_t((*ent)[i * 4]) | std::uint32_t((*ent)[i * 4 + 1]) << 8 |
                         std::uint32_t((*ent)[i * 4 + 2]) << 16 | std::uint32_t((*ent)[i * 4 + 3]) << 24;
              out.entity = std::move(ids);
            }
            return out;
          },
          names);
      const std::string text = to_json(results);
      if (json_out.empty())
        std::puts(text.c_str());
      else
        cli::write_text(json_out, text);
      bool any_error = false, all_pass = true;
      for (const Result& r : results) {
        any_error = any_error || !r.error.empty();
        all_pass = all_pass && r.pass;
        std::fprintf(stderr, "%s %s%s%s\n", r.pass ? "PASS" : "FAIL", r.name.c_str(), r.error.empty() ? "" : ": ",
                     r.error.c_str());
      }
      return all_pass ? 0 : any_error ? 2 : 1;
    }
    std::fputs(kUsage, stderr);
    return 2;
  } catch (const std::exception& ex) {
    std::fprintf(stderr, "pld-closedform: error: %s\n", ex.what());
    return 2;
  }
}

}  // namespace palladion::reference::closedform
