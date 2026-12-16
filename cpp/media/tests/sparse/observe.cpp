// Standalone check of the research observer on real, complete strip programs.
#include "worker/study.h"
#include "observe.h"
#include <iostream>

int main(int argc,char** argv) try {
  using namespace palladion::direct_rows;
  if (argc!=3) return 2;
  Input sceneInput(argv[1]);
  auto get=sceneInput.resource();
  ThreadPool pool(1);
  StripBuilder builder(pool);
  auto first=std::stoul(argv[2]);
  for (unsigned i=first;i<first+3;++i) {
    auto frame=sceneInput.describe(i);
    auto bytes=palladion::scene::to_snapshot(*frame);
    const auto& snapshot=*flatbuffers::GetRoot<palladion::schema::FrameSnapshot>(bytes.data());
    OverlayLists full;
    overlay_lists(snapshot,1920,1080,get,kFlattenTolerance,full);
    auto s=fresh(builder,full.steps.at(0));
    Overlay y5;
    resolve(s,pool,y5);
    auto r=pq_shot::observe(s,y5.rgba.data(),true);
    require(r.merges==y5.overflows && r.checked==r.complex_pixels,"overflow count or coverage");
    std::cout << i << ' ' << palladion::ir::frame_key(snapshot).hex() << ' ' << r << '\n';
  }
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
