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

// The diagnostic shader writes fingerprints of the actual sorted, duplicate-coalesced stack.
// x: draw/subdraw order, y: translucent depth, z: packed colours, w: accepted layers.
// Opaque depth at sample 0 is captured separately (the tile pass only exports that sample).
struct Pixel { uint32_t v[4][4]; };
struct Plane {
  rhi::Device& d;
  size_t n;
  rhi::Buffer *data,*z;
  Plane(rhi::Device& dev,size_t count):d(dev),n(count){
    auto make=[&](size_t b){return d.createBuffer({b,rhi::kBufReadback|rhi::kBufCopyDst,"census"});};
    data=make(n*64); z=make(n*4);
    check(data && z,"readback");
  }
  ~Plane(){d.destroy(data);d.destroy(z);}
  void capture(rhi::CommandEncoder& e,const fr::StepCapture& c){
    auto& v=*c.backdrop;
    check(v.store->desc.size>=n*64,"store too small");
    e.copyBufferToBuffer(v.store,v.store->desc.size-n*64,data,0,n*64);
    e.copyTextureToBuffer(v.depth,z,0,v.width*4);
  }
  const Pixel* pixels(){auto p=d.mapRead(data);check(p,"read data");return static_cast<const Pixel*>(p);}
  const uint32_t* depth(){auto p=d.mapRead(z);check(p,"read depth");return static_cast<const uint32_t*>(p);}
};
struct Census {
  uint64_t pixels=0,active=0,order=0,visibility=0,colours=0,both=0,tiles=0,sameTiles=0,layers=0,shared=0;
  void compare(Plane& a,Plane& b,unsigned w,unsigned h){
    auto x=a.pixels(),y=b.pixels();
    auto za=a.depth(),zb=b.depth();
    unsigned stride=(w+15)/16;
    Bytes dirty(stride*((h+15)/16));
    for(size_t i=0;i<a.n;i++){
      bool o=true,v=za[i]==zb[i],c=true;
      unsigned n=0,m=0;
      for(int j=0;j<4;j++){
        auto p=x[i].v[j],q=y[i].v[j];
        n+=q[3]; m+=p[3];
        o &= p[0]==q[0] && p[3]==q[3];
        v &= p[1]==q[1];
        c &= p[2]==q[2];
      }
      pixels++;
      if(!(n||m))continue;
      active++; order+=o; visibility+=v&&o; colours+=c&&o; both+=c&&v&&o;
      layers+=n; if(c&&v&&o)shared+=n;
      if(!(c&&v&&o)) dirty[(i/w/16)*stride+(i%w/16)]=1;
    }
    tiles+=dirty.size(); sameTiles+=std::count(dirty.begin(),dirty.end(),0);
  }
  void report(Case mode)const{
    check(active && layers,"empty census");
    printf("CENSUS %s %s pairs_px=%llu active=%llu order=%llu vis=%llu shade=%llu both=%llu layers=%llu shared=%llu tiles=%llu clean=%llu\n",
      variant,names[mode],(unsigned long long)pixels,(unsigned long long)active,(unsigned long long)order,
      (unsigned long long)visibility,(unsigned long long)colours,(unsigned long long)both,
      (unsigned long long)layers,(unsigned long long)shared,(unsigned long long)tiles,(unsigned long long)sameTiles);
    if(mode==Light)check(visibility==active && colours<active,"light must preserve visibility but change colour");
    if(mode==Camera||mode==Objects||mode==Torus)check(visibility<active && colours<active,"missing motion");
  }
};
void census(rhi::Device& d,const w3d::Workload& scene,bool validation){
  unsigned w=validation?640:1920,h=w*9/16;
  auto resolved=fr::testing::resolve(scene.preset(w,h),d.caps(),variant);
  auto make=[&](bool ramp){
    fr::FrameOptions o;
    o.slots=1;
    o.limits.initial_store=2*w*h;
    o.limits.ramp=ramp;
    return std::make_unique<fr::FrameRenderer>(d,resolved,o);
  };
  std::vector<std::unique_ptr<Plane>> images;
  for(int i=0;i<9;i++)images.emplace_back(std::make_unique<Plane>(d,w*h));
  auto plain=make(false),light=make(true);
  for(Case mode:{Camera,Objects,Torus,Light}){
    Census c;
    for(unsigned frame:validation?std::vector<unsigned>{37}:std::vector<unsigned>{0,17,34,51,68,85,102,119}){
      Bytes b=input(scene,frame,mode);
      auto in=source(scene,b);
      in.capture=[&](auto& e,const auto& s){images[s.step]->capture(e,s);};
      auto out=(mode==Light?light:plain)->render(in);
      check(out.stats.steps_3d==8 && out.stats.overlay_steps==1,"eight distinct 3D steps required");
      for(unsigned k=1;k<8;k++)c.compare(*images[0],*images[k],w,h);
      if(validation)for(int k=0;k<(mode==Light?8:1);k++){
        auto ref=input(scene,frame,Held,k);
        auto ri=source(scene,ref);
        ri.capture=[&](auto& e,const auto& s){if(!s.step)images[8]->capture(e,s);};
        check(plain->render(ri).stats.steps_3d==1,"held reference");
        check(!memcmp(images[8]->pixels(),images[k]->pixels(),w*h*64) &&
              !memcmp(images[8]->depth(),images[k]->depth(),w*h*4),"independent sample mismatch");
      }
      check(!d.errorCount(),"device errors");
    }
    c.report(mode);
  }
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
  census(*dev,scene,validation);
  return 0;
} catch(const std::exception&e){fprintf(stderr,"FAIL %s\n",e.what());return 1;}
