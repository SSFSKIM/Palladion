// Private FrameDescription consumer. Never link into the renderer.
#include "consumer.h"
#include <iostream>
#include "palladion/scene/frame_program.h"
#include "oracle.h"

namespace palladion::pq {
using FramePtr = std::shared_ptr<const scene::FrameDescription>;
FramePtr fixture(double tx, double scale, bool fixed, double blocker=0, unsigned id=20) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16,9};
  b.view(v);
  auto shape = scene::GeometryRef::generated(scene::make_path32(
      {0,1,1,1,4}, {{0,0},{.5f,0},{.5f,.5f},{0,.5f}}));
  auto draw = [&](double x, unsigned entity, scene::Vec4 color, bool direct=false) {
    scene::Draw2 d;
    d.geometry = shape;
    if (direct) d.transform = {1,0,0,1,float(x),0};
    else {
      d.place = scene::Place::InView;
      d.placement = {1,0,0,1,x,0};
    }
    d.opacity = 1;
    d.color = color;
    d.entity = entity;
    return d;
  };
  auto stroke = draw(3,30,{1,0,1,1});
  stroke.stroke.emplace();
  stroke.width_in_view = .0625;
  b.overlay_step({draw(0,10,{1,0,0,1}),draw(blocker,id,{0,1,0,1}),
                  stroke,draw(-5,40,{0,0,1,1},fixed)},
                 scene::OverlayHeader{{1,0,0,1,tx,0},scale});
  return b.finish();
}

ir::Hash first(const FramePtr& d, unsigned j) {
  Charges c;
  return Consumer(*d).block(j,1,c);
}

using Snapshot = schema::FrameSnapshot;
const Snapshot& snap(const std::vector<uint8_t>& data) {
  return *flatbuffers::GetRoot<Snapshot>(data.data());
}
struct Source {
  ir::Diagnostics diag;
  std::shared_ptr<const scene::OpenedScene> opened;
  std::unique_ptr<scene::Worker> worker;
  explicit Source(const char* name) {
    opened=scene::OpenedScene::open_file(name,diag);
    require(bool(opened),"cannot open package");
    worker=std::make_unique<scene::Worker>(opened);
  }
  FramePtr describe(int pos) {
    auto f=worker->describe(pos,1,diag);
    require(bool(f),"worker refusal");
    return f;
  }
  PathResource get() const {
    return [this](const schema::Hash256& hash) {
      ir::Hash h;
      for (int k=0;k<32;++k) h.bytes[k]=hash.bytes()->Get(k);
      return opened->evaluator().resource(h).value();
    };
  }
};

struct Result {
  Charges c;
  Rows rows;
  size_t packed_commands{}, workspace{}, rank_bytes{};
  uint64_t used{}, inspected{}, encoded{}, bytes{}, scratch{}, full{}, prior{};
  uint64_t draws{}, segments{}, grid{}, tiles{}, clears{};
  void consumer(const Consumer& d) {
    inspected=d.inspected;
    encoded=d.encoded;
    bytes=d.bytes;
    scratch=d.visible.capacity()*sizeof(const scene::Draw2*);
  }
  void dense(const DisplayList& list,const StripBuffer& strip,size_t snapshot) {
    full=snapshot;
    draws+=list.draws.size();
    segments=strip.stats.segments;
    grid=tiles=strip.tiles.size()/4;
  }
  void print(const char* variant) const {
    std::cout << ',' << variant << ',' << c.reason << ',' << used << ',' << inspected << ','
              << encoded << ',' << bytes << ',' << scratch << ',' << full << ',' << prior
              << ',' << draws << ',' << segments << ',' << grid << ',' << tiles << ',' << clears
              << ',' << c.seed_boxes << ',' << c.seed_points << ',' << c.hashes
              << ',' << c.fingerprints << ',' << c.groups << ',' << c.comparisons << ',' << c.reads
              << ',' << c.probes << ',' << c.changed << ',' << c.overlaps << ',' << c.points
              << ',' << c.gathered << ',' << c.full_prep
              << ',' << rows.strips << ',' << rows.sweeps << ',' << rows.total_sweeps
              << ',' << rows.emitted << ',' << packed_commands << ',' << workspace
              << ',' << rows.temp << ',' << rank_bytes
              << ',' << c.outline_work << ',' << c.masks << ',' << c.mask_bytes
              << ',' << c.mask_reads << ',' << c.mask_rows << ',' << c.mask_lost << ',' << c.refined << '\n';
  }
};
struct Manifest {
  ir::Hash description, ir_key;
};
enum Arm { Direct, Auto, Prior, Fresh };
struct Trial {
  ThreadPool pool{1};
  StripBuilder builder{pool}, oracle{pool};
  LocalRows assemblers[3]{LocalRows(pool),LocalRows(pool),LocalRows(pool)};
  unsigned w,h;
  bool pixels;
  ConsumerBook direct;
  SupportBook automatic, prior;
  std::vector<Manifest> keys;
  std::optional<ir::Hash> previous;
  Trial(unsigned height,unsigned n,size_t budget,bool check,bool detail=false)
      : w(height*16/9), h(height), pixels(check), direct(w,h,n,budget,16,true,1,false,detail),
        automatic(w,h,n,budget,16,true), prior(w,h,n,budget), keys(n) {}

