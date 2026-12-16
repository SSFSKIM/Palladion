// Private fixed-camera CPU model. Geometry based on the W-3d Movers test.
#include "projection.h"
#include <tuple>

constexpr int K=8, band=16;
struct Hit {
    float z;
    U f;
    int draw;
    bool operator<(Hit b) const { return tie(z,draw,f)>tie(b.z,b.draw,b.f); }
    bool opaque() const { return draw<5; }
};
using Lane=vector<Hit>;
using Lists=vector<array<Lane,4>>;
struct Terms {
    array<float,4> rgba{};
    int front=0;
    float depth=0;
    bool operator==(const Terms&) const=default;
};
using Pixel=array<Terms,4>;
struct State {
    array<float,4> sum{};
    int opening=0,step=0;
    void add(const Pixel& p){
        if(!step) opening=p[0].front;
        for(const auto& term:p) for(int c=0;c<4;c++) sum[c]+=term.rgba[c]*(.25f/K);
        step++;
    }
    bool operator==(const State&) const=default;
};
struct Costs {
    I calls=0,raw=0,visible=0,staticLayers=0,compares=0;
    void show(const char* label) const {
        cout<<label<<" pixels "<<calls<<" visited "<<raw<<" visible "<<visible
            <<" fixed "<<staticLayers<<" orderTests "<<compares<<endl;
    }
};
struct Stats {
    Costs fresh,merge,lazy;
    I fixed=0,moving=0,before=0,discarded=0,fixedCompares=0,moveCompares=0;
    I tickets=0,groups=0,onlyStatic=0,gaps=0,later=0,wrongLast=0,wrongSticky=0;
    I fixedSlots=0,spans=0,segments=0;
    array<I,K> byStep{},beforeByStep{},movingByStep{},activeTiles{};
    void show() const {
        cout<<"fixedHits "<<fixed<<" movingHits "<<moving<<" spans "<<spans<<" faceBands "<<segments
            <<" fixedSort "<<fixedCompares<<" movingSort "<<moveCompares
            <<" hiddenByStatic "<<discarded<<" retainedFixed "<<fixedSlots
            <<" peakMovers "<<*max_element(movingByStep.begin(),movingByStep.end())<<endl;
        cout<<"tickets "<<tickets<<" peakTickets "<<*max_element(byStep.begin(),byStep.end())
            <<" ticketsBeforeStaticDepth "<<before<<" peakRawTickets "<<*max_element(beforeByStep.begin(),beforeByStep.end())
            <<" active8x8 "<<accumulate(activeTiles.begin(),activeTiles.end(),I{})<<" maskWords "<<groups
            <<" staticOnly "<<onlyStatic<<" gaps "<<gaps<<" catchup "<<later
            <<" wrongLast "<<wrongLast<<" wrongSticky "<<wrongSticky<<endl;
        fresh.show("fresh"); merge.show("stream"); lazy.show("defer");
    }
};
struct Plan {
    vector<vector<U>> bins[K+1];
    explicit Plan(const Scene& sc) {
        for(auto& row:bins) row.resize((sc.height+band-1)/band);
        for(U id=0;id<sc.faces.size();id++){
            bool live=sc.materials[sc.faces[id].draw].dynamic;
            for(int t=live?0:K;t<(live?K:K+1);t++){
                auto tri=sc.triangle(id,t%K);
                I lo=sc.height,hi=-1;
                for(auto p:tri){ lo=min(lo,down(p.y,unit)); hi=max(hi,down(p.y,unit)); }
                lo=max(I{},lo); hi=min(I(sc.height-1),hi);
                if(lo<=hi) for(I i=lo/band;i<=hi/band;i++) bins[t][i].push_back(id);
            }
        }
    }
};
void raster(const Scene& sc,const Plan& plan,int start,int end,int t,Lists& out,Stats& w,
            const Lists* fixed=nullptr,vector<U>* words=nullptr){
    for(U id:plan.bins[t][start/band]){
        ++w.segments;
        auto tri=sc.triangle(id,t%K);
        I lo=end,hi=start-1;
        for(auto p:tri){ lo=min(lo,down(p.y,unit)); hi=max(hi,down(p.y,unit)); }
        I area=edge(tri[0],tri[1],tri[2]);
        for(int y=max(I(start),lo);y<=min(I(end-1),hi);y++) for(int k=0;k<4;k++){
            auto [l,r]=scan(tri,y,k,sc.width);
            if(l<r) ++w.spans;
            for(int x=l;x<r;x++){
                P p{x*unit+dx[k],y*unit+dy[k],0};
                double z=0;
                for(int i=0;i<3;i++) z+=tri[i].iz*edge(tri[(i+1)%3],tri[(i+2)%3],p);
                int i=(y-start)*sc.width+x;
                Hit h{float(z/area),id,sc.faces[id].draw};
                out[i][k].push_back(h);
                if(fixed){
                    const auto& a=(*fixed)[i][k];
                    if(a.empty() || !a.back().opaque() || h<a.back()) (*words)[i/32]|=1u<<(i%32);
                }
                ++(t==K?w.fixed:w.moving);
            }
        }
    }
}
// Diagnostic per-sample colour with draw alpha and depth modulation. No
// extrapolation from a neighbour or the opening; fold in canonical order.
void under(Terms& o,float& trans,Hit h,const Scene& sc,Costs& cost){
    auto& m=sc.materials[h.draw];
    if(!o.front) o.front=h.draw+1;
    float weight=trans*m.base[3];
    for(int i=0;i<3;i++) o.rgba[i]+=weight*m.base[i]*(1+h.z);
    o.rgba[3]+=weight;
    trans*=1-m.base[3];
    if(h.opaque()) o.depth=h.z;
    ++cost.visible;
    cost.staticLayers+=!m.dynamic;
}
using Sample=array<Lane,4>;
Pixel fresh(const Scene& sc,const Sample& a,const Sample& b,Costs& cost) {
    ++cost.calls;
    Pixel p;
    Lane all;
    for(int k=0;k<4;k++){
        all=a[k];
        all.insert(all.end(),b[k].begin(),b[k].end());
        cost.raw+=all.size();
        sort(all.begin(),all.end(),[&](Hit x,Hit y){ ++cost.compares;return x<y; });
        float trans=1;
        for(auto h:all) {
            under(p[k],trans,h,sc,cost);
            if(h.opaque()) break;
        }
    }
    return p;
}
Pixel resolve(const Scene& sc,const Sample& a,const Sample& b,Costs& cost){
    ++cost.calls;
    Pixel p;
    for(int k=0;k<4;k++){
        float tr=1;
        size_t i=0,j=0;
        while(i<a[k].size() || j<b[k].size()){
            ++cost.raw;
            if(i<a[k].size() && j<b[k].size()) ++cost.compares;
            bool fromA=j==b[k].size() || (i<a[k].size() && a[k][i]<b[k][j]);
            auto hit=fromA?a[k][i++]:b[k][j++];
            under(p[k],tr,hit,sc,cost);
            if(hit.opaque()) break;
        }
    }
    return p;
}
#include "route.h"

