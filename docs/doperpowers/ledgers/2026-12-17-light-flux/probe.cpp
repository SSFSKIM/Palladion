// Standalone untimed CPU diagnostic; no production light, keys or renderer.
#include <optional>
#include <bit>
#include "integral.h"
constexpr int frames=12,N=15,reps=32;
V receiver(int i) {return {2.09+.25*(i%5),-.46+.46*(i/5),0};}
Mesh frame(int f,bool grid,int shift=0,bool finish=true) {
    Mesh world;
    double t=f/(frames-1.);
    for(auto face:mesh({true,180+55*t},true)) {
        V d{.49-.91*t,.22*t,2.62};
        world.t.push_back({face.a.p+d,face.b.p+d,face.c.p+d});
    }
    if(grid) for(int b:{0,1}) {
        double angle=b?1.51:.043;
        V n{cos(angle),sin(angle),0},v{-n.y,n.x,0};
        for(int j=-15;j<=15;j++)
            world.quad(V{1.6,0,1.65+.72*b}+n*(.148*j+.074*(t+shift/(frames-1.)))-v*3,n*.023,v*6);
    }
    if(finish)world.finish();
    return world;
}
#include "checks.h"

struct Stat {
    vector<double> a;
    void add(double x){assert(isfinite(x));a.push_back(x);}
    double rms()const{return sqrt(inner_product(a.begin(),a.end(),a.begin(),0.)/a.size());}
    double avg()const{return accumulate(a.begin(),a.end(),0.)/a.size();}
    double pct(double p)const{auto b=a;sort(b.begin(),b.end());return b[ceil(b.size()*p)-1];}
};
V lit(V rgb,V hue){return {rgb.x*hue.x,rgb.y*hue.y,rgb.z*hue.z};}
V packed(V a){return each(Film{a,1}.code(),[](double x){return floor(x+.5);});}
bool same(V a,V b){return bit_cast<array<uint64_t,3>>(a)==bit_cast<array<uint64_t,3>>(b);}
struct Scores {
    Stat rgb,code,delta,reveal,neg;
    V prev[N][reps]{};
    void record(V value,V ref,int i,int r,bool kept,bool fresh) {
        auto e=packed(value)-packed(ref);
        rgb.add(norm(value-ref));code.add(norm(e));
        neg.add(min({value.x,value.y,value.z})<0);
        if(kept)delta.add(norm(e-prev[i][r]));
        if(fresh)reveal.add(norm(e));
        prev[i][r]=e;
    }
    void print(string name)const{
        auto rms=[](auto& x){return x.a.empty()?-1.:x.rms();};
        cout<<name<<" "<<rgb.rms()<<" "<<code.rms()<<" "<<code.pct(.99)<<" "<<code.pct(1)
            <<" "<<rms(delta)<<" "<<rms(reveal)<<" "<<neg.avg()<<"\n";
    }
};
enum Method {RefDelta,Point64,Point16,Analytic,Residual,Count};
struct Survey {
    vector<Stat> terms=vector<Stat>(18);
    void add(Meter m,double scale=1) {
        int i=0;
        for(long x:{m.candidates,m.signs,m.lines,m.pairs,m.slabs,m.visits,m.sorts,m.cells,
                    m.lookups,m.angles,m.brdf,long(m.ray.boxes),long(m.ray.tris),m.scratch,
                    m.faces,m.insertions,m.edgeKeys,m.filtered})
            terms[i++].add(x/scale);
    }
    void print(string name)const{
        cout<<name;
        for(auto& x:terms)cout<<" "<<x.avg()<<"/"<<x.pct(.99);
        cout<<"\n";
    }
};
struct Cache {
    // A slot for a prescribed receiver in a specific immutable frame;
    // only the revisited, same-geometry version may read it. No neighbour reuse.
    optional<vector<Trap>> piece;
};
void run(bool grid) {
    cout<<"\n"<<(grid?"mesh+grid":"mesh")<<" frames "<<frames<<" sites "<<N<<" reps "<<reps<<"\n";
    Survey setup,find,coldMiss,point,resid,primary;
    array<array<Scores,Count>,2> scores;
    array<Stat,2> energy,areas;
    Cache history[frames][N];
    long payload=0,allocated=0,hit=0,miss=0,verified=0,peak=0,partial=0;
    int reveal[2]{},present[2]{},missFrames=0;
    for(int edit:{0,1}) {
        bool prev[N]{};
        for(int f=0;f<frames;f++) {
            auto world=frame(f,grid);
            Meter start;
            Patch patch(world,receiver(0),receiver(N-1),start);
            if(!edit)setup.add(start);
            bool rebuild=false;
            for(int i=0;i<N;i++) {
                V p=receiver(i);
                double t=f/(frames-1.);
                V eye{(edit?5.6:4.48)+.16*t,-.22+.42*t,H};
                Meter prim;
                bool visible=!world.blocked(p,eye-p,prim.ray);
                primary.add(prim);
                bool kept=prev[i]&&visible,fresh=f&&!prev[i]&&visible;
                prev[i]=visible;
                if(!visible)continue;
                present[edit]++;
                reveal[edit]+=fresh;
                Site site{p,unit(eye-p),edit?V{.10,.16,.27}:V{.016,.024,.038},edit?.065:.024};
                V hue=edit?V{.61,.96,1.82}:V{1.4,1.08,.87};
                Meter cost;
                auto rebuilt=solve(patch,p,cost);
                auto& slot=history[f][i].piece;
                if(!edit) {
                    find.add(cost);
                    slot=rebuilt;
                    payload+=slot->size()*sizeof(Trap);
                    allocated+=slot->capacity()*sizeof(Trap);
                } else if(slot) ++hit;
                else {++miss;rebuild=true;coldMiss.add(cost);}
                auto& traps=slot?*slot:rebuilt;
                peak=max(peak,long(traps.size()));
                double a=0;
                for(auto q:traps)a+=q.area()/sq(2*R);
                areas[edit].add(a);
                partial+=a>1e-6&&a<1-1e-6;
                auto truth=lit(reference(world,site,2048),hue);
                auto check=lit(reference(world,site,512),hue);
                energy[edit].add(norm(truth));
                auto record=[&](int id,V val,int r=0){
                    scores[edit][id].record(val,truth,i,r,kept,fresh);
                };
                record(RefDelta,check);
                Meter integ;
                auto flux=proxy(traps,site,integ);
                record(Analytic,lit(flux,hue));
                for(int r=0;r<reps;r++) {
                    unsigned seed=4*(i*reps+r);
                    Meter q,b,lc=integ;
                    auto direct=sample(world,site,nullptr,64,seed,q,false);
                    auto small=sample(world,site,nullptr,16,seed,b,false);
                    Meter checkCost;
                    assert(same(small,sample(world,site,&traps,16,seed,checkCost,false)));
                    auto corrected=flux+sample(world,site,&traps,16,seed,lc,true);
                    point.add(q);resid.add(lc);
                    record(Point64,lit(direct,hue),r);
                    record(Point16,lit(small,hue),r);
                    record(Residual,lit(corrected,hue),r);
                    if(edit&&slot) {
                        Meter tmp;
                        auto re=proxy(rebuilt,site,tmp)+sample(world,site,&rebuilt,16,seed,tmp,true);
                        assert(same(re,corrected)&&same(packed(lit(re,hue)),packed(lit(corrected,hue))));
                        ++verified;
                    }
                }
            }
            missFrames+=rebuild;
        }
        cout<<"edit="<<edit<<" visible="<<present[edit]<<" newly_visible="<<reveal[edit]
            <<" mean_visible_light="<<areas[edit].avg()<<" ref_rms="<<energy[edit].rms()<<"\n";
        cout<<"method linearRMS codeRMS code99 codeMax adjErrRMS revealRMS negativeFrac\n";
        for(int j=0;j<Count;j++)scores[edit][j].print(array<string,Count>{
            "refDelta","point64","point16","flux","flux+16"}[j]);
        cout<<flush;
    }
    cout<<"partial="<<partial<<" peak_cells="<<peak<<" hit="<<hit<<" miss="<<miss
        <<" miss_frames="<<missFrames<<" fresh_pairs="<<verified<<" payload="<<payload<<" capacity="<<allocated
        <<" directory="<<sizeof(history)<<"\n";
    cout<<"mean/p99 candidates varying projected pairs slabs lineVisits compares cells tests atan brdf boxes tris scratchB faces inserts keyCmp unculled\n";
    cout<<setprecision(2);
    setup.print("setup/frame");find.print("solve/base-visible");
    if(miss)coldMiss.print("solve/miss");
    primary.print("primary");point.print("point64");resid.print("flux+16");
    cout<<setprecision(7)<<flush;
}
#include "outline.h"
#include "oblique.h"
#include "single.h"
#include "revision.h"
#include "sparse.h"
#include "discovery.h"
#include "relay.h"
int main(int argc,char**argv) {
    if(argc!=2)return 2;
    string mode=argv[1];
    cout<<fixed<<setprecision(7);
    if(mode=="precision-relay")return relay::trial(false,false,true);
    if(mode=="precision-screen")return revision(false,false,true);
    if(mode=="precision-slit")return single::thin();
    if(mode=="skew-check"||mode=="no-warp")return skew::verify(mode=="no-warp");
    if(mode=="skew-relay")return relay::trial(false,true);
    if(mode=="skew-screen")return revision(false,true);
    if(mode=="skew-stress")return skew::stress();
    if(mode=="relay"||mode=="oneleg")return relay::trial(mode=="oneleg");
    if(mode=="discover"||mode=="anchor"||mode=="cross")return discovery(mode=="anchor",mode=="cross");
    if(mode=="revision"||mode=="omit")return revision(mode=="omit");
    if(mode=="check"||mode=="winding"||mode=="flux"||mode=="residual"){
        try{return checks(mode);}
        catch(const runtime_error& e){cerr<<e.what()<<"\n";return 1;}
    }
    if(mode!="run")return 2;
    run(false);
    run(true);
}
