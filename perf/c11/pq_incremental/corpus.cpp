// Private offline paired replay. Not a production caller or a timing row.
#include <ctime>
#include <iostream>
#include <memory>
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/render/tier0/overlay.h"
#include "controls.h"
#include "support_check.h"

namespace palladion::pq {
constexpr size_t max_recipe = 64 << 20;  // host variable payload per pinned base
constexpr unsigned max_strip = 16384;
bool timed = false;
long long now() {
  if (!timed) return 0;
  timespec t{};
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t)) throw std::runtime_error("clock");
  return t.tv_sec*1000000000LL + t.tv_nsec;
}
struct Scene {
  ir::Diagnostics diag;
  std::vector<uint8_t> bytes;
  std::optional<ir::Container> file;
  std::optional<eval::SceneEvaluator> scene;
  explicit Scene(const char* path) {
    std::string err;
    auto data = ir::read_file(path, err);
    require(bool(data), err);
    bytes = std::move(*data);
    file.emplace(ir::parse_container(bytes, ir::Verify::Full, diag).value());
    scene.emplace(eval::SceneEvaluator::create(*file, diag).value());
  }
};

using Input = Expanded;

template<class T> size_t cap(const std::vector<T>& v) { return v.capacity()*sizeof(T); }
size_t memory(const Input& in) {
  size_t n = cap(in.frame.list.draws) + cap(in.lists.steps) + cap(in.source) + cap(in.borrow);
  for (auto& p : in.lists.paths) n += sizeof(p)+cap(p.points())+cap(p.verbs());
  return n;
}
size_t memory(const StripBuffer& b) {
  return cap(b.tiles)+cap(b.commands)+cap(b.data)+cap(b.paints)+cap(b.simple)+cap(b.complex)+cap(b.positions);
}
struct Work {
  size_t segments{}, grid{}, tiles{}, occupied{}, commands{}, wire{}, complex{};
  void count(const StripBuffer& b, const StripBuffer* built) {
    if (built) {
      segments = built->stats.segments;
      grid = built->tiles.size()/4;
    }
    tiles = b.tiles.size()/4;
    complex = b.complex.size();
    commands = b.commands.size()/2;
    for (size_t i = 1; i < b.tiles.size(); i += 4) occupied += b.tiles[i] != 0;
    wire = 4*(5*tiles + 2*commands + b.data.size()) + 48*b.paints.size();
  }
  void print() const {
    std::cout << ',' << segments << ',' << grid << ',' << tiles << ',' << occupied << ','
              << commands << ',' << wire << ',' << complex;
  }
};

struct Study {
  ThreadPool pool{1};
  StripBuilder builder{pool}, reference{pool};
  LocalRows direct{pool};
  StripBuffer base, patch, oracle, prior;
  std::optional<Rank> rank;
  std::unique_ptr<Input> pinned;
  size_t recipe{}, retained{};
  std::string last;
  int age{};
  uint64_t debt{};
  unsigned refusals{}, cooldown{};
  int height;
  bool pixels;
  Study(int h, bool check) : height(h), pixels(check) {}

  void reset() {
    last.clear();
    pinned.reset();
    base = {};
    patch = {};
    rank.reset();
    age = 0;
    recipe = retained = 0;
    refusals = cooldown = 0;
    debt = 0;
  }

