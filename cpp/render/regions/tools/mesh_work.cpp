// Offline counts, not device times. Mirror Tier 1's perspective clip transform before the vertex shader.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <flatbuffers/flatbuffers.h>
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/submission.h"
#include "palladion/perf/w3d.h"
#include "palladion/scene/bridge.h"

using namespace palladion;
using namespace palladion::render::regions;
using D = std::array<double,16>;
D mul(D a, const scene::Mat4& b) {
  D out{};
  for(int j=0;j<4;++j) for(int i=0;i<4;++i) for(int k=0;k<4;++k) out[4*j+i]+=a[k*4+i]*b[4*j+k];
  return out;
}
scene::Mat4 matrix(const scene::CameraStep& c, const scene::Mat4& model) {
  D p{};
  double n=c.near,f=c.far;
  p[5]=1/std::tan(double(c.vertical_fov)/2);
  p[0]=p[5]/(16./9);
  p[10]=n/(f-n); p[14]=n*f/(f-n); p[11]=-1;
  auto m=mul(mul(p,c.view_from_world), model);
  scene::Mat4 out;
  std::copy(m.begin(),m.end(),out.begin());
  return out;
}
struct Work { std::uint64_t triangles{}, commands{}; };
int main(){
  perf::w3d::Workload w;
  std::map<ir::Hash,MeshClusters> meshes;
  schema::PresetSettingsT s;
  s.output_width=3840;s.output_height=2160;s.samples_3d=4;s.shutter_steps=8;s.view_transform="AgX";
  for(int mode=0; mode<3; mode++){
    Work full,visible,local,coarse,coarser,packed;
    std::uint64_t bytes=0;
    double mb=0;
    unsigned frames=0;
    for(U j: {0,17,34,51,68,85,102,119}) {
      ir::Diagnostics diag;
      auto original=scene::describe_snapshot(w.snapshot(j),diag);
      if(!original)throw std::runtime_error("N1 description");
      auto snap=flatbuffers::GetRoot<schema::FrameSnapshot>(w.snapshot(j).data())->UnPack();
      std::unique_ptr<schema::FrameSnapshotT> owned(snap);
      if(mode!=0)snap->view->steps.resize(1);
      for(auto& card:snap->tier1->cards)card->plane.resize(1);
      snap->overlay->steps.resize(1);
      for(auto& d:snap->tier1->draws)if(mode==0 || (mode==2 && d->entity!=7))d->model.resize(1);
      flatbuffers::FlatBufferBuilder f;
      f.ForceDefaults(true);f.Finish(schema::FrameSnapshot::Pack(f, snap));
      auto d=scene::describe_snapshot({f.GetBufferPointer(),f.GetSize()},diag);
      if(!d || scene::scene3_steps(*d)!=8 || scene::validate_description(*d,8).has_errors())throw std::runtime_error("invalid case");
      auto lookup=[&](const ir::Hash& hash){
        if(!meshes.contains(hash)){
          auto p=flatbuffers::GetRoot<schema::MeshData>(w.resources().at(hash).data());
          std::vector<float> coords(p->positions()->begin(),p->positions()->end());
          meshes.try_emplace(hash,coords,std::span<const U>(p->indices()->data(),p->indices()->size()));
        }
        return &meshes.at(hash);
      };
      auto clip=[&](size_t i,U k){
        const auto& models=d->scene3->draws[i].model;
        return matrix(d->view->steps.at(mode?0:k),models.at(models.size()==1?0:k));
      };
      const MeshSchedule unshared(*d,s,lookup,clip,false), preserved(*d,s,lookup,clip,true);
      const CompositeFrame cf(*d,s,[&](size_t i,U k){
        return project(lookup(d->scene3->draws[i].mesh)->bounds(),clip(i,k),s.output_width,s.output_height);
      },true);
      mb+=cf.run_bytes()/1048576.;
      for(size_t i=0;i<d->scene3->draws.size();++i)for(U k=0;k<8;++k){
        auto p=flatbuffers::GetRoot<schema::MeshData>(w.resources().at(d->scene3->draws[i].mesh).data());
        full.triangles+=p->indices()->size()/3; ++full.commands;
        auto count=[&](Work& stats,const Submission& sel,U merge){
          if(sel.all)throw std::runtime_error("miss");
          U end=0;
          for(auto r:sel.ranges){
            if(r.first_index<end || r.first_index+r.index_count>p->indices()->size())throw std::runtime_error("bad selection");
            if(end && r.first_index-end<=3*merge)stats.triangles+=(r.first_index-end)/3;
            else ++stats.commands;
            stats.triangles+=r.index_count/3;
            end=r.first_index+r.index_count;
          }
        };
        count(visible,unshared.draw(i,k),0);
        count(local,preserved.draw(i,k),0);
        count(coarse,preserved.draw(i,k),512);
        count(coarser,preserved.draw(i,k),2048);
        const auto& selection=preserved.draw(i,k);
        auto map=pack_draw(selection.ranges);
        if(map.vertices)++packed.commands;
        packed.triangles+=map.vertices/3;
        if(selection.ranges.size()>1)bytes+=map.blocks.size()*4;
        U vid=0;
        for(auto r:selection.ranges)for(U t=0;t<r.index_count;t+=3,vid+=3){
          if(map.blocks[vid/192]+vid%192!=r.first_index+t)throw std::runtime_error("changed primitive identity");
        }
        if(vid!=map.vertices)throw std::runtime_error("missing vertices");
      }
      ++frames;
    }
    std::printf("%s run=%.1f MiB per frame; ",mode==0?"camera":mode==1?"objects":"torus",mb/frames);
    std::printf("map %.1f KiB unshared; full, visible, local, gap512, gap2048, packed: ",double(bytes)/1024/frames);
    for(auto stats:{full,visible,local,coarse,coarser,packed})
      std::printf("%.1f tris/%.1f cmds (%.2f%%)  ",double(stats.triangles)/frames,double(stats.commands)/frames,100.*stats.triangles/full.triangles);
    puts("");
  }
}