  OverlayLists full(const Snapshot& s,const PathResource& get) const {
    OverlayLists lists;
    overlay_lists(s,w,h,get,kFlattenTolerance,lists);
    require(lists.steps.size()==1,"multiple steps");
    return lists;
  }
  // Pin neither a previous description nor a display list. Only the
  // comparison harness can obtain old inputs via old_frame() below.
  std::array<Result,4> step(bool edit,unsigned i,int pos,const scene::FrameDescription& f,
                           const PathResource& get,const std::function<FramePtr()>& old_frame,
                           const PathResource& old_get,bool report=true) {
    std::array<Result,4> results{};
    auto& d=results[Direct]; auto& a=results[Auto]; auto& p=results[Prior];
    auto& dense=results[Fresh];
    auto& key=keys.at(i);
    bool unchanged=edit && key.description==f.digest;
    bool hold=!unchanged && i && previous==f.digest;
    previous=f.digest;
    const char* tag=unchanged ? "unchanged" : hold ? "hold" : edit ? "edit" : "seed";
    std::optional<Revision> patches[3];
    if (!hold && !unchanged && edit) {
      Consumer input(f);
      patches[Direct]=direct.witness(i,input,get,&key.description,f.digest,16384,d.c,false,true);
      d.consumer(input);
    }

    // Only now materialize full snapshot bytes for the IR controls and
    // fresh oracle. Direct is charged this bridge on seed or fallback only.
    auto data=scene::to_snapshot(f);
    const auto& s=snap(data);
    auto ir_key=ir::frame_key(s);
    if (!edit) key={f.digest,ir_key};
    if (unchanged) require(key.ir_key==ir_key,"equal N1 identity, different IR key");
    if (hold || unchanged) {
      for (auto& r:results) r.c.reason=tag;
      if (!edit) {
        direct.hold(i,key.description,d.c);
        automatic.hold(i,key.ir_key,a.c);
        prior.hold(i,key.ir_key,p.c);
      }
    } else {
      std::vector<uint8_t> old;
      if (edit) {
        a.full=p.full=data.size();
        patches[Auto]=automatic.witness(i,s,get,&key.ir_key,ir_key,16384,a.c,false,true);
        if (prior.has(i,key.ir_key,p.c)) {
          old=scene::to_snapshot(*old_frame());
          p.prior=old.size();
          patches[Prior]=prior.patch(i,snap(old),s,get,&key.ir_key,ir_key,16384,p.c,false,true);
        } else p.c.reason="absent";
      }
      auto current=full(s,get);
      const auto& list=current.steps.front();
      auto fresh_strip=fresh(oracle,list);
      dense.c.reason="dense";
      dense.dense(list,fresh_strip,data.size());
      if (!edit) {
        Consumer input(f);
        d.c.reason=direct.add(i,input,key.description,list,d.c) ? "stored" : "absent";
        d.consumer(input);
        a.c.reason=automatic.add(i,s,key.ir_key,list,a.c) ? "stored" : "absent";
        p.c.reason=prior.add(i,s,key.ir_key,list,p.c) ? "stored" : "absent";
        for (unsigned j=0;j<3;++j) results[j].dense(list,fresh_strip,data.size());
      } else {
        std::optional<StripBuffer> base;
        for (unsigned j=0;j<3;++j) {
          auto& r=results[j];
          auto& patch=patches[j];
          r.draws=r.c.changed+r.c.overlaps;
          if (!patch) {
            r.dense(list,fresh_strip,data.size());
            continue;
          }
          if (!base) {
            if (old.empty()) old=scene::to_snapshot(*old_frame());
            require(ir::frame_key(snap(old))==key.ir_key,"old source drift");
            auto seed=full(snap(old),old_get);
            base=fresh(oracle,seed.steps.front());
          }
          StripBuffer compacted;
          std::optional<Rank> rank;
          if (!patch->dirty.empty()) {
            require(r.draws==patch->selected.draws.size(),"selected count");
            rank.emplace(dense.tiles,patch->dirty);
            r.rank_bytes=rank->blocks.capacity()*sizeof(Rank::Block);
            compacted=assemblers[j].assemble(patch->selected,patch->dirty,r.rows);
            r.segments=compacted.stats.segments;
            r.grid=r.rows.grid;
            r.tiles=patch->dirty.size();
            r.packed_commands=compacted.commands.size()/2;
            r.workspace=assemblers[j].workspace();
            // Verification only: the former complete subset grid and
            // compaction must yield byte-identical replacement programs.
            auto built=fresh(builder,patch->selected);
            require(r.grid==r.tiles && r.segments==built.stats.segments &&
                    compacted.same_content(compact(built,patch->dirty)),"direct assembly diverged");
            for (size_t k=0;k<patch->dirty.size();++k)
              r.clears+=!compacted.tiles[4*k+1] && base->tiles[4*patch->dirty[k]+1]!=0;
          }
          // The stored colour key may alias an earlier frame with different
          // entities. It never promises picks, even for a later local patch.
          verify(fresh_strip,*base,compacted,rank ? &*rank : nullptr,false,pool,pixels);
        }
      }
    }
    d.used=direct.used(); a.used=automatic.used(); p.used=prior.used();
    if (report) {
      const char* names[]={"consumer","auto","prior","fresh"};
      for (unsigned j=0;j<4;++j) {
        std::cout << (edit?"revision":"cold") << ',' << pos << ',' << f.digest.hex()
                  << ',' << ir_key.hex() << ',' << tag;
        results[j].print(names[j]);
      }
    }
    return results;
  }
};

