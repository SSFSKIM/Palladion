#pragma once
// Private CPU overlay on 43fa21563. Japanese Classroom by NovaZeeke,
// adapted by Benedikt Bitterli, CC BY 3.0. Keep the staged licence.
// Include after compact-check.h. The cache is scoped to one immutable
// World, one fixed sequence of cameras, this crop and this geometry ABI.
namespace room::ribbon {
namespace rd=joint::rank_detail;
namespace sd=joint::sparse_detail;
namespace pd=boundary::polygon_detail;
namespace co=moments::cone;
using std::vector;
using std::array;
using std::cout;
using Word=std::uint32_t;
constexpr int x0=896,y0=344,width=180,height=90,poses=16;
constexpr int lines=height*poses;
constexpr size_t maxWords=8u<<20; // explicit refusal, not truncation

inline Pixel address(size_t slot){
    check(slot<size_t(width*height),"outside preview");
    return {x0+int(slot)/height,y0+int(slot)%height};
}

// 17 bits for source ID. The 15 remaining bits carry start and length.
// For a length >128, start <=51 so its high length bit fits in unused
// start codes 180..231. No square root, endpoint table or loss of x=179.
struct Interval {int id,l,r;};
inline Word pack(int id,int l,int r){
    check(id>=0&&id<(1<<17)&&l>=0&&l<r&&r<=width,"invalid ribbon span");
    int n=r-l-1;
    return (Word(id)<<15)|Word((l+(n>>7)*width)<<7)|Word(n&127);
}
inline Interval unpack(Word x){
    int l=int((x>>7)&255),n=int(x&127)+1;
    if(l>=width){l-=width;n+=128;}
    return {int(x>>15),l,l+n};
}

// Cold geometry cannot be inferred from an occupied mask: the later
// request below reveals x=179. Two different left endpoints collapse to
// one rank. Sorting by x instead of admission order would change the head.
inline void controls(){
    long intervals=0;
    for(int r=1;r<=width;++r)for(int l=0;l<r;++l){
        auto s=unpack(pack(131071,l,r));
        check(s.id==131071&&s.l==l&&s.r==r,"interval payload changed");
        ++intervals;
    }
    auto invalid=[](int id,int l,int r){
        try{(void)pack(id,l,r);}catch(const std::runtime_error&){return true;}
        return false;
    };
    check(invalid(131072,0,width)&&invalid(1,1,1)&&invalid(1,-1,5)&&invalid(1,0,width+1),
          "interval overflow accepted");
    vector<Pixel> sites{{x0+179,y0},{x0+70,y0},{x0,y0+89}};
    rd::Traffic t;rd::Grid grid(sites,t);moments::Batch d;
    for(auto word:{pack(2,64,179),pack(3,0,180),pack(4,71,179)}){
        auto s=unpack(word);
        grid.push(s.id,y0,x0+s.l,x0+s.r,d);
    }
    int head=grid.slots.at(0).head;
    check(t.empty==1&&d.spans==2&&d.spanLength==3&&head==1&&
          grid.spans.at(head).id==3&&grid.spans.at(head).end==2&&
          grid.spans.at(head).next==0&&grid.spans.at(0).id==2&&grid.spans.at(0).end==1,
          "lost collapsed span, rightmost reveal or order");
    cout<<"ribbonControls intervals="<<intervals<<" overflow=1 holes=1 reveal=1 order=1\n";
}

// Same depth slab, camera-axis bounds and five row tests as rank.h.
// Clip only AFTER gating from the canonical endpoints. Row append order
// is BVH emission order even when distinct endpoints later share a rank.
struct Builder {
    array<vector<Word>,lines> rows;
    sd::Canonical bounds;
    size_t words=0,moved=0;
    long boxes=0,leaves=0,setup=0,attempts=0,gates=0,covered=0;
    void push(int row,int id,int left,int right){
        check(words<maxWords,"ribbon capacity");
        auto& v=rows[row];
        if(v.size()==v.capacity())moved+=v.size();
        v.push_back(pack(id,left-x0,right-x0));
        ++words;covered+=right-left;
    }
    void add(const World& w,int step){
        auto c=beam_trial::pose(step/8,step%8);
        co::Cone global(c,{0,0});
        auto meets=[](sd::Rect a){
            return std::max(a.l,x0)<std::min(a.r,x0+width)&&
                   std::max(a.t,y0)<std::min(a.b,y0+height);
        };
        auto visit=[&](auto&& self,int i)->void{
            const auto& node=w.tree[i];
            ++boxes;
            if(!meets(bounds.node(node.box,c)))return;
            if(node.right){self(self,i+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++leaves;
                int id=w.indices[j];auto& t=w.triangles[id];
                auto rect=bounds.face(t,c);
                if(!meets(rect))continue;
                V n=cross(t.b-t.a,t.c-t.a);
                double d=dot(t.a-c.eye,n);
                if(d==0||dot2(n)==0)continue;
                ++setup;
                auto mask=sd::gates(global,c.eye,t,n,d);
                for(int y=std::max(y0,rect.t);y<std::min(rect.b,y0+height);++y){
                    ++attempts;
                    int l=rect.l,r=rect.r;
                    bool keep=true;
                    for(auto& gate:mask){
                        ++gates;
                        if(!gate.restrictRow(y,l,r)){keep=false;break;}
                    }
                    if(!keep)continue;
                    l=std::max(l,x0);r=std::min(r,x0+width);
                    if(l<r)push(step*height+y-y0,id,l,r);
                }
            }
        };
        visit(visit,0);
    }
};

struct Tape {
    array<Word,lines+1> offset{};
    vector<Word> data;
    size_t bytes()const{return sizeof(*this)+data.capacity()*sizeof(Word);}
    explicit Tape(const World& w){
        Builder b;
        for(int step=0;step<poses;++step)b.add(w,step);
        data.reserve(b.words);
        size_t buffers=sizeof(b);
        for(int i=0;i<lines;++i){
            auto& row=b.rows[i];
            buffers+=row.capacity()*sizeof(Word);
            data.insert(data.end(),row.begin(),row.end());
            offset[i+1]=Word(data.size());
        }
        check(data.size()==b.words,"ribbon flatten");
        auto& a=b.bounds;
        cout<<"ribbonBuild poses="<<poses<<" boxes="<<b.boxes<<" leafTests="<<b.leaves
            <<" nodeDots="<<a.nodeDots<<" faceDots="<<a.faceDots<<" projects="<<a.projects
            <<" divisions="<<a.divisions<<" setups="<<b.setup<<" rows="<<b.attempts
            <<" gates="<<b.gates<<" spans="<<b.words<<" length="<<b.covered
            <<" growthCopyBytes="<<b.moved*sizeof(Word)<<" flattenBytes="<<b.words*sizeof(Word)
            <<" builderBytes="<<buffers<<" offsetsBytes="<<sizeof(offset)
            <<" payloadBytes="<<sizeof(offset)+b.words*sizeof(Word)<<" heldBytes="<<bytes()<<std::endl;
    }
};

// Equal-work comparator on the actual sparse request mask. Only the
// discovery front differs. The ordinary ranked path emits by triangle,
// so it requires no source-ID lookup to group identical planes.
struct Untaped {
    joint::Sparse bill;
    rd::Traffic traffic;
    long faces=0,matched=0;
    void compare(const World& w,const Camera& c,const vector<Pixel>& keys,const rd::Grid& tape){
        rd::Grid q(keys,traffic);
        auto& d=bill.query;
        ++d.poses;
        co::Cone global(c,{0,0});
        auto visit=[&](auto&& self,int i)->void{
            auto& node=w.tree[i];
            ++d.geometry.boxes;
            if(!q.intersects(bill.canonical.node(node.box,c)))return;
            if(node.right){self(self,i+1);self(self,node.right);return;}
            for(int j=node.begin;j<node.end;++j){
                ++d.geometry.leaves;
                int id=w.indices[j];size_t before=q.spans.size();
                rd::emit(c,global,w.triangles[id],id,q,bill);
                faces+=q.spans.size()!=before;
            }
        };
        visit(visit,0);
        d.peakQueue=std::max(d.peakQueue,q.payload()); // before common active list
        // Equal start lists (including order and end rank) imply equal
        // active IDs by induction through insertion and expiry. Comparing
        // storage indices instead would confuse row and triangle order.
        check(q.spans.size()==tape.spans.size()&&q.slots.size()==tape.slots.size(),"span count");
        for(size_t k=0;k<q.slots.size();++k){
            check(q.slots[k].site==tape.slots[k].site,"rank permutation");
            int a=q.slots[k].head,b=tape.slots[k].head;
            for(;a>=0&&b>=0;a=q.spans[a].next,b=tape.spans[b].next){
                ++matched;
                check(q.spans[a].id==tape.spans[b].id&&q.spans[a].end==tape.spans[b].end,
                      "ranked candidate order or extent changed");
            }
            check(a==b,"lost ranked start");
        }
    }
    void print(const char* stage)const{
        auto& d=bill.query;auto& a=bill.canonical;auto& t=traffic;
        check(matched==d.spans,"untaped comparison incomplete");
        cout<<"ribbonUntaped stage="<<stage<<" poses="<<d.poses<<" sites="<<t.inputs
            <<" boxes="<<d.geometry.boxes<<" leafTests="<<d.geometry.leaves
            <<" nodeDots="<<a.nodeDots<<" faceDots="<<a.faceDots<<" projects="<<a.projects
            <<" divisions="<<a.divisions<<" setups="<<d.setups<<" rows="<<d.rows
            <<" gates="<<d.gates<<" tileLookups="<<t.tileLookups<<" visitedRows="<<t.rowVisits
            <<" rankCalls="<<t.rankCalls<<" popcounts="<<t.popcounts<<" spans="<<d.spans
            <<" length="<<d.spanLength<<" planes="<<faces<<" peakBeforeActive="<<d.peakQueue<<'\n';
    }
};

// Post-hoc only. How often are at least four adjacent requests made
// with unchanged candidate membership and a single strict winner?
// Neither these observations nor any future request drive the replay.
struct Runs {
    long groups=0,starts=0,longSites=0,constantSites=0,constantIDs=0;
    int size=0,owner=-2,last=-2;
    long count=0;
    void close(){
        if(size>=4){
            longSites+=size;
            if(owner>=0){constantSites+=size;constantIDs+=size*count;}
        }
        size=0;
    }
    void add(int x,bool changed,long ids,const boundary::Cell& dst){
        int face=dst.uniform?dst.cut.whole.at(0).face:-2;
        if(changed||x!=last+1)close();
        if(!size){++groups;starts+=ids;count=ids;owner=face;}
        else if(owner!=face)owner=-2;
        last=x;++size;
    }
};

struct Trial {
    const Tape& tape;
    joint::Ranked replay;
    Untaped reference;
    Runs runs;
    pd::Select select;
    pd::Cost cost;
    pd::Audit audit;
    vector<int> lookup;
    long scans=0,readRows=0,words=0,disjoint=0,peakMap=0,peakPieces=0;
    explicit Trial(const Tape& t):tape(t){}

