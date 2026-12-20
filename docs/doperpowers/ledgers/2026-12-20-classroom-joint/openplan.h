#pragma once
// Optional private CPU arm after ribbon.h. Japanese Classroom by
// NovaZeeke, via Benedikt Bitterli (CC BY 3.0); retain staged licence.
// Lane zero at the integer opening, NOT a conservative area raster.
namespace room::openplan {
namespace md=motion_detail;
namespace detail=picks::detail;
using std::cout;
using std::vector;
using revision::Pick;

struct Build {
    picks::Bill broad;
    long degenerate=0,leaves=0,retainedLeaves=0,moved=0;
};
struct Query {
    RayBill work;
    long scanned=0,denied=0,hits=0,ties=0,edges=0,writes=0,sky=0;
    void print(const char* label)const{
        cout<<"openQuery stage="<<label<<" rays="<<work.rays<<" candidates="<<scanned
            <<" leaves="<<work.boxes<<" denied="<<denied<<" tests="<<work.tests
            <<" signs="<<3*work.tests<<" depthHits="<<hits<<" ties="<<ties
            <<" edgeHits="<<edges<<" writes="<<writes<<" sky="<<sky<<'\n';
    }
};

// At a fixed lane each ray component is monotone in x at fixed y
// and vice versa, even after rounding. Take extrema at all four
// corners. A zero-crossing component is not used to reject a subtree.
// Do not use the shutter stream's gates, sample mask or alpha here.
struct Plan {
    vector<detail::Primitive> candidates;
    size_t bytes()const{return candidates.capacity()*sizeof(detail::Primitive);}
    void build(const detail::Scene& w,const Camera& c,Pixel first,Pixel last,Build& bill){
        check(candidates.empty()&&first.first<=last.first&&first.second<=last.second,
              "invalid opening extent");
        Box hull;
        for(int x:{first.first,last.first})for(int y:{first.second,last.second})
            hull.add(md::rayAt(c,{x,y},md::lanes[0]));
        auto& b=bill.broad;
        auto visit=[&](auto&& self,int at)->void{
            const auto& node=w.tree[at];
            if(!detail::possible(node.box,c.eye,hull,b))return;
            if(node.right){self(self,at+1);self(self,node.right);return;}
            ++bill.leaves;
            size_t before=candidates.size();
            for(int j=node.begin;j<node.end;++j){
                ++b.faces;
                int id=w.indices[j];auto& t=w.triangles[id];
                if(dot2(cross(t.b-t.a,t.c-t.a))==0){++bill.degenerate;continue;}
                detail::Primitive f(t,c.eye,id,at);
                int state=f.classify(hull,b);
                if(!state){++b.rejected;continue;}
                ++b.emitted;b.full+=state==2;
                if(candidates.size()==candidates.capacity())bill.moved+=long(candidates.size());
                candidates.push_back(f);
            }
            bill.retainedLeaves+=candidates.size()!=before;
        };
        visit(visit,0);
    }

