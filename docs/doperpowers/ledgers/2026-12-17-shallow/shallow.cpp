// Post-raster visibility experiment on synthetic W-3d streams.
#include "orbit.h"
#include <tuple>
struct Node{
    float z,sx,sy;
    U id,rg,ba,mask;
    float at(int s) const{
        return clamp(z+sx*(dx[s]/256.f-.5f)+sy*(dy[s]/256.f-.5f),0.f,1.f);
    }
    pair<float,float> interval() const{
        float ex=abs(sx)*.375f,ey=abs(sy)*.375f;
        return {clamp(z-ex-ey,0.f,1.f),clamp(z+ex+ey,0.f,1.f)};
    }
};
struct End{
    float z=0;
    U draw=0,colour=0;
    bool operator==(const End&) const=default;
};
struct Pixel{
    vector<Node> list;
    array<End,4> back{};
    bool depthSplit=false;
};
using List=vector<Node>;
struct Frag{
    float z;
    U id,rg,ba;
    bool operator<(Frag b) const{return tie(z,id,ba,rg)>tie(b.z,b.id,b.ba,b.rg);}
};
struct Acc{
    array<float,3> c{};
    float trans=1;
    U front=0,layers=0;
    bool operator==(const Acc&) const=default;
    // Exact dyadic toy colours; integer BA then RG priorities, positive alpha.
    void under(Frag f){
        auto a=(f.ba>>16)/256.f;
        if(!front && a>0)front=f.id;
        c[0]+=trans*((f.rg&65535)/256.f);
        c[1]+=trans*((f.rg>>16)/256.f);
        c[2]+=trans*((f.ba&65535)/256.f);
        trans*=1-a;
        layers++;
    }
    void finish(End o){
        if(!o.draw)return;
        if(!front)front=o.draw;
        for(int i=0;i<3;i++)c[i]+=trans*((o.colour>>(8*i)&255)/256.f);
    }
};
struct Work{I depths=0,pairs=0,folds=0;};
struct Counts{
    I empty=0,tail=0,shallow=0,links=0,partial=0,partialLinks=0,orderedPartial=0,divergentPartial=0;
    I full=0,allLinks=0,split=0,accepted=0,single=0,bounds=0,guards=0,fails=0,backs=0,opaqueColour=0;
    I wrongHold=0,wrongOrder=0,wrongDedupe=0;
    I waveBase=0,waveRest=0,waveTry=0,waveTight=0,waveCompact=0,wavePairBase=0,wavePairTry=0,wavePairRest=0;
    Work fresh,proof;
    void show() const{
        cout<<"empty "<<empty<<" tail "<<tail<<" shallow "<<shallow<<" links "<<links
            <<" partial "<<partial<<" partialLinks "<<partialLinks<<" commonOrderPartial "<<orderedPartial
            <<" ofWhichAccDiffers "<<divergentPartial<<" opaqueSplit "<<split<<endl;
        cout<<"full "<<full<<" fullLinks "<<allLinks<<" singleton "<<single<<" shared "<<accepted
            <<" rangePairs "<<bounds<<" guards "<<guards<<" failed "<<fails<<" backDiff "<<backs
            <<" backColourDiff "<<opaqueColour<<" wrongHold "<<wrongHold
            <<" wrongOrder "<<wrongOrder<<" wrongDedupe "<<wrongDedupe<<endl;
        for(auto a:{fresh,proof})cout<<" depth "<<a.depths<<" compare "<<a.pairs<<" fold "<<a.folds;
        cout<<endl;
        cout<<"laneIterations fresh "<<waveBase<<" residual "<<waveRest<<" directProof "<<waveTry
            <<" compactProof "<<waveCompact<<" compactResidual "<<waveTight
            <<" pairSlots fresh "<<wavePairBase<<" residual "<<wavePairRest<<" directProof "<<wavePairTry<<endl;
    }
};
// Issue proxies: an 8-pixel, 4-lane loop versus a 32-pixel trial.
// A missing lane doesn't advance a different group's loop.
struct Issue{
    int width,n=0,peak=0,comparisons=0;
    I& loops;
    I& pairs;
    Issue(int size,I& dst,I& p):width(size),loops(dst),pairs(p){}
    void flush(){
        loops+=32*peak;pairs+=32*comparisons;
        peak=n=comparisons=0;
    }
    void add(int steps,int comp){
        peak=max(peak,steps);comparisons=max(comparisons,comp);
        if(++n==width)flush();
    }
};
struct Waves {
    I discarded{};
    Issue base,rest,proof,compact,tight;
    Waves(Counts& w):base(8,w.waveBase,w.wavePairBase),rest(8,w.waveRest,w.wavePairRest),
        proof(32,w.waveTry,w.wavePairTry),compact(32,w.waveCompact,discarded),tight(8,w.waveTight,discarded){}
    void push(int len,int pairs,int proofPairs,bool trial,bool fallback){
        base.add(len,pairs);rest.add(fallback?len:0,fallback?pairs:0);
        proof.add(trial?len:0,trial?proofPairs:0);
        if(trial)compact.add(len,0);
        if(fallback)tight.add(len,0);
    }
    void finish(){compact.flush();tight.flush();base.flush();rest.flush();proof.flush();}
};
struct Sorted{
    int n=0;
    array<Frag,8> f{};
    array<int,8> slots{};
    void put(Frag v,int index,Work& w){
        int pos=0;
        for(int i=0;i<n;i++){++w.pairs;pos+=f[i]<v;}
        for(int j=n;j>pos;j--){f[j]=f[j-1];slots[j]=slots[j-1];}
        f[pos]=v;slots[pos]=index;++n;
    }
    Acc fold(Work& w) const{
        Acc a;
        for(int i=0;i<n;i++) if(!i||f[i].z!=f[i-1].z||f[i].id!=f[i-1].id){
            a.under(f[i]);++w.folds;
        }
        return a;
    }
};
Sorted sortLane(const List& a,int s,Work& w){
    Sorted l;
    for(int j=0;j<int(a.size());j++)if(a[j].mask&(1u<<s)){
        ++w.depths;
        auto r=a[j];l.put({r.at(s),r.id,r.rg,r.ba},j,w);
    }
    return l;
}
bool commonOrder(const List& a){
    for(size_t i=0;i<a.size();i++) for(size_t j=0;j<i;j++){
        auto p=a[i],q=a[j];
        Frag first{p.at(0),p.id,p.rg,p.ba},second{q.at(0),q.id,q.rg,q.ba};
        bool forward=first<second;
        for(int s=1;s<4;s++)if((p.mask&q.mask)&(1u<<s)){
            Frag x{p.at(s),p.id,p.rg,p.ba},y{q.at(s),q.id,q.rg,q.ba};
            if(forward?y<x:x<y)return false;
        }
    }
    return true;
}
bool prove(const List& a,Acc& out,Counts& w){
    Sorted l;
    for(int i=0;i<int(a.size());i++){
        auto r=a[i];
        l.put({clamp(r.z,0.f,1.f),r.id,r.rg,r.ba},i,w.proof);
    }
    if(l.n>1)w.bounds+=l.n;
    for(int j=1;j<l.n;j++){
        auto p=a[l.slots[j-1]],q=a[l.slots[j]];
        ++w.guards;
        if(p.z==q.z && p.sx==q.sx && p.sy==q.sy)continue;
        // Strict separation: the order AND coincidence relation must hold.
        if(p.interval().first<=q.interval().second)return false;
    }
    out=l.fold(w.proof);return true;
}
void check(const Pixel& p,Counts& w,Waves& wave){
    const auto& a=p.list;
    int n=a.size();
    if(!n||n>8){
        if(!n)++w.empty;else ++w.tail;
        wave.push(0,0,0,false,false);return;
    }
    ++w.shallow;w.links+=n;w.split+=p.depthSplit;
    bool full=true;
    for(auto r:a)if(r.mask!=15){full=false;++w.partialLinks;}
    array<Acc,4> gold;
    int pairPeak=0;
    bool sameAcc=true,sameLayers=true;
    for(int s=0;s<4;s++){
        I start=w.fresh.pairs;
        gold[s]=sortLane(a,s,w.fresh).fold(w.fresh);
        pairPeak=max(pairPeak,int(w.fresh.pairs-start));
        sameAcc&=gold[s]==gold[0];sameLayers&=gold[s].layers==gold[0].layers;
    }
    Acc shared;
    bool pass=false;
    if(full){
        ++w.full; w.allLinks+=n; w.single+=n==1;
        pass=prove(a,shared,w);
        w.accepted+=pass; w.fails+=!pass;
        w.wrongOrder+=!sameAcc;
        if(!sameLayers && commonOrder(a))++w.wrongDedupe;
    } else{
        ++w.partial;
        if(commonOrder(a)){
            ++w.orderedPartial;
            w.divergentPartial+=!sameAcc;
        }
    }
    bool diff=false,diffColour=false,hold=false;
    auto held=gold[0];held.finish(p.back[0]);
    for(int s=0;s<4;s++){
        auto trial=pass?shared:sortLane(a,s,w.proof).fold(w.proof);
        assert(trial==gold[s]);
        trial.finish(p.back[s]);gold[s].finish(p.back[s]);
        assert(trial==gold[s]);
        diff|=p.back[s]!=p.back[0];
        diffColour|=p.back[s].colour!=p.back[0].colour;
        hold|=held!=trial;
    }
    if(pass){w.backs+=diff;w.opaqueColour+=diffColour;w.wrongHold+=hold;}
    wave.push(n,pairPeak,n*(n-1)/2,full,!pass);
}
#include "schedule.h"
#ifdef LINK_STUDY
namespace links { void consume(const vector<Pixel>&); }
#endif
void pose(int width,double frame,Counts& w,Waves& wave,Routes& routes){
#ifdef LINK_STUDY
    (void)w; (void)wave;
#endif
    Scene sc(width,frame,true);
    constexpr int H=32;
    vector<vector<U>> bands((sc.height+H-1)/H);
    for(U f=0;f<sc.faces.size();f++){
        I lo=sc.height,hi=-1;
        for(auto p:sc.triangle(f,0)){
            lo=min(lo,down(p.y,unit)); hi=max(hi,down(p.y,unit));
        }
        lo=max(I(0),lo);hi=min(I(sc.height-1),hi);
        if(lo<=hi)for(I j=lo/H;j<=hi/H;j++)bands[j].push_back(f);
    }
    for(int row=0;row<sc.height;row+=H){
        int end=min(row+H,sc.height);
        vector<Pixel> stripe((end-row)*width);
        // Opaque mesh draws precede all translucent draws in the source.
        for(U f:bands[row/H]){
            Tri t=sc.triangle(f,0);
            I d=edge(t[0],t[1],t[2]);
            if(!d)continue;
            U id=sc.faces[f].draw+1;
            auto z=[&](I x,I y){
                double iz=0;
                for(int i=0;i<3;i++)iz+=edge(t[(i+1)%3],t[(i+2)%3],{x,y,0})*t[i].iz;
                return .1*iz/d;
            };
            float sx=z(unit,0)-z(0,0),sy=z(0,unit)-z(0,0);
            I top=end,bot=row-1;
            for(auto p:t){top=min(top,down(p.y,unit));bot=max(bot,down(p.y,unit));}
            for(int y=max(I(row),top);y<=min(I(end-1),bot);y++){
                Range in[4];
                int l=width,h=0;
                for(int s=0;s<4;s++){
                    in[s]=scan(t,y,s,width);
                    if(in[s].l<in[s].r){ l=min(l,in[s].l); h=max(h,in[s].r); }
                }
                for(int x=l;x<h;x++){
                    auto& p=stripe[(y-row)*width+x];
                    U mask=0;
                    for(int s=0;s<4;s++)if(in[s].l<=x&&x<in[s].r)mask|=1u<<s;
                    if(!mask)continue;
                    U colour=f*2654435761u;
                    Node r{float(z(x*unit+128,y*unit+128)),sx,sy,id,
                        colour&0x007f007fu,(128u<<16)|((colour>>9)&127u),mask};
#ifdef RELIGHT_ORDER
#ifdef ADDRESS_STUDY
                    r.ba=(f<<7)|(r.ba&127); // keep the face ordinal beside diagnostic blue
#endif
                    p.list.push_back(r); // d8f20726a: every mesh is translucent
#else
                    for(int s=0;s<4;s++)if(mask&(1u<<s)){
                        auto& o=p.back[s];
                        auto depth=r.at(s);
                        if(id<=5){
                            if(depth>=o.z)o={depth,id,colour};
                        } else if(o.draw && (depth<o.z || (depth==o.z && id<=o.draw)))r.mask&=~(1u<<s);
                    }
                    if(id>5){
                        if(mask==15 && r.mask && r.mask!=15)p.depthSplit=true;
                        if(r.mask)p.list.push_back(r);
                    }
#endif
                }
            }
        }
#ifdef LINK_STUDY
        links::consume(stripe);
#else
        for(auto& p:stripe)check(p,w,wave);
        routes.stripe(stripe,width,row);
#endif
    }
    routes.pose();
}
void cases(){
    Counts w;
    Waves wave(w);
    Pixel p;
    Node a{.5f,0,0,1,47,128u<<16,15},b=a;
    b.rg=49;
    // Same ID and same total order, but only lane zero is coincident.
    b.z+=.375f/16; b.sy=1.f/16;
    p.list={a,b};
    assert(commonOrder(p.list));
    check(p,w,wave);
    assert(w.wrongDedupe==1 && w.fails==1);
    b=a;b.rg=50;b.sx=1.f/32;
    p.list={a,b};
    assert(!commonOrder(p.list));
    check(p,w,wave);
    b=a;b.rg=50;
    p.list={a,b};p.back[2]={.4f,3,0x473819};
    check(p,w,wave);
    assert(w.accepted==1 && w.wrongHold==1);
    p.list[1].mask=2;
    check(p,w,wave);
    assert(w.divergentPartial==1);
    wave.finish();
    cout<<"controls"<<endl;w.show();
}
#ifndef LINK_STUDY
int main(){
    cases();
    for(auto [width,frame,steps]:vector<array<int,3>>{{320,7,1},{320,51,8},{1920,51,8},{3840,51,1}}){
        Counts w;
        Waves wave(w);
        Routes routes;
        for(int k=0;k<steps;k++)pose(width,frame+.5*k/8,w,wave,routes);
        wave.finish();
        cout<<"width "<<width<<" f "<<frame<<" steps "<<steps<<endl;
        w.show();
        routes.show(w);
        assert(w.empty+w.shallow+w.tail==I(width)*(width*9/16)*steps);
        assert(w.fresh.folds>=w.proof.folds && w.accepted && w.partial);
    }
    cout<<"OK"<<endl;
}
#endif