    void read(const World& w,const Camera& c,int step,rd::Grid& q,pd::Select::Pool& pool){
        if(lookup.empty())lookup.assign(w.triangles.size(),-1);
        auto& d=replay.bill.query;
        co::Cone global(c,{0,0});
        for(int y=q.t;y<q.b;y=q.next[y+1]){
            ++readRows;
            int row=step*height+y-y0;
            Word end=tape.offset[row+1];
            for(Word j=tape.offset[row];j<end;++j){
                auto [id,l,r]=unpack(tape.data[j]);
                ++words;
                if(x0+r<=q.row[y].l||x0+l>=q.row[y].r){++disjoint;continue;}
                q.push(id,y,std::max(x0+l,q.l),std::min(x0+r,q.r),d);
                if(q.spans.size()==pool.index.size())continue;
                int& slot=lookup[id];
                if(slot<0){
                    slot=int(pool.faces.size());
                    pool.cache(c,global,w.triangles[id],id,q.spans.size());
                }else pool.index.push_back(slot);
            }
        }
        for(auto& f:pool.faces)lookup[f.id]=-1;
    }

    vector<boundary::Cell> solve(const World& w,const Camera& c,int step,const vector<Pixel>& sites,
                                 const vector<joint::Input>& rows,const vector<bool>& hard){
        check(step>=0&&step<poses&&c.frame==beam_trial::pose(step/8,step%8).frame&&
              sites.size()==rows.size()&&hard.size()==sites.size(),"wrong pose or request");
        vector<boundary::Cell> out(sites.size());
        vector<Pixel> keys;
        vector<int> back;
        for(size_t i=0;i<sites.size();++i){
            ++scans;
            if(rows[i].screen.a==1)continue;
            check(!rows[i].cut&&rows[i].line.x==0&&rows[i].line.y==0&&rows[i].line.b<0,
                  "unexpected reduced line");
            keys.push_back(sites[i]);back.push_back(int(i));
        }
        auto& d=replay.bill.query;auto& s=replay.bill.work;
        long storage=long(out.capacity()*sizeof(boundary::Cell)),polys=0;
        s.outBytes=std::max(s.outBytes,storage);
        if(keys.empty())return out;
        peakMap=std::max(peakMap,long(keys.capacity()*sizeof(Pixel)+back.capacity()*sizeof(int)));
        rd::Grid q(keys,replay.traffic);
        ++d.poses;d.slots+=long(keys.size());
        pd::Select::Pool pool;
        read(w,c,step,q,pool);
        vector<sd::Raw> eager; // only for verification
        for(int y=q.t;y<q.b;y=q.next[y+1]){
            q.active.clear();
            for(int k=q.row[y].first;k<q.row[y].last;++k){
                size_t n=0;
                for(int z:q.active){
                    ++d.activeTests;
                    if(q.spans[z].end>k)q.active[n++]=z;
                }
                bool expired=n!=q.active.size();
                q.active.resize(n);
                auto& slot=q.slots[k];
                for(int z=slot.head;z>=0;z=q.spans[z].next)q.active.push_back(z);
                d.peakActive=std::max(d.peakActive,long(q.active.size()));
                ++d.geometry.pixels;
                s.setups+=long(q.active.size()); // depth setup only, not three edge planes
                int i=back[slot.site];
                co::Cone local(c,sites[i]);
                bool early=select.solve(pool,q,local.origin,hard[i]);
                auto& dst=out[i];
                if(hard[i]){
                    pd::retain(pool.material,dst,s,cost);
                    polys+=long(dst.pieces.capacity()*sizeof(boundary::Piece));
                    for(auto& p:dst.pieces)polys+=long(p.polygon.capacity()*sizeof(boundary::P));
                    audit.compare(dst);
                }else dst.cut=sd::collect(pool.material,rows[i].line,s,dst.uniform);
                auto& cut=dst.cut;
                storage+=long((cut.whole.capacity()+cut.in.capacity()+cut.out.capacity())*sizeof(moments::Part));

                // No result selection by the comparator. On escalation
                // compare all ordered clip inputs; otherwise compare the
                // actual output cut with original eager setup + reduction.
                eager.clear();
                for(int z:q.active){
                    int id=q.spans[z].id;
                    eager.push_back(sd::setup(local,c.eye,w.triangles[id],id));
                }
                if(early){
                    sd::Stats extra;bool proved=false;
                    auto exact=sd::collect(eager,rows[i].line,extra,proved);
                    check(proved&&dst.uniform&&joint::sameCut(exact,cut),"ribbon early decision");
                }
                select.audit(pool,early,eager,rows[i].line,dst);
                runs.add(sites[i].first,expired||slot.head>=0,long(q.active.size()),dst);
            }
            runs.close();
        }
        select.finish(pool);
        d.peakQueue=std::max(d.peakQueue,q.payload());
        s.rawBytes=std::max(s.rawBytes,long(pool.material.capacity()*sizeof(sd::Raw)));
        s.outBytes=std::max(s.outBytes,storage+polys);
        peakPieces=std::max(peakPieces,polys);
        reference.compare(w,c,keys,q); // after all candidates for this pose
        return out;
    }

