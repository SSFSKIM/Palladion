// THROWAWAY (the composite's prices on the Mac): the GPU time of single chunks of coverage2d.compose. Run it alone on the machine
// and without validation (PALLADION_GPU_NO_VALIDATION=1). On Metal every lap follows graph-check's filler, so the GPU is awake.
//   pld-n5-chunk-times counts  OUT.jsonl LAPS hardware|cpu -           SCENE...   what each scene's axis holds; nothing is timed
//   pld-n5-chunk-times first   OUT.jsonl LAPS hardware|cpu -           SCENE...   the whole pass in one dispatch call, under no bound
//   pld-n5-chunk-times chunks  OUT.jsonl LAPS hardware|cpu -           SCENE...   the records, the heaviest runs of 1 to 4096 tiles of each half,
//                                                                                 each half, all of it, and the whole pass in chunks
//   pld-n5-chunk-times deep    OUT.jsonl LAPS hardware|cpu -           SCENE...   as first, and none after one that took more than 25 ms
//   pld-n5-chunk-times engine  OUT.jsonl LAPS hardware|cpu PRICES.json SCENE...   the dearest chunks of the pass as the engine cuts it at those
//                                                                                 prices, awake, and again each a second after anything else
// SCENE: chunk_timer.h, scenes_of. A line for each thing timed, which chunk_times.py and chunk_fit.py read.
#include <cmath>
#include <iostream>
#include <numeric>
#include <set>
#include <sstream>

#include "chunk_timer.h"

