// Isolate changes within one W-3d exposure. Every case begins on exactly the same camera,
// model, overlay, card and light state. The common first step also fixes the view-relative origin.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <flatbuffers/flatbuffers.h>
#include "closedform_render.h"
#include "palladion/perf/w3d.h"
#include "palladion/ir/schema.h"
namespace fr = palladion::render::frame;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace w3d = palladion::perf::w3d;
namespace S = palladion::schema;
using Bytes = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
#ifdef __APPLE__
constexpr auto variant="tile";
#else
constexpr auto variant="abuf_px_cs";
#endif

enum Case { Held, Camera, Objects, Torus, Light };
constexpr const char* names[] = {"held","camera","objects","torus","light"};
Bytes input(const w3d::Workload& scene, unsigned frame, Case mode, int lightReference=-1, bool ambient=false) {
  const Bytes src=scene.snapshot(frame);
  std::unique_ptr<S::FrameSnapshotT> root(flatbuffers::GetRoot<S::FrameSnapshot>(src.data())->UnPack());
  if(mode!=Camera) root->view->steps.resize(1);
  root->overlay->steps.resize(1);
  for(auto& c:root->tier1->cards)c->plane.resize(1);
  unsigned moving=0;
  for(auto& d:root->tier1->draws){
    if(mode!=Objects && !(mode==Torus && d->entity==7)) d->model.resize(1);
    if(d->model.size()>1) ++moving;
  }
  check(moving==(mode==Objects?4:mode==Torus?1:0),"moving model count");
  if(lightReference>=0)root->tier1->lights.at(0)->illuminance=3.f+.125f*lightReference;
  if(ambient)root->tier1->lights.clear();
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  b.Finish(S::FrameSnapshot::Pack(b,root.get()));
  return {b.GetBufferPointer(),b.GetBufferPointer()+b.GetSize()};
}
fr::FrameInput source(const w3d::Workload& scene, const Bytes& bytes) {
  fr::FrameInput in;
  in.entity=true;
  in.snapshot=bytes;
  in.resources=[&scene](const ir::Hash& h)->std::span<const uint8_t>{return scene.resources().at(h);};
  return in;
}

double med(std::vector<double> v){
  std::sort(v.begin(),v.end());
  return .5*(v[v.size()/2]+v[(v.size()-1)/2]);
}
struct Score {
  std::vector<double> gpu,wall,submit,prepare,step,area,mb;
  std::array<std::vector<double>,fr::kPassCount> pass;
  void add(fr::FrameStats s,double ms,double fraction,bool brackets){
    check(s.gpu_time==fr::GpuTime::Measured && s.renders==1,"invalid timing");
    auto& phase=s.passes[size_t(fr::Pass::Step3D)];
    if(brackets){
      check(phase.measured==s.steps_3d && phase.missing==0,"missing 3D timestamps");
      for(size_t i=0;i<pass.size();i++){
        check(!s.passes[i].missing,"missing timestamps");
        if(s.passes[i].measured)pass[i].push_back(s.passes[i].ns*1e-6);
      }
      return;
    }
    gpu.push_back(s.gpu_ns*1e-6);
    wall.push_back(ms);
    submit.push_back(s.cpu_submit_ns*1e-6);
    prepare.push_back(s.prepare_ns*1e-6);
    area.push_back(fraction);
    mb.push_back(s.tier1_bytes/1048576.);
  }
  void report(unsigned w,const char* name,bool reuse){
    printf("TIME %s %u %s %s n=%zu gpu=%.4f wall=%.4f cpu=%.4f prep=%.4f area=%.4f poolMiB=%.1f",
      variant,w,name,reuse?"reuse":"full",wall.size(),med(gpu),med(wall),med(submit),med(prepare),med(area),med(mb));
    for(size_t i=0;i<pass.size();i++)if(!pass[i].empty())
      printf(" %s=%.4f",std::string(fr::pass_name(fr::Pass(i))).c_str(),med(pass[i]));
    puts("");
  }
};
void run(rhi::Device& d,const w3d::Workload& scene,unsigned w,Case mode,bool ambient,bool validation,bool compare){
  auto resolved=fr::testing::resolve(scene.preset(w,w*9/16),d.caps(),variant);
  std::vector<Bytes> frames;
  for(unsigned f:{0,17,34,51,68,85,102,119})frames.push_back(input(scene,f,mode,-1,ambient));
  const int arms=compare?2:1;
  Score scores[2];
  const char* name=ambient?"ambient":names[mode];
  for(bool brackets:{false,true}){
    if(validation && brackets)break;
    double area[2]={1.,1.};
    std::unique_ptr<fr::FrameRenderer> rr[2];
    for(int a=0;a<arms;a++){
      fr::FrameOptions o;
      o.slots=1;
      o.profile=!validation;
      o.passes=brackets?fr::kAllPasses:0;
      o.limits.ramp=mode==Light;
      o.limits.reuse=a==1;
      o.limits.area=&area[a];
      if(validation && a)o.limits.initial_nodes=1024;
      rr[a]=std::make_unique<fr::FrameRenderer>(d,resolved,o);
    }
    // Warm the entire sequence before timing: no capacity growth inside measured pairs.
    for(int j=validation?0:-8;j<(validation||brackets?8:16);j++){
      auto in=source(scene,frames[(j+8)%8]);
      fr::CpuFrame bytes[2];
      for(int k=0;k<arms;k++){
        int a=(j+8+j/8+k)%arms;
        auto start=Clock::now();
        auto out=rr[a]->render(in);
        double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        auto& s=out.stats;
        check(s.steps_3d==(mode==Held?1:8) && s.overlay_steps==1,"step count");
        if(validation && a && !j)check(s.renders>1,"no forced retry");
        if(a && (mode==Objects||mode==Torus))check(area[a]>0 && area[a]<1,"no spatial reuse");
        if(j>=0 && !validation)scores[a].add(s,ms,area[a],brackets);
        if(compare)bytes[a]=rr[a]->read(out);
        check(!d.errorCount(),"device error");
      }
      if(compare)check(bytes[0].rgba8==bytes[1].rgba8 && bytes[0].entity==bytes[1].entity,"different colour or ID");
    }
  }
  if(validation)printf("OK %s %s arms=%d\n",variant,name,arms);
  else for(int i=0;i<arms;i++)scores[i].report(w,name,i!=0);
}
int main(int argc,char** argv) try {
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  bool validation=argc==1;
  rhi::DeviceOptions o; o.validation=validation;
#ifdef __APPLE__
  auto dev=rhi::createDevice(rhi::Backend::Metal,o);
#else
  auto dev=rhi::createDevice(rhi::Backend::Vulkan,o);
#endif
  check(dev && dev->caps().validation==validation,"device/validation");
  w3d::Workload scene;
  for(unsigned w:validation?std::vector<unsigned>{640}:std::vector<unsigned>{1920,3840}){
    for(Case mode:{Held,Camera,Objects,Torus,Light})run(*dev,scene,w,mode,false,validation,false);
    run(*dev,scene,w,Camera,true,validation,false);
  }
  return 0;
} catch(const std::exception&e){fprintf(stderr,"FAIL %s\n",e.what());return 1;}
