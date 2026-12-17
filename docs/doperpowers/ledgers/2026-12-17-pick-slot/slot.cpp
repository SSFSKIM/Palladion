// A held 3D visibility ordinal is not a held entity. Private CPU pricing.
#include "fold.h"
namespace links {
// The immutable experiment is identified by exact inputs, not by its
// rendered image. The synthetic tests vary layout and contents separately.
struct Source {
    U width, height, frame, meshes;
    vector<U> subcounts;
    U contents=0, kernel=0, opening=0;
    bool operator==(const Source&) const=default;
    U slots()const{
        assert(meshes+subcounts.size()<=65535);
        I n=meshes;
        for(auto m:subcounts){assert(m<=65535);n+=m;}
        assert(n<UINT32_MAX);return U(n);
    }
    U code(U winner)const{
        if(winner==nil)return 0;
        U d=winner>>16,j=winner&65535;
        if(d<meshes){assert(!j);return d+1;}
        d-=meshes;
        assert(d<subcounts.size() && j<subcounts[d]);
        // A production writer has meta.z, the base, in its draw record.
        return accumulate(subcounts.begin(),subcounts.begin()+d,meshes)+j+1;
    }
};
// One group owns eight horizontal pixels, including padding at right.
// First stores every word, with zeros for deferred fields. Tail ORs
// disjoint nonzero fields after that phase; 32-bit fields just store.
struct Plane {
    U bits,per,mask,pitch;
    vector<U> words;
    I orOps=0,contended=0,patches=0;
    explicit Plane(const Source& src){
        U n=src.slots();
        bits=n<=15?4:n<=255?8:n<=65535?16:32;
        per=32/bits;mask=UINT32_MAX>>(32-bits);
        pitch=((src.width+7)/8)*(8/per);
        words.resize(I(pitch)*src.height);
    }
    void group(U x,U y,array<U,8> codes,U delayed){
        assert(x%8==0);
        for(U j=0;j<8;j+=per){
            auto& dst=words[I(y)*pitch+(x+j)/per];
            U initial=0;
            for(U k=0;k<per;k++){
                U v=codes[j+k];assert(v<=mask);
                if(!(delayed&(1u<<(j+k))))initial|=v<<(k*bits);
            }
            dst=initial;
            U writers=0;
            for(U k=per;k-->0;){
                U v=codes[j+k];
                if((delayed&(1u<<(j+k))) && v){
                    ++patches;
                    if(per==1)dst=v;
                    else{dst|=v<<(k*bits);++orOps;++writers;}
                }
            }
            contended+=writers>1;
        }
    }
    U read(U x,U y)const{return (words[I(y)*pitch+x/per]>>((x%per)*bits))&mask;}
};
struct Evidence {
    Source source;
    Pose count;
    bool clean;
    // Necessary conditions only. Exact count association is with this
    // successful view, not the high-water capacities in a previous frame.
    bool usable(const Source& now,const Cap& cap,size_t tableSize,bool held)const{
        return held && clean && source==now && tableSize==source.slots() &&
            judge(count,cap,false)==State::Fit;
    }
};
U bindCurrent(U code,const vector<U>& table,U overlay){
    return overlay?overlay:code?table.at(code-1):0;
}
void controls(){
    // Boundary widths, delayed writers, padding, and every 8-bit schedule.
    for(U n:{0u,1u,15u,16u,255u,256u,65535u,65536u,65535u*65535u}){
        Source s{13,1,0,0,{}};
        for(U left=n;left;){U m=min(left,65535u);s.subcounts.push_back(m);left-=m;}
        Plane plane(s);
        assert(s.slots()==n);
        if(n)assert(s.code(key(U(s.subcounts.size()-1),s.subcounts.back()-1))==n);
        for(U delayed=0;delayed<256;delayed++)for(U x:{0u,8u}){
            array<U,8> a{};
            for(U i=0;i<8 && x+i<13;i++)a[i]=i%2 && n?n:min(i,n);
            plane.group(x,0,a,delayed);
            for(U i=0;i<8;i++)assert(plane.read(x+i,0)==a[i]);
        }
    }
    // Original glyph ordinals 0,1,2,3,4; 1..3 have no quads.
    Source card{8,1,0,1,{2,5}};
    Pixel p;append(p,node(key(2,0),.6f,1),true);append(p,node(key(2,4),.6f,1),true);
    vector<Frag> tmp;SortWork work;
    auto hit=reference(p,work,tmp);assert(hit.picked==key(2,4));
    U win=card.code(hit.picked);assert(win==8);
    Plane plane(card);plane.group(0,0,{win},0);
    vector<U> table{400,99,99,79,80,81,82,83};
    auto answer=[&](U overlay){return bindCurrent(plane.read(0,0),table,overlay);};
    assert(answer(0)==83 && answer(905)==905);
    table.back()=0;assert(!answer(0)); // No fall-through to 79.
    table.back()=691;assert(answer(0)==691); // effective parent ID
    assert(bindCurrent(0,table,0)==0 && bindCurrent(0,table,6)==6);
    Pose c;c.observe(p);c.edges=hit.edge;
    Cap cap{2,1,{}};
    Evidence ev{card,c,true};
    auto accepted=[&](const Source& s){return ev.usable(s,cap,table.size(),true);};
    assert(accepted(card));
    // Insert an invisible item in the earlier card: same winner key, different base.
    auto shifted=card;shifted.subcounts={3,5};
    auto extra=table;extra.insert(extra.begin()+3,32);
    assert(!ev.usable(shifted,cap,extra.size(),true));
    assert(bindCurrent(win,extra,0)==82 && bindCurrent(shifted.code(hit.picked),extra,0)==691);
    // Same total, different card boundary; and same layout, distinct contents.
    shifted.subcounts={1,6};
    assert(!accepted(shifted) && shifted.code(hit.picked)!=win);
    shifted=card;shifted.contents++;assert(!accepted(shifted));
    shifted=card;shifted.kernel++;assert(!accepted(shifted));
    shifted=card;shifted.opening++;assert(!accepted(shifted));
    assert(!ev.usable(card,cap,7,true) && !ev.usable(card,cap,8,false));
    --cap.nodes;assert(!accepted(card));++cap.nodes;
    ev.clean=false;assert(!accepted(card));
    cout<<"controls sizes 9 schedules 256 cardCode "<<win<<" shiftedWrong 82 current 691"<<endl;
}
struct Trial {
    Source source;
    Plane plane;
    Pose count;
    vector<U> before,now;
    I lookups=0,stale=0,exposed=0,hidden=0,wrongPose=0;
    enum Phase {Publish,Fresh,Miss} phase=Publish;
    explicit Trial(U width):source{width,width*9/16,51,13,{}},plane(source){
        assert(width%8==0);
        for(U j=0;j<source.meshes;j++){
            before.push_back(10+j/2); // two ordinals can map to one label
            now.push_back(j%5==0?0:1000+j);
        }
    }
    void stripe(const vector<Pixel>& input){
        assert(input.size()%8==0);
        Pixel p;vector<Frag> tmp;
        for(size_t i=0;i<input.size();i+=8){
            U x=count.pixels%source.width,y=count.pixels/source.width;
            array<U,8> codes{};U deferred=0;
            for(U k=0;k<8;k++){
                auto& src=input[i+k];p.back=src.back;p.list.clear();
                for(auto z:src.list){
                    z.id=key(z.id-1);
                    z.rg=half_bits((z.rg&255)/256.f)|(U(half_bits((z.rg>>16)/256.f))<<16);
                    z.ba=half_bits((z.ba&255)/256.f)|(U(half_bits(.5f))<<16);
                    p.list.push_back(z);
                }
                count.observe(p);assert(!count.truncated);
                auto r=reference(p,count.full,tmp);count.edges+=r.edge;
                if(phase==Publish){
                    codes[k]=source.code(r.picked);
                    if(p.list.size()>8)deferred|=1u<<k;
                    continue;
                }
                // Independent mesh-only oracle addresses the current table by draw.
                U code=plane.read(x+k,y);
                U expected=r.picked==nil?0:now.at(r.picked>>16);
                if(phase==Miss){wrongPose+=expected!=bindCurrent(code,now,0);continue;}
                assert(code==(r.picked==nil?0:(r.picked>>16)+1));
                assert(expected==bindCurrent(code,now,0));
                lookups+=code!=0;
                stale+=expected!=bindCurrent(code,before,0);
                U overlay=(x+k+7*y)%11==0?700:0;
                assert(bindCurrent(code,now,overlay)==(overlay?overlay:expected));
                hidden+=overlay!=0 && code!=0;
                exposed+=!overlay && expected!=bindCurrent(code,before,overlay);
            }
            if(phase==Publish)plane.group(x,y,codes,deferred);
        }
    }
};
Trial* active=nullptr;
void consume(const vector<Pixel>& stripe){active->stripe(stripe);}
void run(U width){
    Trial t(width);active=&t;
    auto render=[&](Trial::Phase phase,U frame){
        t.phase=phase;t.count={};
        Counts c;Waves wave(c);Routes routes;
        pose(width,frame,c,wave,routes);
        assert(t.count.pixels==I(width)*t.source.height);
    };
    render(Trial::Publish,51);
    Evidence ev{t.source,t.count,true};
    auto& a=ev.count;
    Cap cap{a.raw,a.edges,a.queues};
    assert(ev.usable(t.source,cap,t.now.size(),true));
    auto low=cap;--low.edges;assert(!ev.usable(t.source,low,t.now.size(),true));
    low=cap;--low.nodes;assert(!ev.usable(t.source,low,t.now.size(),true));
    for(int j=0;j<4;j++)if(a.queues[j]){
        low=cap;--low.queues[j];assert(!ev.usable(t.source,low,t.now.size(),true));
    }
    render(Trial::Fresh,51);
    assert(a.raw==t.count.raw && a.edges==t.count.edges && a.queues==t.count.queues);
    auto next=t.source;++next.frame;
    assert(!ev.usable(next,cap,t.now.size(),true));
    render(Trial::Miss,next.frame);
    assert(t.wrongPose && t.hidden && t.exposed);
    auto& m=t.plane;
    cout<<"width "<<width<<" frame 51 positions "<<a.pixels<<" directB "<<4*a.pixels
        <<" packedB "<<4*m.words.size()<<" tail "<<a.tail<<" ORs "<<m.orOps
        <<" contendedWords "<<m.contended<<" tableB "<<4*t.now.size()<<" lookups "<<t.lookups<<endl;
    cout<<"stale "<<t.stale<<" maskedWinners "<<t.hidden<<" staleAfterMask "<<t.exposed
        <<" staleNextPose "<<t.wrongPose<<" missRaw "<<t.count.raw<<endl;
    cout<<"freshRaw "<<a.raw<<" nodeB "<<32*a.raw<<" edges "<<a.edges<<" edgeB "<<64*a.edges
        <<" compares "<<a.full.compares<<" folds "<<a.full.groups<<" queues";
    for(auto n:a.queues)cout<<" "<<n;
    cout<<endl;active=nullptr;
}
}
int main(){
    links::controls();
    links::run(320);links::run(1920);
    cout<<"OK"<<endl;
}
