// CPU work model. The independent slab check of this model is in stack-classes.
#define STACK_AREA
#include "../2026-12-17-stack-classes/cube.cpp"

namespace planes {
constexpr int cap=2048;
int plane(int rank){return rank/36 + rank/6%6 + rank%6;}

// Require every coordinate slab to be strictly separated from the next.
// The extremal displaced corner only extends the near side of x slab 0.
bool eligible(const vector<Cube>& scene,V dir,double radius=halfBox){
    if(scene.size()!=216 || !(radius>0) || !(dir.x>1e-6 && dir.y< -1e-6 && dir.z>1e-6))return false;
    for(int axis=0;axis<3;axis++){
        double lo[6],hi[6];
        fill_n(lo,6,1e30);fill_n(hi,6,-1e30);
        for(int r=0;r<216;r++){
            auto b=scene[r];
            double x=at(b.c,axis)*(axis==1?1:-1);
            if(!isfinite(x)||b.rank!=r||b.id<=0||b.id>255||b.material<0||b.material>2)return false;
            int j=r/(axis==0?36:axis==1?6:1)%6;
            lo[j]=min(lo[j],x-radius);hi[j]=max(hi[j],x+radius);
        }
        for(int j=1;j<6;j++)if(!(hi[j-1]+1e-8<lo[j]))return false;
    }
    return true;
}
// A box has at most one front face at each sample. A rounded duplicate
// or an unowned edge cannot be resolved by combining labels with XOR.
bool exclusive(const vector<Event>& e,size_t begin){
    for(size_t i=begin;i<e.size();i+=2)for(size_t j=begin;j<i;j+=2)
        if(max(e[i].x,e[j].x)<min(e[i+1].x,e[j+1].x))return false;
    return true;
}
struct Bill {
    Stats sorted;
    I views=0,marks=0,words=0,columns=0,slots=0,maxSlots=0,maxChain=0,maxLane=0;
    I updates=0,xors=0,scan=0,merge=0,refused=0;
    I cancels=0,renamed=0,compactions=0,baseOps=0,peakX=0,peakB=0;
    void show(int w,int f){
        cout<<"width "<<w<<" start "<<f<<" views "<<views<<" events "<<sorted.events
            <<" comparisons "<<sorted.comparisons<<" enumerated "<<sorted.programHits
            <<" probes "<<sorted.probes<<" spans "<<sorted.spanCount<<" refused "<<refused<<endl;
        cout<<"marks "<<marks<<" maskWords "<<words<<" columns "<<columns<<" laneSlots "<<slots
            <<" peakSlots "<<maxSlots<<" peakLane "<<maxLane<<" maxCoincident "<<maxChain
            <<" noColourDelta "<<cancels<<" drawOnlyDelta "<<renamed<<endl;
        cout<<"binnedEdits "<<updates<<" rankWords "<<baseOps<<" deposit32 "<<xors
            <<" scan32 "<<scan<<" carry32 "<<merge<<" compactions "<<compactions
            <<" peakXorB "<<peakX<<" peakBinB "<<peakB<<endl;
    }
};
// A mask word per 32 columns, and its exclusive count prefix. One
// independent directory per lane. predecessor() also serves untouched
// lanes at a boundary contributed only by another lane.
struct Dir {
    vector<U> mask,base;
    int count=0;
    explicit Dir(int width):mask((width+31)/32),base(mask.size()){}
    void add(int x){mask[x/32]|=1u<<(x%32);}
    void finish(){
        for(size_t j=0;j<mask.size();j++){base[j]=count;count+=popcount(mask[j]);}
    }
    int predecessor(int x)const{
        U below=~0u>>(31-x%32);
        return int(base[x/32])+popcount(mask[x/32]&below)-1;
    }
};
// Strong serial control: two heads per column/lane, packed 32-bit
// rank, kind and next link per endpoint. Apply departures before arrivals.
// No rank enumeration: update the dense key directly at its popcount rank.
struct Serial {
    Key occ[4]{},key=0;
    int n=0;
    void change(int r,int kind,Bill& w){
        int i=r/64;Key bit=Key(1)<<(r%64);
        assert(bool(occ[i]&bit)!=bool(kind));
        int index=popcount(occ[i]&(bit-1));
        for(int j=0;j<i;j++)index+=popcount(occ[j]);
        w.baseOps+=i+1;++w.updates;
        assert(index<16);
        int pos=index*4;Key low=(Key(1)<<pos)-1;
        if(kind){
            assert(n<16);
            key=(key&low)|(Key(kind)<<pos)|((key&~low)<<4);++n;
        }else{
            key=(key&low)|((key>>4)&~low);--n;
        }
        occ[i]^=bit;
    }
    int first(const vector<Cube>& scene)const{
        for(int i=0;i<4;i++)if(occ[i])return scene[i*64+countr_zero(occ[i])].id;
        return 0;
    }
};
Key compact(Key key){
    // Stable nibble compaction, not commutative compositing.
    Key out=0;int n=0;
    for(;key;key>>=4)if(key&15){out|=(key&15)<<(4*n);++n;}
    return out;
}
int first(Key a,Key b){
    Key x=a?a:b;
    return x?int((x>>(countr_zero(x)&~7))&255):0;
}
// Inclusive scan on groups of at most 32. The modeled carry chain
// across blocks is serial. Count u32 XORs, not machine instructions.
void scan(vector<Key>& v,Bill& w){
    Key carry=0;
    for(int lo=0;lo<int(v.size());lo+=32){
        int end=min(lo+32,int(v.size()));
        for(int step=1;step<end-lo;step*=2)
            for(int i=end-1;i>=lo+step;--i){v[i]^=v[i-step];w.scan+=2;}
        if(lo)for(int i=lo;i<end;i++){v[i]^=carry;w.merge+=2;}
        carry=v[end-1];
    }
}
struct Stream {
    vector<Key> values,draw[2];
    vector<array<U,2>> heads;
    vector<U> links;
    vector<int> fan;
    void start(int n,bool pick){
        values.resize(n);heads.resize(n);fan.resize(n);
        if(pick)for(auto& d:draw)d.resize(n);
    }
    void emit(int j,Event e,int kind,int id,Bill& w){
        int p=plane(e.rank);
        values[j]^=Key(kind)<<(4*p);++w.xors;
        if(!e.s){draw[p/8][j]^=Key(id)<<(8*(p%8));++w.xors;}
        auto& h=heads[j][!!e.kind];
        links.push_back((h<<12)|(e.kind<<8)|e.rank);
        h=links.size();
        w.maxChain=max(w.maxChain,I(++fan[j]));
    }
    void verify(const vector<Cube>& scene,int s,Bill& w){
        for(size_t j=0;j<values.size();j++)if(!values[j]){
            ++w.cancels;
            if(!s && (draw[0][j]||draw[1][j]))++w.renamed;
        }
        scan(values,w);
        if(!s)for(auto& d:draw)scan(d,w);
        Serial z;
        for(size_t j=0;j<values.size();j++){
            for(auto h:heads[j])while(h){
                U e=links.at(h-1);h=e>>12;
                z.change(e&255,(e>>8)&15,w);
            }
            w.compactions+=values[j]?(bit_width(values[j])+3)/4:0;
            values[j]=compact(values[j]);
            assert(z.key==values[j]);
            if(!s)assert(z.first(scene)==first(draw[0][j],draw[1][j]));
        }
    }
};
bool build(Book& dst,const Shot& v,const vector<Cube>& scene,Bill& w,int limit=cap){
    if(!eligible(scene,v.back)||v.width>2048)return false;
    Book book; // transactional: no partial visibility on refusal
    auto rows=rowBoxes(v,scene);
    for(int y=0;y<v.height;y++){
        vector<Event> events;
        for(int r:rows[y])for(int s=0;s<4;s++){
            size_t start=events.size();
            for(int a=0;a<3;a++)interval(events,v,scene[r],y,s,a);
            if(!exclusive(events,start)||int(events.size())>limit)return false;
        }
        vector<Dir> dirs(4,Dir(v.width));
        for(auto e:events)if(e.x<v.width){dirs[e.s].add(e.x);++w.marks;}
        Stream stream[4];
        I n=0,bytes=4*8*dirs[0].mask.size();
        w.words+=bytes/8;
        for(int s=0;s<4;s++){
            auto& dir=dirs[s];dir.finish();n+=dir.count;
            stream[s].start(dir.count,!s);
            w.maxLane=max(w.maxLane,I(dir.count));
        }
        w.slots+=n;w.maxSlots=max(w.maxSlots,n);
        // A packed endpoint buffer for both controls plus directories.
        bytes+=4*events.size();
        w.peakX=max(w.peakX,bytes+n*8+dirs[0].count*16);
        w.peakB=max(w.peakB,bytes+n*8+I(events.size())*4);
        for(size_t i=0;i<events.size();i++){
            auto e=events[i];if(e.x==v.width)continue;
            int j=dirs[e.s].predecessor(e.x);
            stream[e.s].emit(j,e,events[i&~size_t(1)].kind,scene[e.rank].id,w);
        }
        for(int s=0;s<4;s++)stream[s].verify(scene,s,w);
        array<Key,4> k{};int draw=0;
        for(int i=0;i<int(dirs[0].mask.size());i++){
            U mask=0;
            for(auto& d:dirs)mask|=d.mask[i];
            for(;mask;mask&=mask-1){
                int x=i*32+countr_zero(mask);++w.columns;
                if(x)book.emit(x,k,draw);
                for(int s=0;s<4;s++){
                    int j=dirs[s].predecessor(x);
                    if(j<0)continue;
                    auto& t=stream[s];k[s]=t.values[j];
                    if(!s)draw=first(t.draw[0][j],t.draw[1][j]);
                }
            }
        }
        book.emit(v.width,k,draw);
        book.ends.push_back(book.runs.size());
    }
    book.finish();dst=move(book);return true;
}
void equalBook(const Book& a,const Book& b){
    assert(a.ends==b.ends && a.runs.size()==b.runs.size());
    assert(a.pixel.keys==b.pixel.keys && a.lane.keys==b.lane.keys && a.folds==b.folds);
    for(size_t i=0;i<a.runs.size();i++){
        auto x=a.runs[i],y=b.runs[i];
        assert(x.x==y.x && x.draw==y.draw && x.laneSet==y.laneSet);
    }
}
void compare(int width,int f,int n){
    Bill w{};
    for(int j=0;j<n;j++){
        Shot v(width,f+j);auto scene=boxes(v);
        Book ref,trial;
        compile(ref,v,scene,w.sorted);
        ++w.views;
        if(!build(trial,v,scene,w)){++w.refused;continue;}
        equalBook(ref,trial);
    }
    w.show(width,f);
    assert(!w.refused);
}
// Closed slab fallback: one hit per box, including tangencies. At equal
// depth use descending draw. This defines only the CPU stress convention.
vector<int> fallback(const vector<Cube>& scene,V p,V d){
    vector<Hit> hits;
    for(auto& c:scene){Hit h;if(ray(c,p,d,h))hits.push_back(h);}
    sort(hits.begin(),hits.end(),[&](auto a,auto b){
        return a.depth!=b.depth?a.depth>b.depth:scene[a.rank].id>scene[b.rank].id;
    });
    vector<int> result;
    for(auto h:hits)result.push_back(scene[h.rank].id);
    return result;
}
void stress(){
    Shot v(320,0);auto scene=boxes(v);
    Bill w;Book dst;
    assert(eligible(scene,v.back));
    assert(!build(dst,v,scene,w,2) && dst.runs.empty() && dst.ends.size()==1);
    assert(!eligible(scene,v.back,.5));
    auto changed=scene;changed[0].c.x=1.65;
    assert(!build(dst,v,changed,w) && dst.runs.empty());
    // Two adjacent discrete intervals in the same plane and material:
    // the colour disappears from the delta at x=1, not from the state.
    assert(plane(1)==plane(6));
    Stream t;t.start(3,true);
    t.emit(0,{0,4,0,1},4,scene[1].id,w);
    t.emit(1,{1,4,0,6},4,scene[6].id,w);
    t.emit(1,{1,0,0,1},4,scene[1].id,w);
    t.emit(2,{2,0,0,6},4,scene[6].id,w);
    t.verify(scene,0,w);
    assert(w.renamed==1 && t.values[0]==4 && t.values[1]==4 && t.values[2]==0);
    assert(first(t.draw[0][1],t.draw[1][1])==scene[6].id);
    // Slabs touch at x=0. The ray lies on that shared face and sees
    // both front faces; using one slot would annihilate the colour.
    vector<Cube> touch{{0,5,1,{-halfBox,0,0}},{1,8,1,{halfBox,0,0}}};
    auto shared=fallback(touch,{0,0,0},{0,0,1});
    assert((shared==vector<int>{8,5}) && !eligible(scene,{0,0,1}));
    auto edge=fallback(touch,{0,halfBox,0},{0,0,1});
    assert(edge==shared);
    auto corner=fallback(touch,{0,halfBox,halfBox},{1,-1,1});
    assert(corner==shared);
    vector<Event> duplicate{{0,4,0,1},{2,0,0,1},{1,5,0,1},{3,0,0,1}};
    assert(!exclusive(duplicate,0));
    // Same-plane boxes share just an edge. Check the owning draws
    // before interpreting the cancelled XOR as empty.
    auto collision=scene;
    collision[1].c={2.5,-halfBox,-halfBox};collision[6].c={2.5,halfBox,halfBox};
    assert(!build(dst,v,collision,w));
    auto a=collision[1],b=collision[6];
    a.rank=0;b.rank=1;
    auto both=fallback({a,b},{0,0,0},{1,0,0});
    int erased=0;
    for(int id:both)erased^=1+3*(id==a.id?a.material:b.material);
    assert(both.size()==2 && both.front()==max(a.id,b.id) && erased==0);
    // The sign change reverses which of the two touching faces is
    // nearest. Use the same ray origin and the actual sorted endpoint.
    auto left=fallback(touch,{0,0,0},{-.01,0,1}),right=fallback(touch,{0,0,0},{.01,0,1});
    assert(left.front()==5 && right.front()==8);
    int accept=0;
    for(double a:{.01,0.,-.01}){
        V d=unit({a,-1,1});
        accept+=eligible(scene,d);
        assert(eligible(scene,d)==(a>0));
    }
    assert(accept==1);
    cout<<"stress drawOnly "<<w.renamed<<" shared "<<shared.size()<<" edge "<<edge.size()
        <<" corner "<<corner.size()<<" front "<<left.front()<<" "<<shared.front()<<" "<<right.front()
        <<" erasedColour "<<erased<<" correctFront "<<both.front()<<" admittedOctants "<<accept<<" shortRefused 1"<<endl;
}
}
int main(){
    planes::stress();
    planes::compare(320,0,1);
    planes::compare(320,91,30);
    planes::compare(320,121,30);
    for(int f:{0,120,135,150})planes::compare(1920,f,1);
    cout<<"OK"<<endl;
}
