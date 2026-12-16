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

  std::cout << "pos,old,new,slots,grid,visible,prepared,segments,dense,gathered,cells\n";
  for (unsigned base=0; base<count; base+=6) {
    unsigned length=std::min(6u,count-base);
    std::array<FramePtr,6> frames;
    std::array<std::optional<Revision>,6> batch;
    std::array<Charges,6> cost{};
    std::array<bool,100> used{};
    auto tile=[](unsigned t){ return t/810*10+t%30/3; };
    for (unsigned k=0; k<length; ++k) {
      unsigned i=base+k;
      auto& f=frames[k];
      f=edit.describe(i);
      if (f->digest == keys[i]) continue;
      auto& p=batch[k];
      p=book.witness(i,Consumer(*f),get,&keys[i],f->digest,16384,cost[k],false,true,true);
      require(bool(p),cost[k].reason);
      for (auto t:p->dirty) used.at(tile(t))=true;
    }
    std::vector<unsigned> cells;
    for (unsigned t=0;t<8100;++t) if (used[tile(t)]) cells.push_back(t);
    unsigned slots=std::count(used.begin(),used.end(),true);
    require(cells.size()==81u*slots && cells.size()*4<=16384, "strip capacity");
    for (unsigned k=0; k<length; ++k) {
      unsigned i=base+k;
      auto& f=frames[k];
      auto& p=batch[k];
      size_t prepared=0,segments=0,dense=0;
      Consumer consumer(*f);
      if (slots) {
        // Even unchanged positions in a selected part need a complete
        // history. Gather current content, never substitute an old pixel.
        if (!p) {
          p=book.witness(i,consumer,get,&keys[i],f->digest,16384,cost[k],false,true,true);
          require(bool(p),cost[k].reason);
        }
        book.widen(consumer,get,*p,used,cost[k]);
        prepared=p->selected.draws.size();
      }
      const auto& snap=snapshot(f); // independent verification only
      if (slots) {
        Rows rows;
        auto patch=assembler.assemble(p->selected,cells,rows);
        segments=patch.stats.segments;
        OverlayLists full;
        overlay_lists(snap,1920,1080,get,kFlattenTolerance,full);
        auto control=fresh(builder,full.steps.at(0));
        dense=control.stats.segments;
        require(rows.grid==cells.size() && patch.same_content(compact(control,cells)),
                "widened strip differs from complete expansion at "+std::to_string(i));
      }
      std::cout << i << ',' << original[i].hex() << ',' << ir::frame_key(snap).hex() << ','
                << slots << ',' << cells.size() << ',' << consumer.size() << ',' << prepared << ','
                << segments << ',' << dense << ',' << cost[k].gathered << ',';
      if (f->digest!=keys[i]) for (auto t:p->dirty) std::cout << t << ' ';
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
