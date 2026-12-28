// Where the time of one edit of a shader goes, stage by stage: `edit-times [runs] [--metal] [--only <words of a name>] [--file <path> <type>
// <kind>] [--keep <folder for the SPIR-V>]`, where nothing else runs (`devcloud run --alone`). For each shader of edits.h, or the one file, medians in ms of runs that
// each have another number in the text: what whoever waits sees (wall) and what the processor spent on it, and below that the stages, which
// lie side by side where each is a process of its own; with --metal, when Metal's text has come, which a package that is kept waits for. `first`: the wall of a run before those, with no engine's part kept yet (shells.h), as
// one that follows a change of what the shader reads of its point has it. By hand, in no gate; shaderc_test's bounds stand in its place there.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <thread>

#include "edits.h"

namespace {

using namespace palladion::shaderc;

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return 1000 * v[v.size() / 2];
}
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Stage {
  std::vector<double> from, wall, processor, optimiser;
  std::uint32_t words = 0;
};

}  // namespace

int main(int argc, char** argv) {
  int runs = 9;
  bool metal = false;
  std::string only, text, keep;
  std::vector<edits::Sample> all = edits::samples();
  const std::map<std::string, bool wire::CompileT::*> kinds = {{"effect", nullptr}, {"texel", &wire::CompileT::texel}, {"paint", &wire::CompileT::paint}, {"material", &wire::CompileT::material}, {"matter", &wire::CompileT::matter}, {"space", &wire::CompileT::space}};
  std::string type = "E";
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--metal") metal = true;
    else if (a == "--only" && i + 1 < argc) only = argv[++i];
    else if (a == "--keep" && i + 1 < argc) keep = argv[++i];
    else if (a == "--file" && i + 3 < argc && kinds.contains(argv[i + 3])) {
      std::ifstream in(argv[i + 1]);
      text.assign(std::istreambuf_iterator<char>(in), {});
      text += "\nstatic const float pldEdit = EDIT;\n";
      type = argv[i + 2];
      all = {{argv[i + 1], text.c_str(), kinds.at(argv[i + 3])}};
      i += 3;
    } else if (std::atoi(a.c_str()) > 0) runs = std::atoi(a.c_str());
    else return std::fprintf(stderr, "edit-times [runs] [--metal] [--only <words>] [--keep <folder>] [--file <path> <type> effect|texel|paint|material|matter|space]\n"), 2;
  }
  // Kept here alone, so that the first of each finds nothing.
  char kept[] = "/tmp/edit-times.XXXXXX";
  if (!::mkdtemp(kept)) return 1;
  ::setenv("XDG_CACHE_HOME", kept, 1);
  Client& client = Client::shared();
  (void)client.version();
  std::printf("%-26s%9s%11s%9s%9s%11s%9s\n", "ms", "from", "wall", "", "processor", "optimiser", "words");
  for (const edits::Sample& s : all) {
    if (std::string(s.name).find(only) == std::string::npos) continue;
    std::vector<double> wall, processor, trial, metals;
    std::vector<std::pair<std::string, Stage>> stages;
    std::uint64_t steps = 0;
    double first = 0;
    std::uint32_t made = 0, made_first = 0;
    for (int k = -1; k < runs; ++k) {
      auto q = edits::edited(s, k, metal);
      q.compile->type_name = type;
      // As the build asks: Metal's text in a request of its own, beside the other.
      auto of_metal = q;
      if (metal) of_metal.compile->spirv = false;
      q.compile->metal = false;
      const double began = now();
      double metal_done = 0;
      std::thread other;
      if (metal) other = std::thread([&] { (void)client.ask(of_metal), metal_done = now(); });
      const auto r = client.ask(q);
      const double done = now();
      if (metal) other.join();
      if (r->ended != wire::Ended::Well || !r->compiled || r->compiled->codes.empty()) {
        std::printf("%s: %s\n", s.name, r->ended == wire::Ended::OutOfTime ? "out of time" : "not compiled");
        if (r->compiled)
          for (const auto& m : r->compiled->messages) std::printf("  %s:%u: %s\n", m->file.c_str(), m->line, m->text.c_str());
        break;
      }
      const double tries = now();
      const auto c = client.ask(edits::tried(*r->compiled, 0x3f000000u));
      trial.push_back(now() - tries);
      if (c->checked) {
        steps = c->checked->steps;
        if (k < 0)
          for (const auto& m : c->checked->messages) std::printf("  tried: %s:%u: %s\n", m->file.c_str(), m->line, m->text.c_str());
      }
      (k < 0 ? made_first : made) = edits::made(*r->compiled);
      if (!keep.empty())
        for (const auto& c : r->compiled->codes) {
          const std::string of = c->kernel.empty() ? r->compiled->kernel : c->kernel;
          std::ofstream(keep + "/" + type + "." + of + ".spv", std::ios::binary).write(reinterpret_cast<const char*>(c->code.data()), std::streamsize(c->code.size()));
        }
      if (k < 0) {
        first = done - began, trial.clear();
        continue;
      }
      if (metal) metals.push_back(metal_done - began);
      wall.push_back(done - began), processor.push_back(r->compiled->processor);
      for (const auto& x : r->compiled->stages) {
        auto at = std::find_if(stages.begin(), stages.end(), [&](const auto& had) { return had.first == x->name; });
        if (at == stages.end()) at = stages.insert(stages.end(), {x->name, {}});
        at->second.from.push_back(x->from), at->second.wall.push_back(x->wall), at->second.processor.push_back(x->processor), at->second.optimiser.push_back(x->optimiser);
        at->second.words = x->words;
      }
    }
    if (wall.empty()) continue;
    std::printf("%-26s%9s%11.1f%9s%9.1f%20u   first %.0f, %u\n", s.name, "", median(wall), "", median(processor), made, 1000 * first, made_first);
    std::sort(stages.begin(), stages.end(), [](const auto& a, const auto& b) { return median(a.second.from) < median(b.second.from); });
    for (const auto& [name, x] : stages) {
      std::printf("  %-24s%9.1f%11.1f%9s%9.1f%11.1f", name.c_str(), median(x.from), median(x.wall), "", median(x.processor), median(x.optimiser));
      if (x.words) std::printf("%9u", x.words);
      std::printf("\n");
    }
    if (metal) std::printf("  %-24s%9s%11.1f\n", "Metal's text, beside", "", median(metals));
    std::printf("  %-24s%9s%11.1f   %llu steps\n", "the trial, after", "", median(trial), static_cast<unsigned long long>(steps));
    std::fflush(stdout);
  }
  std::error_code ec;
  std::filesystem::remove_all(kept, ec);
}