    // For a point, a leaf passing its original slab test also passes
    // every ancestor: boxes are nested, and no earlier bound was
    // tighter. Scan in DFS and original in-leaf order. Test a leaf
    // ONCE with the incumbent upon entry, not again after a write.
    Hit point(const vector<Node>& tree,V eye,V ray,Query& bill)const{
        ++bill.work.rays;
        int leaf=-1;bool admitted=false;
        Hit best{};
        for(const auto& f:candidates){
            ++bill.scanned;
            if(leaf!=f.leaf){
                ++bill.work.boxes;
                leaf=f.leaf;
                admitted=detail::entered(tree[leaf].box,eye,ray,best);
                bill.denied+=!admitted;
            }
            if(!admitted)continue;
            ++bill.work.tests;
            // index.h:nearest: same cross products (cached before
            // tests), same ordered dots, sum, division and ordinal.
            double i=dot(ray,f.edge[0]),k=dot(ray,f.edge[1]),h=dot(ray,f.edge[2]);
            if((i<0||k<0||h<0)&&(i>0||k>0||h>0))continue;
            double sum=i+k+h;
            if(sum==0)continue;
            double depth=f.numerator/sum;
            if(!(depth>=nearZ&&depth<=farZ))continue;
            ++bill.hits;
            bill.edges+=i==0||k==0||h==0;
            bill.ties+=best.face>=0&&depth==best.depth;
            if(best.face<0||depth<best.depth||(depth==best.depth&&f.id<best.face)){
                best={f.id,depth};++bill.writes;
            }
        }
        bill.sky+=best.face<0;
        return best;
    }
};

// The lifetime is scoped to the same immutable World, including its
// exact index order, and the two opening cameras of this preview.
struct Cache:ribbon::Tape {
    std::array<Plan,2> opening;
    size_t bytes()const{
        return ribbon::Tape::bytes()+sizeof(*this)-sizeof(ribbon::Tape)
               +opening[0].bytes()+opening[1].bytes();
    }
    explicit Cache(const World& w):ribbon::Tape(w){
        Build build;
        detail::Scene scene{w.triangles,w.indices,w.tree};
        for(int f=0;f<2;++f)
            opening[f].build(scene,Camera(59+f),ribbon::address(0),
                             ribbon::address(ribbon::width*ribbon::height-1),build);
        auto& b=build.broad;
        check(b.faces==build.degenerate+b.ranges&&b.ranges==b.rejected+b.emitted&&
              size_t(b.emitted)==opening[0].candidates.size()+opening[1].candidates.size(),
              "opening construction bill");
        cout<<"openBuild poses=2 corners=8 boxes="<<b.boxes<<" slabAxes="<<b.slabAxes
            <<" leaves="<<build.leaves<<" faces="<<b.faces<<" degenerate="<<build.degenerate
            <<" edgeSetups="<<b.ranges<<" signDots="<<b.signDots<<" rejected="<<b.rejected
            <<" retainedLeaves="<<build.retainedLeaves<<" retained="<<b.emitted
            <<" pose0="<<opening[0].candidates.size()<<" pose1="<<opening[1].candidates.size()
            <<" allInside="<<b.full<<" recordBytes="<<sizeof(detail::Primitive)
            <<" growthCopyBytes="<<build.moved*sizeof(detail::Primitive)
            <<" heldBytes="<<bytes()-ribbon::Tape::bytes()<<" hitBytes=0\n";
    }