  void step(Scene& src, int pos, const char* arm) {
    auto t = now();
    auto bytes = src.scene->snapshot(pos, 1, src.diag).value();
    const auto& s = *flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
    auto key = ir::frame_key(s).hex();
    bool hold = last == key;
    auto e = now();
    auto current = std::make_unique<Input>();
    auto& observed = *current;
    PathResource get = [&](const schema::Hash256& hash) {
      ir::Hash h;
      for (int j = 0; j < 32; ++j) h.bytes[j] = hash.bytes()->Get(j);
      return src.scene->resource(h).value();
    };
    current->make(std::move(bytes),get,height,hold || cooldown ? nullptr : pinned.get());
    auto a = now();
    auto& list = current->frame.list;
    auto draws = list.draws.size();
    auto input = memory(*current);
    Work candidate, dense;
    Change change;
    Rows rows;
    std::string route;
    long long proof = 0, build = 0;
    size_t cleared = 0, local_temp = 0;
    int from = age;
    bool valid = true;
    if (hold) {
      route = "hold";
    } else {
      auto start = now();
      rank.reset();
      patch = {};
      std::optional<Plan> plan;
      if (cooldown) {
        --cooldown;
        change.reason = "cooldown";
      } else if (pinned) {
        plan = decide(pinned->frame, base, current->frame, max_strip, false, &change);
        // Repeated expensive extent misses: stop probing temporarily.
        // Only declines work; no admission or output depends on this history.
        bool costly_miss = !plan && !std::strcmp(change.reason, "extent") &&
                           change.outline >= 2*(base.tiles.size()/kTileWords);
        refusals = costly_miss ? refusals+1 : 0;
        if (refusals == 2) {
          cooldown = 16;
          refusals = 0;
        }
      }
      // Only prior actual geometry work can bring a refresh forward.
      // Never inspect a fresh build or a rendered sample for this decision.
      if (plan && plan->route == Route::Local && debt >= 8*std::max<uint64_t>(1, base.stats.segments)) {
        plan.reset();
        change.reason = "debt";
      }
      auto decision = now();
      proof = decision-start;
      if (!plan) {
        route = last.empty() ? "cold" : pinned ? "rebase" : "uncached";
        current->detach();  // no pointer into the previous base survives a rebase
        pinned.reset();
        builder.build(list, {}, base);
        pinned = std::move(current);
        recipe = memory(base)+memory(*pinned);
        valid = recipe <= max_recipe;
        retained = 0;
        age = 0;
        debt = 0;
        build = now()-decision;
        candidate.count(base, &base);
      } else {
        if (plan->route == Route::Same) {
          route = "same";
        } else {
          rank.emplace(base.tiles.size()/4, plan->dirty);
          if (plan->route == Route::Local) {
            route = "local";
            patch = direct.assemble(*plan, rows);
            debt += patch.stats.segments;
          } else {
            route = "repaint";
            patch = override_tiles(builder, *plan, base, list);
          }
        }
        retained = memory(patch) + (rank ? cap(rank->blocks) : 0);
        local_temp = rows.temp+cap(plan->columns)+cap(plan->selected.draws)+cap(plan->dirty);
        build = now()-decision;
        if (rank) {
          candidate.count(patch, &patch);
          candidate.wire += 8*rank->blocks.size();
          for (size_t k = 0; k < plan->dirty.size(); ++k)
            cleared += !patch.tiles[4*k+1] && base.tiles[4*plan->dirty[k]+1] != 0;
        }
      }
    }

    // Dense reference: reuse its output vectors, charge one build per
    // non-hold. On a hold only, preserve the previous oracle to test the key.
    if (hold) std::swap(prior, oracle);
    OverlayLists stock;
    auto prep = now();
    overlay_lists(observed.snapshot(),height*16/9,height,get,kFlattenTolerance,stock);
    auto d = now();
    reference.build(stock.steps.at(0), {}, oracle);
    auto end = now();
    compare_expansion(list,stock.steps.front());
    dense.count(oracle, &oracle);
    if (hold) {
      verify(oracle, prior, {}, nullptr, false, pool, pixels);
    } else if (rank || route == "same") {
      verify(oracle, base, patch, rank ? &*rank : nullptr, true, pool, pixels);
    } else {
      require(oracle.same_content(base), "different fresh builds");
    }

    std::cout << arm << ',' << pos << ',' << key << ',' << route << ',' << from << ',' << draws
              << ',' << e-t << ',' << a-e << ',' << proof << ',' << build << ',' << end-d
              << ',' << input << ',' << recipe << ',' << retained << ',' << local_temp << ',' << cleared;
    dense.print();
    candidate.print();
    std::cout << ',' << change.reason << ',' << change.old_dirty << ',' << change.new_dirty
              << ',' << change.geom << ',' << change.probes << ',' << change.outline
              << ',' << rows.strips << ',' << rows.sweeps << ',' << rows.total_sweeps
              << ',' << rows.emitted << ',' << direct.workspace()
              << ',' << observed.reused << ',' << observed.stroke_count << ',' << observed.strokes_reused
              << ',' << observed.copied << ',' << observed.gathered_bytes << ',' << observed.comparisons
              << ',' << observed.source.size() << ',' << d-prep;
    std::cout << '\n';
    if (!valid) {
      pinned.reset();
      base = {};
      recipe = 0;
    }
    last = key;
    ++age;
  }
};
}  // namespace palladion::pq

#include "support_run.h"

int main(int argc, char** argv) try {
  using namespace palladion::pq;
  if (argc == 2 && !std::strcmp(argv[1], "--controls")) {
    controls();
    precheck();
    support_check();
    return 0;
  }
  require(argc == 6 || argc == 7, "pq-corpus 1080|2160 commands|pixels START COUNT PACKAGE [REVISION]");
  int h = std::stoi(argv[1]), first = std::stoi(argv[3]), n = std::stoi(argv[4]);
  std::string mode = argv[2];
  require((h == 1080 || h == 2160) && (mode == "commands" || mode == "pixels"), "extent/mode");
  timed = std::getenv("PALLADION_MEASURE_LOCK_FILE") != nullptr;
  Scene original(argv[5]);
  std::unique_ptr<Scene> edit;
  if (argc == 7) edit = std::make_unique<Scene>(argv[6]);
  if (!n) n = original.scene->duration()-first;
  require(first >= 0 && n > 0 && first+int64_t(n) <= original.scene->duration() &&
          (!edit || first+int64_t(n) <= edit->scene->duration()), "range");
  if (const char* budget = std::getenv("PQ_SUPPORT_BYTES")) {
    require(bool(edit), "support needs a revision");
    support_run(original,*edit,h,first,n,std::stoull(budget),mode == "pixels");
    return 0;
  }
  Study trial(h, mode == "pixels");
  std::cout << "arm,pos,key,route,age,draws,eval_ns,expand_ns,proof_ns,plan_ns,dense_ns,input,recipe,retained,temp,clear"
               ",dseg,dgrid,dtiles,docc,dcmd,dwire,dcomplex,seg,grid,tiles,occ,cmd,wire,complex,reason,old_dirty,new_dirty,geom,probes,outline,strips,sweeps,total_sweeps,emitted,workspace,reused,strokes,strokes_reused,copied,gathered,checks,snapshot,dense_expand_ns\n";
  for (int i = first; i < first+n; ++i) try {
    if (edit) trial.reset();
    trial.step(original, i, edit ? "seed" : "sequence");
    if (edit) trial.step(*edit, i, "edit");
  } catch (const std::exception& ex) {
    std::cerr << "position " << i << ": ";
    throw;
  }
} catch (const std::exception& ex) {
  std::cerr << ex.what() << '\n';
  return 1;
}