void check(int width,int frame,bool frozen=false){
    Scene sc(width,frame,frozen);
    Plan plan(sc);
    Stats w;
    Routes coarse(sc,frame,frozen,1024),fine(sc,frame,frozen,16);
    Costs tiled;
    I rawTiles=0;
    const Sample empty{};
    for(int start=0;start<sc.height;start+=band){
        int end=min(sc.height,start+band),n=(end-start)*width;
        Lists all(n),fixed;
        raster(sc,plan,start,end,K,all,w);
        fixed=all;
        vector<State> direct(n),deferred(n);
        vector<State> tileState(n);
        array<vector<State>,2> routed{vector<State>(n),vector<State>(n)};
        vector<array<Pixel,K>> truth(n);
        vector<bool> ever(n);
        for(auto& px:fixed) for(auto& a:px){
            sort(a.begin(),a.end(),[&](Hit x,Hit y){ ++w.fixedCompares; return x<y; });
            for(size_t i=0;i<a.size();i++) if(a[i].opaque()){ a.resize(i+1);break; }
            w.fixedSlots+=a.size();
        }
        // A gap is a run of consecutive steps with no admitted mover at
        // this pixel. Resolve static once, repeat exact additions in order.
        auto close=[&](int i,int to){
            State& s=deferred[i];
            if(s.step==to) return;
            assert(s.step<to);
            ++w.gaps;
            w.later+=s.step!=0;
            auto p=resolve(sc,fixed[i],empty,w.lazy);
            do {
                assert(p==truth[i][s.step]);
                s.add(p);
            } while(s.step<to);
        };
        for(int t=0;t<K;t++){
            Lists live(n);
            vector<U> bits((n+31)/32);
            raster(sc,plan,start,end,t,live,w,&fixed,&bits);
            w.groups+=bits.size();
            vector<U> queue;
            vector<bool> tiles(((end-start+7)/8)*((width+7)/8));
            vector<bool> rawMap(tiles.size());
            for(int i=0;i<n;i++){
                auto& pixel=live[i];
                auto& ref=truth[i][t];
                ref=fresh(sc,all[i],pixel,w.fresh);
                direct[i].add(ref);
                bool dirty=false,raw=false;
                for(int k=0;k<4;k++){
                    auto& moves=pixel[k];
                    raw|=!moves.empty();
                    const auto& a=fixed[i][k];
                    if(!a.empty() && a.back().opaque()){
                        w.discarded+=erase_if(moves,[&](Hit h){ return a.back()<h; });
                    }
                    dirty|=!moves.empty();
                    sort(moves.begin(),moves.end(),[&](Hit x,Hit y){ ++w.moveCompares;return x<y; });
                    w.movingByStep[t]+=moves.size();
                }
                w.before+=raw;
                w.beforeByStep[t]+=raw;
                int b=(i/width/8)*sc.cols+(i%width)/8;
                int key=start/8*sc.cols+b;
                if(raw) rawMap[b]=true;
                int arm=0;
                for(Routes* r:{&coarse,&fine}){
                    bool active=r->tiles[key];
                    assert(!raw || active);
                    auto& state=routed[arm++][i];
                    if(active){
                        if(!t){
                            for(auto& l:fixed[i]) r->slots+=l.size();
                            r->stored++;
                        }
                        state.add(resolve(sc,fixed[i],pixel,r->work));
                    } else if(!t){
                        auto p=resolve(sc,fixed[i],empty,r->work);
                        for(int j=0;j<K;j++) state.add(p);
                    }
                    if(!active) assert(ref==truth[i][0]);
                }
                assert(resolve(sc,fixed[i],pixel,w.merge)==ref);
                assert(dirty==bool(bits[i/32]&(1u<<(i%32))));
                if(dirty){
                    ever[i]=true;
                    tiles[(i/width/8)*((width+7)/8)+(i%width)/8]=true;
                } else if(t && truth[i][t-1]!=ref) ++w.wrongSticky;
            }
            rawTiles+=count(rawMap.begin(),rawMap.end(),true);
            for(int i=0;i<n;i++){
                auto& state=tileState[i];
                bool wake=rawMap[(i/width/8)*sc.cols+(i%width)/8];
                if(!wake && t+1!=K) continue;
                int until=wake?t:K;
                if(state.step<until){
                    auto p=resolve(sc,fixed[i],empty,tiled);
                    do {
                        assert(p==truth[i][state.step]);
                        state.add(p);
                    } while(state.step<until);
                }
                if(wake) state.add(resolve(sc,fixed[i],live[i],tiled));
            }
            for(U j=0;j<bits.size();j++)
                for(U b=bits[j];b;b&=b-1) queue.push_back(32*j+countr_zero(b));
            w.tickets+=queue.size();
            w.byStep[t]+=queue.size();
            w.activeTiles[t]+=count(tiles.begin(),tiles.end(),true);
            for(int i:queue){
                close(i,t);
                auto p=resolve(sc,fixed[i],live[i],w.lazy);
                assert(p==truth[i][t]);
                deferred[i].add(p);
            }
        }
        for(int i=0;i<n;i++){
            close(i,K);
            assert(deferred[i]==direct[i]);
            assert(tileState[i]==direct[i] && routed[0][i]==direct[i] && routed[1][i]==direct[i]);
            w.onlyStatic+=!ever[i];
            w.wrongLast+=direct[i].opening!=truth[i][K-1][0].front;
        }
    }
    cout<<"width "<<width<<" frame "<<frame<<" frozen "<<frozen<<" faces "<<sc.faces.size()
        <<" moving "<<sc.moving<<" clipped "<<sc.clipped<<endl;
    w.show();
    cout<<"rawTileSteps "<<rawTiles<<endl;
    tiled.show("tileGap");
    coarse.show("drawBounds");
    fine.show("patchBounds");
    assert(fine.work.calls==I(width)*sc.height+7*fine.stored);
    assert(fine.work.compares==w.merge.compares && tiled.compares==w.merge.compares);
    assert(w.lazy.calls==w.tickets+w.gaps && w.lazy.calls<=w.merge.calls);
    assert(w.lazy.compares==w.merge.compares);
    if(frozen) assert(!w.tickets && w.lazy.calls*K==w.merge.calls);
    else assert(w.tickets && w.wrongSticky && w.wrongLast);
}
int main(){
    check(320,17,true);
    for(int f:{7,17,51,83}) check(320,f);
    check(1920,17);
    cout<<"OK"<<endl;
}