void heading() {
  std::cout << "pass,pos,description,ir,kind,variant,route,used,inspected,encoded,bytes,pointers,full,prior,"
               "draws,segments,grid,tiles,clears,boxes,seed_points,rehash,fingerprints,groups,comparisons,"
               "reads,probes,changed,overlaps,points,gathered,full_prep,"
               "rows,sweeps,all_sweeps,emitted,packed,max_workspace,max_temp,max_rank,"
               "outline_work,masks,mask_bytes,mask_reads,mask_rows,mask_lost,refined\n";
}
void controls(bool report) {
  auto a=fixture(0,1,false), pan=fixture(.001,1,false), stroke=fixture(0,2,false);
  require(a->overlay[0]->list==pan->overlay[0]->list && a->digest!=pan->digest,
          "control did not isolate the header");
  require(first(a,0)!=first(pan,0),"unchanged leaf concealed camera motion");
  require(first(a,2)!=first(stroke,2),"unchanged leaf concealed stroke width");
  require(a->digest==fixture(0,1,false,0,100)->digest,"entity entered scene identity");
  PathResource get;  // generated paths only
  if (report) heading();
  auto run=[&](int pos,FramePtr b,const char* expected,size_t budget=4194304) {
    Trial trial(1080,1,budget,true);
    auto cold=trial.step(false,0,pos,*a,get,{},get,report);
    if (budget>=4096) {
      require(cold[Direct].encoded==4 && cold[Direct].c.groups==4,"cold witness");
      Consumer input(*b);
      Charges c;
      auto check=[&](const ir::Hash* src, ir::Hash target, bool pick) {
        return trial.direct.witness(0,input,get,src,target,16384,c,pick,true);
      };
      require(!check(nullptr,b->digest,false) && !check(&a->digest,b->digest,true) &&
              !check(&a->digest,{},false),"unchecked source, ID or wrong destination");
    }
    auto edit=trial.step(true,0,pos,*b,get,[&]{return a;},get,report);
    for (unsigned j=0;j<3;++j)
      require(!std::strcmp(edit[j].c.reason,expected),std::string("unexpected route ")+edit[j].c.reason);
    if (!std::strcmp(expected,"local")) {
      require(!edit[Direct].full && !edit[Direct].prior && edit[Direct].tiles,"full frame on local");
      for (unsigned j=0;j<3;++j)
        require(edit[j].grid==edit[j].tiles,"assembled headers outside the local override");
      if (pos==1) require(edit[Direct].c.overlaps && edit[Direct].tiles<edit[Fresh].tiles,
                          "missing revealed paint");
    }
  };
  run(0,pan,"all_changed");
  run(1,fixture(0,1,false,1.125),"local");  // opaque green reveals identical-footprint red
  run(2,stroke,"local");
  run(3,fixture(0,0,false),"local");       // composed stroke disappears
  run(4,fixture(0,1,false,0,100),"unchanged");
  run(5,fixture(0,1,false,1.125),"absent",39);
  run(6,fixture(1.0/120,1,false),"all_changed");
  run(7,fixture(0,1,true,1.125),"local");
  if (!report) {
    // The held slot aliases a colour witness, not the fresh second
    // position's entity. A later edit may leave that region untouched.
    Trial holds(1080,2,4096,true);
    auto other=fixture(0,1,false,0,100);
    holds.step(false,0,0,*a,get,{},get,false);
    auto held=holds.step(false,1,1,*other,get,{},get,false);
    require(!std::strcmp(held[Direct].c.reason,"hold"),"entity should not break colour hold");
    holds.step(true,0,0,*a,get,[&]{return a;},get,false);
    auto changed=holds.step(true,1,1,*stroke,get,[&]{return other;},get,false);
    require(changed[Direct].c.changed==1 && changed[Direct].tiles>0 && !changed[Direct].c.overlaps,
            "ID-only hold contaminated stroke damage");

    // A distinct binary64 header can narrow to the same binary32
    // transform and width. Explicitly distinguish the two key domains.
    auto rounded=fixture(0,std::nextafter(1.,2.),false);
    require(rounded->digest!=a->digest &&
            ir::frame_key(snap(scene::to_snapshot(*a)))==ir::frame_key(snap(scene::to_snapshot(*rounded))),
            "need unequal N1, equal projected IR");
    run(8,rounded,"same");

    // Insert inactive and active records before an unchanged subsequence,
    // delete the stroke after it and move the blocker. The active palette
    // no longer has a one-to-one correspondence with selected draw slots.
    scene::DescriptionBuilder shifted;
    shifted.view(*a->view);
    const auto& step=*a->overlay.front();
    auto zero=*step.draws[1], extra=zero, moving=zero;
    zero.opacity=0;
    zero.entity=50;
    extra.entity=60;
    extra.placement[4]=-2.25;
    moving.placement[4]=1.125;
    shifted.overlay_step({zero,extra,*step.draws[0],moving,*step.draws[3]},step.header);
    auto shifted_frame=shifted.finish();
    Trial shift(1080,1,4096,true);
    shift.step(false,0,0,*a,get,{},get,false);
    auto shifted_result=shift.step(true,0,0,*shifted_frame,get,[&]{return a;},get,false);
    for (auto& r:shifted_result) if (&r!=&shifted_result[Fresh])
      require(r.tiles && r.grid==r.tiles && r.clears && r.c.overlaps &&
              r.c.changed==3 && r.tiles<shifted_result[Fresh].tiles,"shift/clear assembly");
    // A thin hollow panel shifts past a stationary interior paint.
    // Neither the edge-free interior nor the interior paint is dirty.
    auto ring=[](float dx) {
      scene::DescriptionBuilder b;
      scene::View v; v.frame_size={16,9}; b.view(v);
      scene::Draw2 panel;
      panel.geometry=scene::GeometryRef::generated(scene::make_path32(
          {0,1,1,1,4,0,1,1,1,4},{{-7,-4},{7,-4},{7,4},{-7,4},
                                  {-6.94f,-3.94f},{-6.94f,3.94f},{6.94f,3.94f},{6.94f,-3.94f}}));
      panel.transform={1,0,0,1,dx,0};
      panel.entity=49;
      panel.color={1,0,0,1};
      panel.opacity=1;
      auto marker=panel;
      marker.transform={.05f,0,0,.05f,0,0};
      marker.entity=50;
      b.overlay_step({panel,marker});
      return b.finish();
    };
    auto before=ring(0), after=ring(.01f);
    Trial hollow(1080,1,4096,true,true);
    hollow.step(false,0,0,*before,get,{},get,false);
    auto local=hollow.step(true,0,0,*after,get,[&]{return before;},get,false);
    require(local[Direct].tiles && local[Direct].tiles<2000 && !local[Direct].c.overlaps,
            "old box repainted hollow interior");
    // The second base entry overwrites the first optional directory
    // but neither primary witness. Fall back to the complete old box.
    Trial tiny(1080,2,1248,false,true);
    auto first_slot=tiny.step(false,0,0,*before,get,{},get,false);
    auto second_slot=tiny.step(false,1,1,*after,get,{},get,false);
    require(first_slot[Direct].c.masks && second_slot[Direct].c.stores,"mask pressure control");
    auto evicted=tiny.step(true,0,0,*after,get,[&]{return before;},get,false);
    require(evicted[Direct].c.mask_lost && evicted[Direct].tiles==8100,"overwritten masks used");
    std::cout << "description controls passed\n";
  }
}
void run(int argc,char** argv) {
  if (argc==2 && (!std::strcmp(argv[1],"--controls") || !std::strcmp(argv[1],"--cases"))) {
    controls(!std::strcmp(argv[1],"--cases"));
    return;
  }
  require(argc==7,"HEIGHT commands|pixels FIRST COUNT ORIGINAL EDIT");
  int h=std::stoi(argv[1]), first=std::stoi(argv[3]), count=std::stoi(argv[4]);
  std::string mode=argv[2];
  require((h==1080 || h==2160) && (mode=="commands" || mode=="pixels"),"mode");
  auto original=std::make_unique<Source>(argv[5]);
  if (!count) count=int(original->opened->duration())-first;
  require(first>=0 && count>0 && int64_t(first)+count<=original->opened->duration(),"original range");
  auto option=std::getenv("PQ_ROW_SUPPORT");
  Trial trial(h,count,4194304,mode=="pixels",option && !std::strcmp(option,"1"));
  heading();
  for (int i=0;i<count;++i) {
    auto f=original->describe(first+i);
    trial.step(false,i,first+i,*f,original->get(),{},{});
  }
  original.reset();  // all producer-side original pins dropped
  Source current(argv[6]), control(argv[5]);  // second only for f48 and verification
  require(int64_t(first)+count<=current.opened->duration(),"edit range");
  for (int i=0;i<count;++i) {
    auto f=current.describe(first+i);
    trial.step(true,i,first+i,*f,current.get(),[&]{return control.describe(first+i);},control.get());
  }
}
}  // namespace palladion::pq

int main(int argc,char** argv) try {
  palladion::pq::run(argc,argv);
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
