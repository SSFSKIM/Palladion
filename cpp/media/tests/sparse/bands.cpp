// Private CPU replay of the actual six-position producer. No GPU or encoder.
#include "worker/consumer.h"
#include "palladion/scene/frame_program.h"
#include <iostream>

namespace palladion::direct_rows {
namespace {
using FramePtr = std::shared_ptr<const scene::FrameDescription>;
struct Input {
  ir::Diagnostics diag;
  std::shared_ptr<const scene::OpenedScene> scene;
  std::unique_ptr<scene::Worker> worker;

  explicit Input(const char* path) {
    scene = scene::OpenedScene::open_file(path, diag);
    require(bool(scene), "failed to open");
    worker = std::make_unique<scene::Worker>(scene);
  }
  FramePtr describe(unsigned i) {
    auto f = worker->describe(i, 1, diag);
    require(bool(f), "describe");
    return f;
  }
  PathResource resource() const {
    return [this](const schema::Hash256& hash) {
      ir::Hash h;
      for (int k=0; k<32; ++k) h.bytes[k]=hash.bytes()->Get(k);
      return scene->evaluator().resource(h).value();
    };
  }
};

void scan(const char* before, const char* after) {
  auto source = std::make_unique<Input>(before);
  unsigned count = source->scene->duration();
  ConsumerBook book(1920,1080,count,4u<<20,16,true);
  std::vector<ir::Hash> keys(count), original(count);
  std::vector<uint8_t> storage;
  auto snapshot = [&](const FramePtr& f) -> const schema::FrameSnapshot& {
    storage = scene::to_snapshot(*f);
    return *flatbuffers::GetRoot<schema::FrameSnapshot>(storage.data());
  };
  for (unsigned i=0; i<count; ++i) {
    auto f = source->describe(i);
    keys[i] = f->digest;
    const auto& snap = snapshot(f);
    original[i] = ir::frame_key(snap);
    Charges cost;
    if (i && keys[i-1] == keys[i]) {
      require(book.hold(i, keys[i], cost), "missing hold");
    } else {
      OverlayLists full;
      overlay_lists(snap,1920,1080,source->resource(),kFlattenTolerance,full);
      require(book.add(i, Consumer(*f), keys[i], full.steps.at(0), cost), "book overflow");
    }
  }
  source.reset();
  Input edit(after);
  require(edit.scene->duration() == count, "duration mismatch");
  ThreadPool pool(1);
  StripBuilder builder(pool);
  LocalRows assembler(pool);
  auto get = edit.resource();

  std::cout << "pos,old,new,slots,grid,visible,prepared,segments,dense,gathered,cells";
  for (unsigned grid : {100,225,450})
    for (auto label : {"slots","wide","prepared","segments","strips","sweeps","emitted","gathered"})
      std::cout << ',' << label << grid;
  std::cout << '\n';
  for (unsigned base=0; base<count; base+=6) {
    unsigned length=std::min(6u,count-base);
    std::array<FramePtr,6> frames;
    std::array<std::optional<Revision>,6> batch;
    std::array<Charges,6> cost{};
    std::array grids{HistoryGrid(100),HistoryGrid(225),HistoryGrid(450)};
    for (unsigned k=0; k<length; ++k) {
      unsigned i=base+k;
      auto& f=frames[k];
      f=edit.describe(i);
      if (f->digest == keys[i]) continue;
      auto& p=batch[k];
      p=book.witness(i,Consumer(*f),get,&keys[i],f->digest,16384,cost[k],false,true,true);
      require(bool(p),cost[k].reason);
      for (auto t:p->dirty) for (auto& grid:grids) grid.mark(t);
    }
    std::array<HistoryGrid::Order,3> orders;
    for (unsigned g=0;g<grids.size();++g) {
      const auto& grid=grids[g];
      auto& o=orders[g];
      o=grid.order();
      require(o.screen.size()*4<=16384 && o.screen.size()==o.source.size(), "strip capacity");
      // Invert by absolute screen coordinates. A bijection alone would
      // not catch swapping two slices or transposing cells within one.
      const unsigned nx=std::array{10,15,30}[g], w=30/nx, h=270/(grid.size()/nx);
      size_t rank=0;
      for (auto id:o.ids)
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
          require(o.screen.at(o.source.at(rank++)) == (id/nx*h+y)*30 + id%nx*w+x,
                  "slice permutation");
      require(rank==o.screen.size() &&
              std::adjacent_find(o.screen.begin(),o.screen.end(),std::greater_equal<>())==o.screen.end(),
              "screen order");
    }
    const auto slots=orders.front().ids.size();
    for (unsigned k=0; k<length; ++k) {
      unsigned i=base+k;
      auto& f=frames[k];
      auto& p=batch[k];
      Consumer consumer(*f);
      if (slots && !p) {
        // Even unchanged positions in a selected part need a complete history.
        p=book.witness(i,consumer,get,&keys[i],f->digest,16384,cost[k],false,true,true);
        require(bool(p),cost[k].reason);
      }
      const auto& snap=snapshot(f); // independent verification only
      StripBuffer control;
      if (slots) {
        OverlayLists full;
        overlay_lists(snap,1920,1080,get,kFlattenTolerance,full);
        control=fresh(builder,full.steps.at(0));
      }
      std::array<std::array<uint64_t,8>,3> counts{};
      for (unsigned g=0;slots && g<grids.size();++g) {
        const auto& o=orders[g];
        auto bill=cost[k];
        // Reuse immutable changed geometry, not the last arm's selection.
        p->selected.draws.clear();
        p->still={};
        book.widen(consumer,get,*p,grids[g],bill);
        Rows rows;
        auto patch=assembler.assemble(p->selected,o.screen,rows);
        require(rows.grid==o.screen.size() && patch.same_content(compact(control,o.screen)),
                "widened strip differs from complete expansion at "+std::to_string(i)+
                " grid="+std::to_string(grids[g].size()));
        counts[g]={o.ids.size(),rows.grid,p->selected.draws.size(),patch.stats.segments,
                   rows.strips,rows.sweeps,rows.emitted,bill.gathered};
      }
      const auto& baseCounts=counts[0];
      std::cout << i << ',' << original[i].hex() << ',' << ir::frame_key(snap).hex() << ','
                << slots << ',' << baseCounts[1] << ',' << consumer.size() << ',' << baseCounts[2] << ','
                << baseCounts[3] << ',' << (slots?control.stats.segments:0) << ',' << baseCounts[7] << ',';
      if (f->digest!=keys[i]) for (auto t:p->dirty) std::cout << t << ' ';
      for (auto arm:counts) for (auto n:arm) std::cout << ',' << n;
      std::cout << '\n';
      p.reset();
      f.reset();
    }
  }
}
}
}

int main(int argc,char** argv) try {
  if (argc!=3) return 2;
  palladion::direct_rows::scan(argv[1],argv[2]);
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
