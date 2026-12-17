// Private storage diagnostic. No implementation of, or change to, y10.v1.
#include "fold.h"
namespace links {
#include "charge.h"
using Quad=array<Words,4>;
using Vec=array<float,7>;
Vec contribution(const Quad& q,array<float,4> alpha){
    float t=0;
    for(float& a:alpha){a=1-a;t+=a;}
    Vec v{};
    for(int j=0;j<4;j++){
        float w=t>0?alpha[j]/t:.25f;
        for(int k=0;k<7;k++)v[k]+=w*h(q[j][k]);
    }
    return v;
}
Words summary(const Quad& q){
    Words s{};
    auto v=contribution(q,{});
    for(int k=0;k<7;k++)s[k]=half_bits(v[k]);
    return s;
}
struct Dictionary {
    Quad entries{};
    U n=0,selector=0,tests=0;
    explicit Dictionary(const Quad& q){
        for(U j=0;j<4;j++){
            U i=0;
            for(;i<n;i++){
                ++tests;
                if(q[j]==entries[i])break;
            }
            if(i==n)entries[n++]=q[j];
            selector|=i<<(2*j);
        }
    }
};
// Controls: raw 7 halves/lane (no selector), vs a first-occurrence
// dictionary with one selector half. Keep base=1 iff the dense field
// holds sample zero in place of the rounded mean on differing pixels.
struct Payload {
    array<U,16> w{};
    U used=0;
    void put(U x){
        assert(used<32 && x<=65535);
        w[used/2]|=x<<(16*(used%2));++used;
    }
    U size()const{return (used+1)/2;}
    U at(U index)const{
        assert(index<used);
        return (w[index/2]>>(16*(index%2)))&65535;
    }
    void encode(const Quad& q,const Dictionary& d,U base,bool dedup){
        if(dedup)put((d.n<<8)|d.selector);
        for(U j=base;j<(dedup?d.n:4);j++)
            for(U x:dedup?d.entries[j]:q[j])put(x);
    }
    Quad decode(const Words& dense,U base,bool dedup)const{
        Quad palette{},out{};
        U next=0,tag=dedup?at(next++):0;
        U n=dedup?tag>>8:4;
        assert(n>=2 && n<=4);
        if(base)palette[0]=dense;
        for(U j=base;j<n;j++)for(auto& x:palette[j])x=at(next++);
        assert(next==used);
        for(U j=0;j<4;j++){
            U pos=dedup?(tag>>(2*j))&3:j;
            assert(pos<n);out[j]=palette[pos];
        }
        return out;
    }
};
// One guarded reservation per edge. Model the sequential read/add case;
// denied requests leave edge=0 and no payload. Charge the exact shortage,
// including the part of a straddling request below the cut in capacity.
struct Pool {
    I limit,used=0,extra=0,denied=0;
    U take(U size){
        if(used>=limit){extra+=size;++denied;return 0;}
        I start=used;used+=size;
        if(used>limit){extra+=used-limit;++denied;return 0;}
        assert(start<UINT32_MAX);return U(start+1);
    }
    I demand()const{return extra?limit+extra:used;}
};
struct Meter {
    I words=0,sectors=0,high=0,overflow=0,rejected=0,peak=0,products=0;
    void add(U n){
        // Independent per-record 64 B sector incidences, no coalescing.
        sectors+=1+(words%16+n-1)/16;
        words+=n;
    }
    void end(const Pool& a){
        assert(a.demand()==words);
        products+=alignUp(4*max<I>(1,words));
        peak=max(peak,words);high+=words;words=0;
        overflow+=a.extra>0;rejected+=a.denied;
    }
};
struct Census {
    array<I,5> unique{};
    I pixels=0,extraTests=0,rounded=0,masked=0,edges=0,raw=0,peakRaw=0;
    // 0: unchanged 64 B; 1..4: fixed(all), fixed(base), dict(all), dict(base)
    array<Meter,5> sums{};
    array<Pool,5> pools{};
    void begin(I initialWords){
        for(auto& a:pools)a=Pool{initialWords};
    }
    void end(){
        for(int j=0;j<5;j++)sums[j].end(pools[j]);
        peakRaw=max(raw,peakRaw);raw=0;
    }
    void observe(const Quad& q){
        ++pixels;
        Dictionary d(q);++unique[d.n];
        // The original equality test compares lanes 1,2,3 with lane 0.
        extraTests+=d.tests-3;
        if(d.n==1)return;
        ++edges;
        Words mean=summary(q);
        Quad flat{mean,mean,mean,mean};
        rounded+=contribution(q,{})!=contribution(flat,{});
        array<float,4> alpha{1,.5f,.25f,0};
        masked+=contribution(q,alpha)!=contribution(flat,alpha);
        sums[0].add(16);pools[0].take(16);
        for(U k=0;k<4;k++){
            U base=k&1;bool uniqueOnly=k>=2;
            Payload payload;
            payload.encode(q,d,base,uniqueOnly);
            auto restored=payload.decode(base?q[0]:mean,base,uniqueOnly);
            assert(restored==q);
            assert(contribution(restored,alpha)==contribution(q,alpha));
            auto& m=sums[k+1];auto& pool=pools[k+1];
            U index=pool.take(payload.size());
            assert(index?I(index)-1==m.words:m.words+payload.size()>pool.limit);
            m.add(payload.size());
        }
    }
    void show(){
        cout<<"pixels "<<pixels<<" unique";
        for(U i=1;i<=4;i++)cout<<" "<<unique[i];
        cout<<" edges "<<edges<<" extraTests "<<extraTests
            <<" wrongUniform "<<rounded<<" wrongOverlay "<<masked<<endl;
        for(U k=0;k<5;k++){
            auto& m=sums[k];
            I dense=(k==2||k==4)?16*edges:0;
            auto bytes=alignUp(4*m.peak);
            cout<<"arm "<<k<<" poolB "<<4*m.high<<" peakB "<<4*m.peak
                <<" poolSectors "<<m.sectors<<" edgeReadB "<<4*m.high+dense
                <<" coldMiss "<<m.overflow<<" denied "<<m.rejected
                <<" productsB "<<m.products<<" peakProductB "<<bytes
                <<" chunkB "<<framepool::chunkSize(bytes)
                <<" plusNodesChunkB "<<framepool::chunkSize(bytes+alignUp(32*peakRaw))<<endl;
        }
    }
};
Census* active=nullptr;
void consume(const vector<Pixel>& stripe){
    vector<Frag> tmp;SortWork work;
    Pixel p;
    for(auto& src:stripe){
        p.back=src.back;p.list.clear();
        for(auto z:src.list){
            z.id=key(z.id-1);
            z.rg=half_bits((z.rg&255)/256.f)|(U(half_bits((z.rg>>16)/256.f))<<16);
            z.ba=half_bits((z.ba&255)/256.f)|(U(half_bits(.5f))<<16);
            p.list.push_back(z);
        }
        assert(p.list.size()<=limit);
        active->raw+=p.list.size();
        Quad q;
        for(int s=0;s<4;s++){
            sorted(p,s,tmp,work);Fold acc;
            for(size_t i=0;i<tmp.size();i++)if(!i||!same(tmp[i-1],tmp[i]))acc.add(tmp[i]);
            q[s]=acc.end(p,s);
        }
        active->observe(q);
    }
}
void run(int w,int frame){
    Census c;active=&c;
    for(int j=0;j<8;j++){
        c.begin(I(w)*(w*9/16)); // 16 words per edge, pixels/16 edges for all arms
        Counts counts;Waves waves(counts);Routes routes;
        pose(w,frame+.5*j/8,counts,waves,routes);
        c.end();
    }
    assert(c.pixels==8*I(w)*(w*9/16));
    cout<<"W3d width "<<w<<" frame "<<frame<<" U8"<<endl;c.show();active=nullptr;
}
void controls(){
    // Independent signed zeros, half subnormals and both domains.
    Quad palette{};
    palette[0]={0,0,0,0x3c00,0x3800,0x3801,0x3802};
    palette[1]=palette[0];palette[1][2]=0x8000;
    palette[2]={1,0,0x3c00,0,0,0,0};
    palette[3]={0,0,0,0x3c00,0x7bff,0x0400,1};
    Census c;c.begin(17);
    for(U i=0;i<256;i++){
        Quad q;
        for(U j=0;j<4;j++)q[j]=palette[(i>>(2*j))&3];
        c.observe(q);
    }
    c.end();assert(c.edges==252 && c.unique[4]==24 && c.masked && c.rounded);
    cout<<"controls"<<endl;c.show();
    // Combining weights before the sum is not a decode. At 16376,
    // adding 2^-11 once ties and rounds down; three combined do not.
    Quad tied{};
    tied[0][4]=0x7bff;
    for(int j=1;j<4;j++)tied[j][4]=0x1800;
    float separate=contribution(tied,{})[4];
    float combined=.25f*h(0x7bff)+.75f*h(0x1800);
    assert(combined-separate==0x1p-9f);
    cout<<"groupedDelta "<<combined-separate<<endl;
    array<U,4> sizes{4,4,8,11};
    U schedules=0;
    do{
        for(int cap=1;cap<=28;cap++){
            Pool p{cap};I offset=0;
            for(U n:sizes){
                U ix=p.take(n);
                assert(ix==(offset+n<=cap?offset+1:0));
                offset+=n;
            }
            assert(p.demand()==27 && (p.extra!=0)==(cap<27));
            ++schedules;
        }
    }while(next_permutation(sizes.begin(),sizes.end()));
    assert(schedules==336);cout<<"mixedCaps "<<schedules<<endl;
}
}
int main(){
    links::controls();
    links::run(320,7);links::run(320,51);links::run(1920,51);
    cout<<"OK"<<endl;
}