    // Test hidden directions too, only after both publications. No
    // candidate, witness, pixel or miss is retained from this audit.
    void verify(const World& w)const{
        Query q;RayBill ref;
        for(int f=0;f<2;++f){
            Camera c(59+f);
            for(int i=0;i<ribbon::width*ribbon::height;++i){
                auto p=ribbon::address(i);
                auto ray=md::rayAt(c,p,md::lanes[0]);
                auto got=opening[f].point(w.tree,c.eye,ray,q);
                auto want=nearest(w,c,ray,ref);
                if(got.face!=want.face||!revision::same(got.depth,want.depth))
                    revision::Comparison::fail(p,f,0,"full crop opening ID/depth");
            }
        }
        check(q.work.rays==ref.rays&&ref.rays==2*ribbon::width*ribbon::height,"opening audit count");
        cout<<"openAuditOnly exactIDDepth="<<ref.rays<<" sky="<<q.sky
            <<" boxes="<<q.work.boxes<<" tests="<<q.work.tests
            <<" referenceBoxes="<<ref.boxes<<" referenceTests="<<ref.tests<<'\n';
    }
};

struct Refill {
    const Cache& cache;
    Query bill;
    RayBill untaped;
    std::array<Camera,2> cameras{Camera(59),Camera(60)};
    long visits=0,stockWins=0,inherited=0,inheritedSky=0,cold=0,reveals=0,logged=0;
    explicit Refill(const Cache& c):cache(c){}
    Pick solve(const World& w,Pixel p,int f,uint32_t stock,const Pick* prior,revision::RefillAudit* log){
        check(f>=0&&f<2&&p.first>=ribbon::x0&&p.first<ribbon::x0+ribbon::width&&
              p.second>=ribbon::y0&&p.second<ribbon::y0+ribbon::height&&log,"opening key or log");
        ++visits;
        auto selected=revision::refill_detail::choose(stock,prior,[&](){
            auto& c=cameras[f];
            auto ray=md::rayAt(c,p,md::lanes[0]);
            auto hit=cache.opening[f].point(w.tree,c.eye,ray,bill);
            if(prior)++reveals;else ++cold;
            log->record(p,f,hit);++logged;
            // Independent BVH control for exactly the requested rays.
            auto old=nearest(w,c,ray,untaped);
            if(hit.face!=old.face||!revision::same(hit.depth,old.depth))
                revision::Comparison::fail(p,f,0,"on-demand opening ID/depth");
            return hit;
        });
        if(stock)++stockWins;
        else if(prior&&!prior->screen){++inherited;inheritedSky+=!selected.id;}
        return selected;
    }
    void print(const char* label,long frames)const{
        check(visits==frames&&visits==stockWins+inherited+bill.work.rays&&
              bill.work.rays==cold+reveals&&logged==untaped.rays&&logged==bill.work.rays,
              "opening replay bill");
        cout<<"openRequests stage="<<label<<" visited="<<visits<<" screen="<<stockWins
            <<" inherited="<<inherited<<" inheritedSky="<<inheritedSky<<" coldQueries="<<cold
            <<" revealQueries="<<reveals<<" auditEvents="<<logged<<" workBytes="<<sizeof(*this)<<'\n';
        bill.print(label);
        cout<<"openUntaped stage="<<label<<" rays="<<untaped.rays<<" boxes="<<untaped.boxes
            <<" tests="<<untaped.tests<<" exactIDDepth="<<logged<<'\n';
    }
};

// The later leaf contains the lower ID. Co-located reversed triangles
// must both survive broad classification, including a closed edge.
inline void controls(){
    Camera c(0);
    c.eye={};c.right={1,0,0};c.up={0,-1,0};c.forward={0,0,1};c.focal=1;
    Pixel p{960,540};
    Query counts;
    auto probe=[&](vector<Triangle> triangles,Pixel site=Pixel{960,540}){
        vector<int> indices(triangles.size());
        std::iota(indices.rbegin(),indices.rend(),0);
        vector<Node> tree(3);
        tree[0].end=int(indices.size());tree[0].right=2;
        tree[1].end=1;tree[2].begin=1;tree[2].end=tree[0].end;
        for(auto& node:tree)for(int j=node.begin;j<node.end;++j){
            auto& t=triangles[indices[j]];
            node.box.add(t.a);node.box.add(t.b);node.box.add(t.c);
        }
        Plan plan;
        Build work;
        plan.build({triangles,indices,tree},c,p,{961,541},work);
        return plan.point(tree,c.eye,md::rayAt(c,site,md::lanes[0]),counts);
    };
    auto edge=[](double left){return Triangle{{left,0,1},{.625,0,1},{left,.25,1},0};};
    auto a=edge(.375),b=a;std::swap(b.b,b.c);
    auto tied=probe({a,b});
    check(tied.face==0&&revision::same(tied.depth,1.)&&counts.ties>0&&counts.edges>0,
          "lost reversed point tie");
    auto gap=probe({edge(.375+0x1p-32),edge(.375+0x1p-30)});
    check(gap.face==-1&&revision::same(gap.depth,0.)&&!revision::same(gap.depth,-0.),
          "not exact empty opening");
    constexpr double h=0x1p-24;
    Triangle tiny{{.375-h,.125-h,1},{.375+h,.125-h,1},{.375,.125+h,1},0};
    auto full=[](double z){return Triangle{{0,0,z},{4096,0,z},{0,4096,z},0};};
    check(probe({tiny,full(2)}).face==0,"lost sub-lane primitive");
    auto nearHit=probe({full(nearZ*.5),full(nearZ)});
    auto farHit=probe({full(farZ*2),full(farZ)});
    check(nearHit.face==1&&revision::same(nearHit.depth,nearZ)&&
          farHit.face==1&&revision::same(farHit.depth,farZ),"lost closed slab");
    auto outside=probe({a,b},{961,541});
    check(outside.face==-1&&revision::same(outside.depth,0.),"false crop corner");
    check(probe({full(3),full(1)}).face==1&&counts.denied>0,"missing incumbent slab rejection");
    // Exactly zero direction components use containment, not division.
    Box box;box.add({0,0,1});box.add({1,1,2});
    check(detail::entered(box,{},V{-0.,0.,1},{})&&!detail::entered(box,{2,0,0},V{-0.,0.,1},{}),
          "parallel signed-zero direction");
    cout<<"openControls reversedTie=1 closedEdge=1 gap=1 sky=1 tiny=1 slab=1 zero=1\n";
}
} // namespace room::openplan
