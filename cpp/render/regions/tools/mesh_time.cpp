// One isolated question: same raster scissors, full index list vs culled ranges vs packed submission.
// Real W-3d meshes/poses without transparency, shading, cards, composition or shutter resolve.
// 1x colour + primitive ID targets. No cross-frame reuse. Not a full renderer comparison.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <flatbuffers/flatbuffers.h>
#include "palladion/render/regions/submission.h"
#include "palladion/perf/w3d.h"
#include "palladion/scene/bridge.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_mesh_work_shader.h"
#include "pose.h"

using Clock=std::chrono::steady_clock;
using A=std::uint64_t;
using namespace palladion::gpu;
void require(bool good,const std::string& msg){if(!good)throw std::runtime_error(msg);}
auto upload(Device& d,const void* data,size_t bytes){
  auto mem=d.allocate(d.residentBudget(),bytes,"geometry");
  require(mem->state()==RangeState::Allocated,mem->refusal());
  if(auto p=mem->cpu()){
    std::memcpy(p,data,bytes);
    require(mem->publish(),"publish");
  }else{
    auto stage=d.stage(mem);
    require(stage && stage->bytes().size()>=bytes,"staging");
    std::memcpy(stage->bytes().data(),data,bytes);
    require(stage->commit(),"commit");
  }
  return mem;
}
struct Mesh {
  std::shared_ptr<ResidentRange> pos,idx;
  std::unique_ptr<MeshClusters> clusters;
  U count;
  ~Mesh(){if(pos)pos->retire();if(idx)idx->retire();}
};
struct Push {A pos,idx,blocks;U first,draw;scene::Mat4 clip;};
static_assert(sizeof(Push)==96);
struct Batch {U draw,first,count;bool packed;scene::Mat4 clip;};
struct Stat {double cpu=0,gpu=0;U commands=0;};
using Image=std::vector<std::byte>;
struct Fixture {
  Device& dev;
  perf::w3d::Workload w;
  std::map<ir::Hash,Mesh> db;
  std::shared_ptr<Pipeline> direct,packed;
  Fixture(Device& d):dev(d){
    RenderPipelineDesc rp;
    rp.module=meshbench::mesh_work();rp.vertex="vsDirect";rp.fragment="fsMesh";
    rp.colors={{Format::RGBA8Unorm},{Format::R32Uint}};
    rp.label="direct";
    direct=dev.renderPipeline(rp);
    rp.vertex="vsPacked";rp.label="packed";packed=dev.renderPipeline(rp);
    require(direct && packed,"pipelines");
  }
  auto input(U frame,int mode){
    auto bytes=w.snapshot(frame);
    std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
    if(mode)snap->view->steps.resize(1);
    for(auto& card:snap->tier1->cards)card->plane.resize(1);
    snap->overlay->steps.resize(1);
    for(auto& draw:snap->tier1->draws)if(!mode || (mode==2 && draw->entity!=7))draw->model.resize(1);
    flatbuffers::FlatBufferBuilder f;
    f.ForceDefaults(true);f.Finish(schema::FrameSnapshot::Pack(f,snap.get()));
    ir::Diagnostics diag;
    auto d=scene::describe_snapshot({f.GetBufferPointer(),f.GetSize()},diag);
    require(d && !scene::validate_description(*d,8).has_errors(),"invalid frame");
    for(auto& draw:d->scene3->draws)if(!db.contains(draw.mesh)){
      auto p=flatbuffers::GetRoot<schema::MeshData>(w.resources().at(draw.mesh).data());
      std::vector<float> xyz(p->positions()->begin(),p->positions()->end());
      auto& m=db[draw.mesh];
      m.count=p->indices()->size();
      m.pos=upload(dev,xyz.data(),xyz.size()*4);
      m.idx=upload(dev,p->indices()->data(),m.count*4);
      m.clusters=std::make_unique<MeshClusters>(xyz,std::span<const U>(p->indices()->data(),m.count));
    }
    return d;
  }
  Stat render(const scene::FrameDescription& d,U w,int arm,Image* out){
    U h=w*9/16;
    schema::PresetSettingsT s;
    s.output_width=w;s.output_height=h;s.shutter_steps=8;
    const auto& draws=d.scene3->draws;
    auto clip=[&](size_t i,U k){
      auto& models=draws[i].model;
      return matrix(d.view->steps.at(d.view->steps.size()==1?0:k),models.at(models.size()==1?0:k));
    };
    auto lookup=[&](auto hash){return db.at(hash).clusters.get();};
    const auto start=Clock::now();
    std::vector<U> blocks;
    std::vector<Batch> batches[8];
    std::optional<MeshSchedule> selected;
    Rect sweep{0,0,w,h};
    if(arm){
      selected.emplace(d,s,lookup,clip,true);
      sweep=selected->scissor(1);
    }else{
      auto c=changes(d,s,[&](size_t i,U k){return project(lookup(draws[i].mesh)->bounds(),clip(i,k),w,h);});
      sweep={w,h,0,0};
      for(auto r:c.backdrop){
        sweep.x0=std::min(sweep.x0,r.x0);sweep.y0=std::min(sweep.y0,r.y0);
        sweep.x1=std::max(sweep.x1,r.x1);sweep.y1=std::max(sweep.y1,r.y1);
      }
    }
    require(!sweep.empty(),"empty case");
    std::map<const Submission*,std::pair<U,U>> maps;
    Stat stat;
    for(U k=0;k<8;++k)for(U i=0;i<draws.size();i++){
      const auto m=clip(i,k);
      if(!arm){
        batches[k].push_back({i,0,db.at(draws[i].mesh).count,false,m});
        continue;
      }
      const auto& sel=selected->draw(i,k);
      require(!sel.all,"unexpected fallback");
      if(arm==2 && sel.ranges.size()>1){
        auto [a,inserted]=maps.try_emplace(&sel);
        if(inserted){
          auto map=pack_draw(sel.ranges);
          a->second={U(blocks.size()),map.vertices};
          blocks.insert(blocks.end(),map.blocks.begin(),map.blocks.end());
        }
        batches[k].push_back({i,a->second.first,a->second.second,true,m});
      }else for(auto r:sel.ranges)batches[k].push_back({i,r.first_index,r.index_count,false,m});
    }
    if(blocks.empty())blocks.push_back(0);
    PassGraph g;
    g.slots.push_back({.memory=Memory::Stream,.key=1,.bytes=blocks.size()*4,.texture={}});
    for(auto format:{Format::RGBA8Unorm,Format::R32Uint})
      g.slots.push_back({.kind=SlotKind::Texture,.key=U(g.slots.size()+1),
                         .texture={format,w,h,1,1,1,kTexColorTarget|kTexCopySrc}});
    auto pass=[&](PassKind kind,std::initializer_list<UseDecl> uses){
      g.passes.push_back({kind,U(g.uses.size()),U(uses.size())});
      g.uses.insert(g.uses.end(),uses);
    };
    pass(PassKind::Timestamp,{});
    const size_t plane=size_t(w)*h*4;
    for(U k=0;k<8;k++){
      pass(PassKind::Render,{{0,Access::Read,kStageVertex},{1,Access::Write,kStageColorTarget},{2,Access::Write,kStageColorTarget}});
      if(out)for(U i=1;i<=2;i++){
        U slot=U(g.slots.size());
        g.slots.push_back({.memory=Memory::Readback,.key=slot+1,.bytes=plane,.texture={}});
        pass(PassKind::Copy,{{i,Access::Read,kStageCopy},{slot,Access::Write,kStageCopy}});
      }
    }
    pass(PassKind::Timestamp,{});
    g.lists={{0,U(g.passes.size())}};g.segments={{0,1}};
    auto a=dev.admit(dev.frameBudget(),dev.need(g));
    require(bool(a.frame),a.what);
    auto mapped=a.frame->stream(1,blocks.size()*4);
    require(mapped.size()>=blocks.size()*4,"stream");
    std::memcpy(mapped.data(),blocks.data(),blocks.size()*4);
    auto rec=dev.record(a.frame,g);
    require(rec->state()==RecordingState::Recording,rec->refusal());
    std::vector<std::pair<A,A>> pins;
    for(auto& draw:draws){
      auto& m=db.at(draw.mesh);
      auto v=rec->pin(m.pos),i=rec->pin(m.idx);
      require(v.ok() && i.ok(),"pin");
      pins.emplace_back(v.address,i.address);
    }
    auto* l=rec->list(0);
    U passId=0;
    require(l && l->timestamp(passId++),"timestamp");
    for(U k=0;k<8;k++){
      auto r=k?sweep:Rect{0,0,w,h};
      std::array<Attachment,2> attachments{{{.use=1},{.use=2}}};
      auto e=l->render(passId++,attachments,{r.x0,r.y0,r.x1-r.x0,r.y1-r.y0});
      require(e!=nullptr,rec->refusal());
      for(auto b:batches[k]){
        Push p{pins[b.draw].first,pins[b.draw].second,e->address(0),b.first,b.draw+1,b.clip};
        e->draw((b.packed?packed:direct).get(),&p,sizeof p,b.count);
        ++stat.commands;
      }
      e->end();
      if(out)for(int j=0;j<2;j++)require(l->copy(passId++,0,0,0),"copy");
    }
    require(l->timestamp(passId) && l->end(),rec->refusal());
    if(out){
      out->resize(plane*16);
      rec->onSegment([raw=rec.get(),out,plane](SegmentEvent&){
        for(U i=0;i<16;i++){
          auto rb=raw->readback(3+i);
          if(rb.size()!=plane){out->clear();return;}
          std::memcpy(out->data()+i*plane,rb.data(),plane);
        }
      });
    }
    const SegmentRef ref{rec,0};
    auto serial=dev.submit({&ref,1});
    require(serial!=0,rec->refusal());
    stat.cpu=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    dev.wait(serial);
    auto t0=rec->timestamp(0),t1=rec->timestamp(passId);
    require(t0 && t1 && *t1>*t0 && *t1!=kTimestampNotYet,"timestamp missing");
    stat.gpu=double(*t1-*t0)*1.e-6;
    a.frame->release();
    require(!dev.errorCount() && (!out||!out->empty()),"device/readback");
    return stat;
  }
};
double median(std::vector<double> v){std::sort(v.begin(),v.end());return .5*(v[v.size()/2]+v[(v.size()-1)/2]);}
int main(int argc,char**)try{
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  bool time=argc==2;
  auto opts=testkit::options();
  opts.validation=!time;
  std::string why;
  auto dev=testkit::open(opts,&why);
  require(dev && dev->validationState().api==!time,"validation mode: "+why);
  Fixture f{*dev};
  for(U width: {1920u,3840u})for(int mode=0;mode<3;mode++){
    std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
    for(U i=0;i<8;i++)frames.push_back(f.input(i*17,mode));
    dev->wait(dev->flushUploads());
    if(!time){
      Image base,other;
      for(auto& d:frames){
        f.render(*d,width,0,&base);
        for(int arm=1;arm<3;arm++){
          f.render(*d,width,arm,&other);
          require(base==other,"colour or primitive ID mismatch");
        }
      }
      printf("EXACT width=%u mode=%d eight frames x eight steps\n",width,mode);
    }else{
      std::vector<double> gpu[3],cpu[3],cmds[3];
      for(U j=0;j<24;j++)for(U k=0;k<3;k++){
        U i=j%8,a=(i+(j<16?k:5-k))%3;
        auto v=f.render(*frames[i],width,a,nullptr);
        if(j>=8){gpu[a].push_back(v.gpu);cpu[a].push_back(v.cpu);cmds[a].push_back(v.commands);}
      }
      for(int a=0;a<3;a++)printf("TIME width=%u mode=%d arm=%d gpu=%.4f cpu=%.4f commands=%.1f\n",
                                      width,mode,a,median(gpu[a]),median(cpu[a]),median(cmds[a]));
    }
  }
  return 0;
}catch(const std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
