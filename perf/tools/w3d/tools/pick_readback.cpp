// Isolate the readback of one finished output, no daemon, scene evaluation or rendering in the clock.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <vector>
#include "closedform_render.h"
#include "palladion/perf/w3d.h"

namespace fr=palladion::render::frame;
namespace rh=palladion::rhi;
namespace w3d=palladion::perf::w3d;
using Clock=std::chrono::steady_clock;
int main() {
  rh::DeviceOptions options;
  options.validation=false;
#ifdef __APPLE__
  auto d=rh::createDevice(rh::Backend::Metal,options);
  auto variant="tile";
#else
  auto d=rh::createDevice(rh::Backend::Vulkan,options);
  auto variant="abuf_px_cs";
#endif
  if(!d||d->caps().validation) return 2;
  w3d::Options wo;
  wo.steps=1;
  w3d::Workload w(wo);
  fr::FrameOptions opts;
  opts.slots=1;
  auto snap=w.snapshot(37);
  fr::FrameInput in;
  in.snapshot=snap;
  in.resources=[&](const palladion::ir::Hash& h)->std::span<const uint8_t>{return w.resources().at(h);};
  in.entity=true;
  for(unsigned width:{1920u,3840u}) {
    fr::FrameRenderer r(*d,fr::testing::resolve(w.preset(width,width*9/16),d->caps(),variant),opts);
    auto out=r.render(in);
    const auto reference=r.read(out);
    std::map<unsigned,std::vector<double>> samples;
    std::vector<unsigned> counts{0,1,8,9,64,65,256,257,4096};
    for(int j=-2;j<16;j++) {
      std::rotate(counts.begin(),counts.begin()+1,counts.end());
      for(auto n:counts) {
        std::vector<uint64_t> offsets;
        for(unsigned i=0;i<n;i++) offsets.push_back((i*739391ull+uint64_t(j+2)*30013)%reference.entity.size());
        const auto t0=Clock::now();
        if(n==0) {
          auto v=r.read(out);
          const auto t1=Clock::now();
          if(v.entity!=reference.entity || v.rgba8!=reference.rgba8) return 3;
          if(j>=0) samples[n].push_back(std::chrono::duration<double,std::milli>(t1-t0).count());
        } else {
          auto ids=r.read_entities(out,offsets);
          const auto t1=Clock::now();
          if(ids.size()!=n) return 4;
          for(unsigned k=0;k<n;k++) if(ids[k]!=reference.entity[offsets[k]]) return 5;
          if(j>=0) samples[n].push_back(std::chrono::duration<double,std::milli>(t1-t0).count());
        }
      }
    }
    if(d->errorCount()) return 6;
    for(auto& [n,x]:samples) {
      std::sort(x.begin(),x.end());
      printf("RESULT %s %u %s=%u n=%zu ms %.4f (%.4f..%.4f)\n",variant,width,n?"points":"full",n,x.size(),0.5*(x[7]+x[8]),x.front(),x.back());
    }
  }
}
