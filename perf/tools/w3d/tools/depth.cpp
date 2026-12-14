// Experiment only: counters measured separately. The uninstrumented baseline is the byte oracle.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>
#include "closedform_render.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/perf/w3d.h"
#include "palladion/ir/schema.h"

namespace fr = palladion::render::frame;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace w3d = palladion::perf::w3d;
namespace cf = palladion::reference::closedform;
namespace S = palladion::schema;
using Clock=std::chrono::steady_clock;
using Bytes=std::vector<uint8_t>;
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
double med(std::vector<double> v){std::sort(v.begin(),v.end());return (v[v.size()/2]+v[(v.size()-1)/2])*0.5;}
#ifdef __APPLE__
constexpr unsigned limit=16;
constexpr auto variant="tile";
#else
constexpr unsigned limit=8;
constexpr auto variant="abuf_px_cs";
#endif
struct Sample {std::vector<double> wall,gpu;};
void run(rhi::Device& d, unsigned width,unsigned height,unsigned layers,bool validation,bool censusOnly,
         const Bytes& preset,const std::map<ir::Hash,Bytes>& res,const std::vector<Bytes>& frames) {
  auto resolved=fr::testing::resolve(preset,d.caps(),variant);
  bool moving=!layers;
  unsigned count=validation?2:8;
  auto make=[&](bool deep,bool census){
    fr::FrameOptions o;
    o.slots=1; o.profile=!validation && !census;
    o.direct=o.sparse=o.step_tasks=moving;
    o.limits.deep=deep;
    o.limits.census=census;
    if(!moving) o.limits.initial_nodes=uint64_t(width)*height*(layers+2)*(limit==16?6:2);
    if(validation && deep) o.limits.initial_nodes=1024;
    return std::make_unique<fr::FrameRenderer>(d,resolved,o);
  };
  fr::FrameInput in;
  in.entity=true;
  in.resources=[&](const ir::Hash& h)->std::span<const uint8_t>{return res.at(h);};
  const auto total=uint64_t(width)*height*(moving?8:1);
  if(validation||censusOnly) {
    auto diag=make(false,true);
    uint64_t deep=0;
    unsigned maxLayers=0;
    for(auto& f:frames){
      in.snapshot=f;
      auto s=diag->render(in).stats;
      deep+=s.deep_pixels;
      maxLayers=std::max(maxLayers,s.max_layers);
      if(!moving) check(s.deep_pixels==(layers>limit?total:0),"wrong deep-pixel census");
    }
    printf("CENSUS %s %ux%u depth=%u frames=%zu peak=%u over%u=%llu/%llu (%.5f%%)\n",variant,width,height,layers,frames.size(),maxLayers,limit,
      (unsigned long long)deep,(unsigned long long)(total*frames.size()),100.0*deep/(total*frames.size()));
    check(!d.errorCount(),"census errors");
    if(censusOnly)return;
  }
  std::unique_ptr<fr::FrameRenderer> r[2]={make(false,false),make(true,false)};
  Sample timings[2];
  for(int j=-2;j<int(count);j++){
    in.snapshot=frames[(j+int(count))%frames.size()];
    fr::CpuFrame cpu[2];
    for(int k=0;k<2;k++){
      int arm=(j+2+k)%2;
      auto t0=Clock::now();
      auto out=r[arm]->render(in);
      auto t1=Clock::now();
      cpu[arm]=r[arm]->read(out);
      auto s=out.stats;
      check(s.views==(moving?8:1) && s.compact==(moving?6:0),"workload");
      if(validation && arm==1 && j==-2 && width*height>1024 && layers>1)check(s.renders>1,"retry not exercised");
      if(!validation && j>=0){
        check(s.gpu_time==fr::GpuTime::Measured && s.renders==1,"time invalid");
        timings[arm].wall.push_back(std::chrono::duration<double,std::milli>(t1-t0).count());
        timings[arm].gpu.push_back(s.gpu_ns*1e-6);
      }
      if(!moving && s.max_layers!=layers) throw std::runtime_error("wrong layer count");
    }
    check(cpu[0].entity==cpu[1].entity && cpu[0].rgba8==cpu[1].rgba8,"parity mismatch");
    check(!d.errorCount(),"device error");
  }
  if(validation)printf("PARITY %s %u depth=%u exact incl. retry\n",variant,width,layers);
  else printf("TIME %s %ux%u depth=%u n=%u gpu=%.4f->%.4f wall=%.4f->%.4f exact\n",variant,width,height,layers,count,med(timings[0].gpu),med(timings[1].gpu),med(timings[0].wall),med(timings[1].wall));
}
int main(int argc,char**argv) try {
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  bool validation=argc==1;
  bool censusOnly=argc==2 && std::string(argv[1])=="count";
  rhi::DeviceOptions o; o.validation=validation;
#ifdef __APPLE__
  auto dev=rhi::createDevice(rhi::Backend::Metal,o);
#else
  auto dev=rhi::createDevice(rhi::Backend::Vulkan,o);
#endif
  check(dev && dev->caps().validation==validation,"device/validation");
  for(unsigned n:{4,8,9,12,16,17,24,32,64}){
    const unsigned w=validation?96:384,h=w*9/16;
    cf::kit::Scene sc(w,h,1);
    for(unsigned i=0;i<n;++i) {
      // Mixed domains, shuffled depth, coplanar pairs, translucent tails that actually affect the result.
      auto mesh=sc.quad_mesh({0,0,double(w),double(h)},10.+double(((i*37)%n)/2)*.75);
      sc.draw(mesh,101+i,(i%3)?S::RadiometricDomain::SceneReferred:S::RadiometricDomain::DisplayReferred,true,
          {.2+.05*(i%8),.3,.5-.03*(i%8)},.037+.003*(i%5),{i%3?.07*(i%11):0.,i%3?.04:0.,i%3?.08:0.});
    }
    cf::Built b;
    sc.finish(b,"test:reinhard-w4",4);
    run(*dev,w,h,n,validation,censusOnly,b.preset,b.resources,{b.snapshot});
  }
  w3d::Workload scene;
  std::vector<Bytes> frames;
  for(int j=0;j<(validation?2:8);j++)frames.push_back(scene.snapshot(34+j));
  for(unsigned width:validation?std::vector<unsigned>{640}:std::vector<unsigned>{1920,3840}){
    auto height=width*9/16;
    run(*dev,width,height,0,validation,censusOnly,scene.preset(width,height),scene.resources(),frames);
  }
  return 0;
} catch(const std::exception&e){fprintf(stderr,"FAIL %s\n",e.what());return 1;}