    void print(const char* stage,long total)const{
        auto& d=replay.bill.query;auto& s=replay.bill.work;
        check(scans==total&&reference.faces==select.planes&&reference.matched==d.spans&&
              reference.bill.query.spanLength==d.spanLength&&cost.emitted==audit.pieces&&
              words==disjoint+replay.traffic.spatialSpans&&readRows==replay.traffic.nonempty,
              "ribbon work identity");
        reference.print(stage);
        cout<<"ribbonRead stage="<<stage<<" scans="<<scans<<" rows="<<readRows
            <<" offsetReads="<<2*readRows<<" decode="<<words<<" spanReadBytes="<<words*sizeof(Word)
            <<" outsideRow="<<disjoint<<" lookupInit="<<lookup.size()<<" lookups="<<d.spans
            <<" resets="<<select.planes<<" lookupBytes="<<lookup.capacity()*sizeof(int)
            <<" peakMap="<<peakMap<<" peakPolygons="<<peakPieces<<" hard="<<cost.requests
            <<" pieces="<<cost.emitted<<" vertices="<<cost.vertices<<" turns="<<cost.turns<<'\n';
        replay.print();select.print(d.geometry.pixels,s.setups,d.spans,s.proof,cost.proved);
        cout<<"ribbonAuditOnly stage="<<stage<<" orderedSpans="<<reference.matched
            <<" eagerSetups="<<select.ids<<" sites="<<select.checked<<" fans="<<audit.fans
            <<" activeGroups="<<runs.groups<<" groupStartIDs="<<runs.starts
            <<" adjacent4Sites="<<runs.longSites<<" sameProof4Sites="<<runs.constantSites
            <<" sameProof4IDs="<<runs.constantIDs
            <<" polygonMassL1="<<audit.areaL1<<" firstL1="<<audit.firstL1<<'\n';
    }
};
} // namespace room::ribbon