using namespace palladion;
using namespace palladion::render::coverage2d;
using namespace palladion::render::coverage2d::probe;
namespace {
constexpr L kMostNs = 25'000'000;  // no heavier made tile after one that took this long
constexpr uint32_t kWarm = 3;      // laps that aren't read
constexpr L kCeilingNs = 150'000'000;  // the hard ceiling on a dispatch by its price, as decided for the pull request with the prices

// {"fixed": NS, "units": NS, "edged_tiles": NS, ...}, a flat object of numbers.
std::pair<graph::Cost, graph::Cost::Fs> read_prices(const std::string& path, graph::Cost cost) {
  std::ifstream in(path);
  std::stringstream all;
  all << in.rdbuf();
  const std::string s = all.str();
  const auto of = [&](const std::string& name) {
    const auto at = s.find("\"" + name + "\"");
    if (at == std::string::npos) throw std::runtime_error(path + " has no price of " + name);
    const double ns = std::stod(s.substr(s.find(':', at) + 1));
    if (!(ns > 0) || ns > 1e9) throw std::runtime_error(path + ": a price of " + std::to_string(ns) + " ns for " + name);
    return graph::Cost::Fs::fs(uint64_t(std::ceil(ns * 1e6)));
  };
  cost.fixed = of("fixed"), cost.unit = of("units");
  for (auto& n : cost.counts) n.price = of(n.name);
  return {cost, of("ids")};
}

struct Out {
  std::ofstream to;
  std::string adapter;
  void line(const std::string& head, const std::string& rest) {
    to << "{" << head << "," << rest << ",\"adapter\":" << in_json(adapter) << "}\n" << std::flush;
    if (!to) throw std::runtime_error("the results were not all written");
  }
};
std::string timed(const Laps& l, How how) {
  return "\"how\":\"" + std::string(name_of(how)) + "\",\"ns\":" + list(l.work) + ",\"empty_ns\":" + list(l.empty) + ",\"handover_ns\":" + list(l.handover);
}

int run(int argc, char** argv) {
  if (argc < 7) throw std::invalid_argument("usage: pld-n5-chunk-times counts|first|chunks|deep|engine OUT.jsonl LAPS hardware|cpu PRICES|- SCENE...");
  const std::string mode = argv[1], where = argv[4], prices = argv[5];
  if (where != "hardware" && where != "cpu") throw std::invalid_argument("hardware or cpu");
  if ((mode == "engine") == (prices == "-")) throw std::invalid_argument("prices go with engine, and only there");
  const uint32_t laps = uint32_t(std::stoul(argv[3]));
  Machine m(where == "cpu");
  if (m.cpu) m.pause = std::chrono::milliseconds(20);
  const uint32_t warm = m.cpu ? 0 : kWarm;
  Out out{std::ofstream(argv[2], std::ios::app), m.device->facts().adapter};
  const auto [cost, ids] = mode == "engine" ? read_prices(prices, m.mac()) : std::pair{m.mac(), m.row().ids};
  m.price(cost, ids);
  const graph::Cost row = m.mac();
  {
    std::ostringstream o;
    o << "\"mode\":\"" << mode << "\",\"kind\":\"prices\",\"prices\":{\"fixed\":" << double(row.fixed.value()) / 1e6 << ",\"units\":" << double(row.unit.value()) / 1e6 << ",\"ids\":" << double(ids.value()) / 1e6;
    for (const auto& n : row.counts) o << ",\"" << n.name << "\":" << double(n.price.value()) / 1e6;
    out.line(o.str() + "}", "\"laps\":" + std::to_string(laps));
  }
  bool judged = false;
  L slowest = 0;
  for (int a = 6; a < argc; ++a)
    for (const Scene& s : scenes_of(argv[a], m.cpu)) {
      const std::string head = "\"mode\":\"" + mode + "\",\"scene\":" + in_json(s.name) + ",\"w\":" + std::to_string(s.size.width) + ",\"h\":" + std::to_string(s.size.height);
      if (mode == "deep" && slowest > kMostNs) {
        out.line(head, "\"kind\":\"skipped\",\"why\":\"a lighter one took " + std::to_string(slowest) + " ns\"");
        continue;
      }
      Drawn d(m, s);
      const L all = d.axis.units;
      if (mode == "counts") {
        out.line(head, "\"kind\":\"counts\",\"holds\":" + d.holds(0, all));
        continue;
      }
      if (!judged) {  // whether the device is steady, as graph-check's calibration asks it
        const auto in = d.must(d.make(d.chunk({d.tiles, all}, d.tiles)));
        const Laps l = d.laps(in, m.kept(), uint32_t(check::kPreflightExecutions), warm);
        std::vector<check::AwakeSample> samples;
        for (size_t k = 0; k < l.work.size(); ++k) samples.push_back({l.handover[k], l.empty[k], l.work[k]});
        const auto p = check::judge_preflight(samples);
        out.line(head, "\"kind\":\"preflight\",\"verdict\":" + in_json(p.verdict) + ",\"within\":" + std::to_string(p.within) + ",\"floor_ns\":" + std::to_string(p.floor_ns) + "," + timed(l, m.kept()));
        judged = true;
      }
      const auto whole = [&](std::vector<L> ends) {
        auto p = d.chunk(std::move(ends), all);
        p->timed = [](const graph::PassTemplate& t, const graph::PassSite&) { return t.name == kComposePass; };
        return p;
      };
      if (mode == "engine") {
        // The bound for cutting as it is, and the ceiling that is to be.
        auto p = std::make_shared<graph::probe::Probe>();
        p->pass = kComposePass, p->limits = {graph::kAppleTileDispatchNs * 1000, kCeilingNs * 1000};
        const auto cut_in = d.make(p);
        if (!cut_in.instance) {
          out.line(head, "\"kind\":\"refused\",\"holds\":" + d.holds(0, all) + ",\"text\":" + in_json(cut_in.error.substr(0, 600)));
          continue;
        }
        const graph::PassCut cut = compose_cut(*cut_in.instance);
        std::vector<L> ends;
        std::vector<std::pair<L, uint32_t>> dear;
        for (uint32_t k = 0; k < cut.chunks(); ++k) {
          const graph::Chunk c = cut.chunk(k);
          ends.push_back(c.end), dear.push_back({cut.single(c.end - c.begin, cut.ends.empty() ? std::nullopt : std::optional(k)), k});
        }
        std::ranges::sort(dear, std::greater{});
        for (size_t k = 0; k < std::min<size_t>(dear.size(), 4); ++k) {
          const graph::Chunk c = cut.chunk(dear[k].second);
          const auto in = d.must(d.make(d.chunk(ends, c.end)));
          for (const How how : {m.kept(), How::Idle}) {
            if (how == How::Idle && k >= 2) continue;
            out.line(head, "\"kind\":\"engine\",\"chunk\":" + std::to_string(c.index) + ",\"chunks\":" + std::to_string(cut.chunks()) + ",\"price_ns\":" + std::to_string(dear[k].first / 1000) + "," +
                               timed(d.laps(in, how, laps, how == How::Idle ? 1 : warm), how) + ",\"holds\":" + d.holds(c.begin, c.end));
          }
        }
        continue;
      }
      if (mode == "first" || mode == "deep") {
        const Laps l = d.laps(d.must(d.make(whole({all}), true)), m.kept(), laps, warm);
        slowest = std::max(slowest, median(l.work));
        out.line(head, "\"kind\":\"chunk\",\"what\":\"all\"," + timed(l, m.kept()) + ",\"holds\":" + d.holds(0, all));
        continue;
      }
      // What the units before one weigh, by the row's rates without the depths, to find the heaviest runs.
      std::vector<double> before(all + 1);
      for (L u = 0; u < all; ++u) {
        double w = double(row.unit.value());
        for (const auto& n : row.counts)
          if (n.name != kEdgedDepth && n.name != kComplexDepth) w += double(n.price.value()) * double(d.axis.of.at(n.name)[u]);
        before[u + 1] = before[u] + w;
      }
      struct Part {
        std::string what;
        L begin, end;
      };
      std::vector<Part> parts;
      std::set<std::pair<L, L>> had;
      const auto add = [&](std::string what, L begin, L end) {
        if (begin < end && had.insert({begin, end}).second) parts.push_back({std::move(what), begin, end});
      };
      add("records/8", 0, d.tiles / 8), add("records", 0, d.tiles), add("all", 0, all);
      for (const auto& [name, x, z] : {std::tuple{"edged", d.tiles, d.tiles + d.edged}, std::tuple{"complex", d.tiles + d.edged, all}}) {
        add(name, x, z);
        for (L length = 1; length < z - x; length *= 8) {
          L begin = x, end = x;
          for (L at = x / length * length; at < z; at += length) {
            const L from = std::max(at, x), to = std::min(at + length, z);
            if (before[to] - before[from] > before[end] - before[begin]) begin = from, end = to;
          }
          add(std::string(name) + " " + std::to_string(length), begin, end);
        }
      }
      std::ranges::stable_sort(parts, {}, [&](const Part& p) { return before[p.end] - before[p.begin]; });
      for (const Part& p : parts) {
        const std::set<L> ends{p.begin, p.end, all};
        std::vector<L> at(ends.begin(), ends.end());
        if (!at.front()) at.erase(at.begin());
        const Laps l = d.laps(d.must(d.make(d.chunk(at, p.end))), m.kept(), laps, warm);
        out.line(head, "\"kind\":\"chunk\",\"what\":" + in_json(p.what) + "," + timed(l, m.kept()) + ",\"holds\":" + d.holds(p.begin, p.end));
      }
      for (const L length : {64, 512, 4096}) {
        if (length >= all || all / length > 1024) continue;
        std::vector<L> ends;
        for (L at = length; at < all; at += length) ends.push_back(at);
        ends.push_back(all);
        const size_t n = ends.size();
        const Laps l = d.laps(d.must(d.make(whole(std::move(ends)), true)), m.kept(), laps, warm);
        out.line(head, "\"kind\":\"pass\",\"chunks\":" + std::to_string(n) + "," + timed(l, m.kept()) + ",\"holds\":" + d.holds(0, all));
      }
      std::cout << mode << " " << s.name << " at " << s.size.height << ": done" << std::endl;
    }
  return 0;
}
}  // namespace

int main(int argc, char** argv) try { return run(argc, argv); } catch (const std::exception& e) {
  std::cerr << "chunk-times: " << e.what() << '\n';
  return 1;
}
