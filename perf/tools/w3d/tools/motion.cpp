// Isolated experiment, not a public rendering path. No frame cache; single slot, fixed device and resources.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "closedform_render.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/frame/frame.h"
#include "palladion/ir/schema.h"

namespace fr = palladion::render::frame;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace w3d = palladion::perf::w3d;
namespace S = palladion::schema;
using Clock = std::chrono::steady_clock;
void require(bool b, const char *m) { if (!b) throw std::runtime_error(m); }
double median(std::vector<double> x) {
  std::sort(x.begin(),x.end());
  return (x[(x.size()-1)/2]+x[x.size()/2])*0.5;
}
struct Arm {const char *name; bool cache, fold, sparse, damage=false, step_tasks=false, direct=false;};
struct Stats {std::vector<double> wall, gpu, read; uint64_t capacity=0; int repeats=0;};
int main(int argc,char**argv) try {
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  bool ids=argc>1 && std::string(argv[1])=="ids";
  bool direct=argc>1 && std::string(argv[1])=="direct";
  bool validate = argc==((ids||direct)?2:1);
  rhi::DeviceOptions opt;
  opt.validation=validate;
#ifdef __APPLE__
  auto dev=rhi::createDevice(rhi::Backend::Metal,opt);
  auto variant="tile";
#else
  auto dev=rhi::createDevice(rhi::Backend::Vulkan,opt);
  auto variant="abuf_px_cs";
#endif
  require(dev && dev->caps().validation==validate,"device/validation");
  for(bool freeze:{true,false}) {
    w3d::Options wo;
    if((ids && !freeze)||(direct && freeze)) continue;
    wo.freeze=freeze;
    wo.renumber=ids;
    w3d::Workload w(wo);
    auto sm=w.summary();
    printf("case=%s variant=%s validation=%d translucent_draws=%u triangles=%llu\n",freeze?"static":"moving",variant,validate,sm.translucent_draws,(unsigned long long)sm.triangles_translucent);
    std::vector<Arm> arms{{"production",false,false,false}};
    if(direct) {
      arms.push_back({"tiles+tasks",false,false,true,false,true});
      arms.push_back({"direct",false,false,true,false,true,true});
    } else if(ids) {
      arms.push_back({"fresh+fold",false,true,false});
      arms.push_back({"fresh+fold+tiles",false,true,true});
      arms.push_back({"fresh+fold+tiles+tasks",false,true,true,false,true});
    } else if(freeze) {
      arms.push_back({"retain",true,false,false});
      arms.push_back({"retain+fold",true,true,false});
      arms.push_back({"retain+fold+tiles",true,true,true});
      arms.push_back({"retain+fold+tiles+damage",true,true,true,true});
      arms.push_back({"retain+fold+tiles+tasks",true,true,true,false,true});
      arms.push_back({"retain+fold+tiles+damage+tasks",true,true,true,true,true});
    } else {
      arms.push_back({"tiles",false,false,true});
      arms.push_back({"tiles+tasks",false,false,true,false,true});
    }
    for(unsigned W:validate?std::vector<unsigned>{640}:std::vector<unsigned>{1920,3840}) {
      auto preset=fr::testing::resolve(w.preset(W,W*9/16),dev->caps(),variant);
      std::vector<fr::CpuFrame> refs;
      std::map<std::string,Stats> results;
      int count=validate?3:8;
      std::vector<std::vector<uint8_t>> frames;
      for(int i=0;i<count;i++) frames.push_back(w.snapshot(34+i));
      auto view=[](auto& bytes){
        auto s=flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data());
        return std::pair(ir::canonical_hash(*s->view()),ir::canonical_hash(*s->tier1()));
      };
      for(int i=1;i<count;i++) require((view(frames[i])==view(frames[0]))==freeze,"view identity");
      // Untimed independent production reference: all timed CPU outputs have the same lifetime.
      {
        fr::FrameOptions fo;
        fo.slots=1;
        fr::FrameRenderer oracle(*dev,preset,fo);
        fr::FrameInput in;
        in.entity=true;
        in.resources=[&](const ir::Hash& h)->std::span<const uint8_t>{return w.resources().at(h);};
        for(auto& f:frames) {
          in.snapshot=f;
          refs.push_back(oracle.read(oracle.render(in)));
          if(ids) {
            uint32_t stamp=1000*(33+refs.size());
            const auto& plane=refs.back().entity;
            auto count3d=std::count_if(plane.begin(),plane.end(),[&](uint32_t e){return stamp<e && e<stamp+1000;});
            require(count3d>0 && std::none_of(plane.begin(),plane.end(),[&](uint32_t e){return e>=1000 && (e<=stamp || e>=stamp+1000);}),"missing or stale 3D IDs");
            if(refs.size()==1) {
              w3d::Options original=wo;
              original.renumber=false;
              w3d::Workload fixed(original);
              auto old=fixed.snapshot(34);
              require(view(old)==view(f),"ID edit changed colour hash");
              in.snapshot=old;
              auto prior=oracle.read(oracle.render(in));
              require(prior.rgba8==refs.back().rgba8 && prior.entity!=plane,"ID-only edit control");
              printf("ID-only control: colour unchanged; %zu visible 3D IDs renumbered\n",size_t(count3d));
            }
          }
          if(refs.size()>1) require(refs.back().rgba8!=refs[refs.size()-2].rgba8 && refs.back().entity!=refs[refs.size()-2].entity,"static control");
        }
      }
      for(int round=0;round<(validate?1:2);++round) {
        if(round>0) std::reverse(arms.begin(),arms.end());
        for(auto arm:arms) {
          fr::FrameOptions fo;
          fo.slots=1; fo.profile=!validate; fo.hold_view=arm.cache; fo.fold=arm.fold; fo.sparse=arm.sparse; fo.damage=arm.damage; fo.step_tasks=arm.step_tasks; fo.direct=arm.direct;
          if(validate && arm.direct) fo.limits.initial_nodes=1024;
          fr::FrameRenderer r(*dev,preset,fo);
          fr::FrameInput in;
          in.resources=[&](const ir::Hash& h)->std::span<const uint8_t>{return w.resources().at(h);};
          auto& stats=results[arm.name];
          int warm=validate?1:2;
          for(int j=-warm;j<count;j++) {
            int i=j<0?count+j:j;
            in.snapshot=frames[i];
            in.entity=true;
            auto t0=Clock::now();
            auto out=r.render(in);
            auto t1=Clock::now();
            auto cpu=r.read(out);
            auto t2=Clock::now();
            auto s=out.stats;
            require(!dev->errorCount() && cpu.entity.size()==size_t(W)*W*9/16 && cpu.rgba8.size()==cpu.entity.size()*4,"readback");
            require(s.overlay_steps==8 && s.steps_3d==(freeze?1:8),"bad workload shape");
            require(s.views==(arm.cache && j!=-warm?0:s.steps_3d),"wrong view count");
            require(s.composites==(arm.fold?1:8),"wrong composite count");
            require(s.compact==(arm.direct?6:0),"expected six sparse composites between stored endpoints");
            if(arm.direct && validate && j==-warm) require(s.renders>1,"overflow control");
            if(arm.sparse) require(out.overlay.stride<cpu.entity.size()/4,"tile packing absent");
            if(j<0) {
              require(refs[i].rgba8==cpu.rgba8 && refs[i].entity==cpu.entity,"warmup parity");
              continue;
            }
            if(i==0) printf("  %u %s round=%d compact=%u threads=%d views=%u comps=%u layers=%u unresolved=%llu y5=%llu\n",W,arm.name,round,s.compact,s.threads,s.views,s.composites,s.max_layers,(unsigned long long)s.unresolved,(unsigned long long)out.overlay.overlay->desc.size);
            if(!validate) {
              require(s.gpu_time==fr::GpuTime::Measured,"missing timestamp");
              stats.wall.push_back(std::chrono::duration<double,std::milli>(t1-t0).count());
              stats.read.push_back(std::chrono::duration<double,std::milli>(t2-t0).count());
              stats.gpu.push_back(s.gpu_ns*1e-6);
              stats.repeats+=s.renders-1;
              stats.capacity=std::max(stats.capacity,uint64_t(out.overlay.overlay->desc.size));
            }
            {
              auto &ref=refs[i];
              if(ref.rgba8!=cpu.rgba8 || ref.entity!=cpu.entity) {
                int diff=0,worst=0,ids=0;
                for(size_t p=0;p<cpu.rgba8.size();p++) {
                  int d=std::abs(int(ref.rgba8[p])-int(cpu.rgba8[p]));
                  if(d) { if(!diff) printf("first pixel %zu,%zu channel %zu expected %d got %d\n",p/4%W,p/4/W,p%4,ref.rgba8[p],cpu.rgba8[p]); ++diff; worst=std::max(worst,d); }
                }
                for(size_t p=0;p<cpu.entity.size();p++) ids+=cpu.entity[p]!=ref.entity[p];
                printf("mismatch %s %d codes=%d max=%d ids=%d\n",arm.name,i,diff,worst,ids);
                throw std::runtime_error("parity");
              }
            }
          }
        }
      }
      if(!validate) for(auto& [name,s]:results) {
        printf("RESULT %s %u %s n=%zu gpu=%.3f render=%.3f through_read=%.3f range=%.3f..%.3f y5=%llu retries=%d\n",
          freeze?"static":"moving",W,name.c_str(),s.gpu.size(),median(s.gpu),median(s.wall),median(s.read),
          *std::min_element(s.wall.begin(),s.wall.end()),*std::max_element(s.wall.begin(),s.wall.end()),(unsigned long long)s.capacity,s.repeats);
      }
      require(!dev->errorCount(),"backend errors");
      printf("PARITY %u colour and ids exact\n",W);
    }
  }
  return 0;
} catch(const std::exception& e) {fprintf(stderr,"FAIL %s\n",e.what());return 1;}
