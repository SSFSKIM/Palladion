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
// Compare the actual intermediate values as well as final output. Edge indices are allocation
// addresses; dereference them before comparing. Validation width is a multiple of 64.
struct Steps {
  rhi::Device& dev;
  rhi::Buffer* rb[8][6]{};
  ~Steps(){for(auto& row:rb)for(auto b:row)if(b)dev.destroy(b);}
  void capture(rhi::CommandEncoder& e,const fr::StepCapture& s){
    const auto& v=*s.backdrop;
    auto buffer=[&](unsigned i,uint64_t n){
      auto& b=rb[s.step][i];
      if(b && b->desc.size<n){dev.destroy(b);b=nullptr;}
      if(!b)b=dev.createBuffer({n,rhi::kBufReadback|rhi::kBufCopyDst,"capture"});
      check(b,"capture allocation");
      return b;
    };
    unsigned i=0;
    for(auto t:{v.ow,v.s,v.depth,v.entity,v.edge}){
      unsigned row=v.width*(i<2?8:4);
      e.copyTextureToBuffer(t,buffer(i++,row*v.height),0,row);
    }
    e.copyBufferToBuffer(v.store,0,buffer(5,v.store->desc.size),0,v.store->desc.size);
  }
  void compare(Steps& other,unsigned n){
    for(int k=0;k<8;k++){
      const uint32_t* data[2][6];
      for(int i=0;i<6;i++){
        data[0][i]=static_cast<const uint32_t*>(dev.mapRead(rb[k][i]));
        data[1][i]=static_cast<const uint32_t*>(dev.mapRead(other.rb[k][i]));
        check(data[0][i] && data[1][i],"map capture");
        if(i<4)check(!memcmp(data[0][i],data[1][i],n*(i<2?8:4)),"intermediate mismatch");
      }
      for(unsigned i=0;i<n;i++){
        unsigned a=data[0][4][i],b=data[1][4][i];
        check((a==0)==(b==0) && a<=rb[k][5]->desc.size/64 && b<=other.rb[k][5]->desc.size/64,"edge mismatch");
        if(a)check(!memcmp(data[0][5]+(a-1)*16,data[1][5]+(b-1)*16,64),"sample mismatch");
      }
    }
  }
};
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
  void report(unsigned w,const char* name,int arm){
    printf("TIME %s %u %s %s n=%zu gpu=%.4f wall=%.4f cpu=%.4f prep=%.4f area=%.4f poolMiB=%.1f",
      variant,w,name,arm==2?"fold":arm?"reuse":"full",wall.size(),med(gpu),med(wall),med(submit),med(prepare),med(area),med(mb));
    for(size_t i=0;i<pass.size();i++)if(!pass[i].empty())
      printf(" %s=%.4f",std::string(fr::pass_name(fr::Pass(i))).c_str(),med(pass[i]));
    puts("");
  }
};
void run(rhi::Device& d,const w3d::Workload& scene,unsigned w,Case mode,bool validation){
  auto resolved=fr::testing::resolve(scene.preset(w,w*9/16),d.caps(),variant);
  std::vector<Bytes> frames;
  for(unsigned f:{0,17,34,51,68,85,102,119})frames.push_back(input(scene,f,mode));
  constexpr int arms=3;
  Score scores[arms];
  const char* name=names[mode];
  for(bool brackets:{false,true}){
    if(validation && brackets)break;
    double area[arms]={1.,1.,1.};
    std::unique_ptr<fr::FrameRenderer> rr[arms];
    for(int a=0;a<arms;a++){
      fr::FrameOptions o;
      o.slots=1;
      o.profile=!validation;
      o.passes=brackets?fr::kAllPasses:0;
      o.limits.ramp=mode==Light;
      o.limits.reuse=a!=0;
      o.local_composite=a==2;
      o.limits.area=&area[a];
      if(validation && a)o.limits.initial_nodes=1024;
      rr[a]=std::make_unique<fr::FrameRenderer>(d,resolved,o);
    }
    Steps base{d},candidate{d};
    // Warm the entire sequence before timing: no capacity growth inside measured pairs.
    for(int j=validation?0:-8;j<(validation||brackets?8:16);j++){
      auto in=source(scene,frames[(j+8)%8]);
      fr::CpuFrame bytes[arms];
      // Rotate starting arm; reverse order for the second observation of each frame.
      for(int k=0;k<arms;k++){
        int a=validation?k:((j+24)%8 + (j>=8 ? arms+2-k : k))%arms;
        if(validation)in.capture=[&](auto& e,const auto& c){(a?candidate:base).capture(e,c);};
        auto start=Clock::now();
        auto out=rr[a]->render(in);
        double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        auto& s=out.stats;
        check(s.steps_3d==(mode==Held?1:8) && s.overlay_steps==1,"step count");
        if(validation && a && !j)check(s.renders>1,"no forced retry");
        check(s.local_composite==(a==2 && (mode==Objects||mode==Torus)),"unexpected local dispatch");
        if(a && (mode==Objects||mode==Torus))check(area[a]>0 && area[a]<1,"no spatial reuse");
        if(j>=0 && !validation)scores[a].add(s,ms,area[a],brackets);
        bytes[a]=rr[a]->read(out);
        if(validation && a)base.compare(candidate,w*w*9/16);
        check(!d.errorCount(),"device error");
      }
      for(int a=1;a<arms;a++)
        check(bytes[0].rgba8==bytes[a].rgba8 && bytes[0].entity==bytes[a].entity,"different colour or ID");
      if(validation && j==0 && mode==Objects){
        fr::FrameOptions mutant;
        mutant.slots=1;
        mutant.local_composite=true;
        mutant.limits.reuse=true;
        mutant.limits.shrink_control=true;
        fr::FrameRenderer bad(d,resolved,mutant);
        in.capture={};
        auto wrong=bad.read(bad.render(in));
        check(bytes[0].rgba8!=wrong.rgba8 && !d.errorCount(),"undersized sweep escaped detection");
        puts("CONTROL undersized region changed colour as required");
      }
    }
  }
  if(validation)printf("OK %s %s arms=%d\n",variant,name,arms);
  else for(int i=0;i<arms;i++)scores[i].report(w,name,i);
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
    if(validation)run(*dev,scene,w,Camera,true);
    for(Case mode:{Objects,Torus})run(*dev,scene,w,mode,validation);
  }
  return 0;
} catch(const std::exception&e){fprintf(stderr,"FAIL %s\n",e.what());return 1;}
