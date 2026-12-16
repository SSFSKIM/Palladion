// Variable-width transparency link experiment. No GPU code.
#define LINK_STUDY
#include "../2026-12-17-shallow/shallow.cpp"
#include <random>

namespace links {
constexpr U card0=60000;
constexpr U wordLimit=UINT32_MAX-8*(1u<<24); // maxRequest 8 throughout
enum Mode{Fixed,Plane,Sample,Guard};
struct Record {
    U prev,key,rg,ba,mask;
    array<float,4> z;
};
float contract(const Node& r,int s,bool cx,bool cy){
    float a=dx[s]/256.f-.5f,b=dy[s]/256.f-.5f;
    float x=cx?fma(r.sx,a,r.z):r.z+r.sx*a;
    float z=cy?fma(r.sy,b,x):x+r.sy*b;
    return clamp(z,0.f,1.f);
}
bool same(float x,float y){return bit_cast<U>(x)==bit_cast<U>(y);}
bool stable(const Node& r,int s){
    // One factor is ±1/8, the other ±3/8. On normal finite products the
    // first is exact; also reject inputs outside this test's FP domain.
    if(!isnormal(r.z))return false;
    for(float a:{r.sx,r.sy})if(a!=0 && !isnormal(a*.125f))return false;
    float z=r.at(s);
    return same(z,contract(r,s,true,true)) && (z==0||isnormal(z));
}
U words(const Node& r,Mode mode){
    if(r.id>=card0||mode==Fixed)return 8;
    if(mode==Plane||popcount(r.mask)>2)return 7;
    if(mode==Guard)for(int k=0;k<4;k++)if((r.mask>>k&1u)&&!stable(r,k))return 7;
    return 4+popcount(r.mask);
}
// id is draw in the mesh tier; card fixtures carry (draw << 16) | subelement.
U key(const Node& r){return r.id>=card0?r.id:r.id<<16;}
struct Guarded {
    U cap,used=0;
    uint64_t rest=0;
    bool load()const{return used<cap;}
    U take(U n,bool sawSpace){
        assert(n>=5 && n<=8);
        if(!sawSpace){rest+=n;return 0;}
        U base=used;
        assert(used<=UINT32_MAX-n);
        used+=n;
        if(n<=cap && base<=cap-n)return base+1;
        rest+=base>=cap?n:base+n-cap;
        return 0;
    }
    uint64_t demand()const{return rest?cap+rest:used;}
};
struct Pool {
    Mode mode;
    Guarded guard;
    vector<U> buf;
    U granted=0;
    Pool(Mode m,U cap):mode(m),guard{cap},buf(cap){assert(cap<=wordLimit);}
    void append(U& head,const Node& r,bool sawSpace){
        const U len=words(r,mode);
        U link=guard.take(len,sawSpace);
        if(!link)return;
        U pos=link-1;
        assert(pos==granted && pos<=guard.cap-len);
        granted+=len;
        // Common 4-word prefix. Zero is null; index points at word base+1.
        buf[pos++]=head;
        head=link;
        buf[pos++]=key(r)|(len==8?0:((len-5)<<4)|r.mask);
        buf[pos++]=r.rg;buf[pos++]=r.ba;
        if(len>=7){
            for(float a:{r.z,r.sx,r.sy})buf[pos++]=bit_cast<U>(a);
            if(len==8)buf[pos++]=r.mask;
        } else {
            for(int s=0;s<4;s++)if(r.mask&(1u<<s))buf[pos++]=bit_cast<U>(r.at(s));
        }
        assert(pos==granted);
    }
    Record read(U link) const{
        assert(link && link-1<granted);
        U b=link-1;
        auto word=[&](U i){assert(b+i<granted);return buf[b+i];};
        U k=word(1);
        bool full=mode==Fixed||(k>>16)>=card0;
        U len=full?8:5+((k>>4)&3);
        assert(len<=8 && b<=granted-len);
        Record r{word(0),full?k:k&0xffff0000u,word(2),word(3),full?word(7):k&15u,{}};
        assert(r.mask && r.mask<=15 && r.prev!=link && r.prev<=granted);
        if(len>=7){
            Node n{bit_cast<float>(word(4)),bit_cast<float>(word(5)),bit_cast<float>(word(6)),0,0,0,r.mask};
            for(int s=0;s<4;s++)r.z[s]=n.at(s);
        } else{
            assert(U(popcount(r.mask))==len-4);
            for(int s=0;s<4;s++)if(r.mask&(1u<<s))
                r.z[s]=bit_cast<float>(word(4+popcount(r.mask&((1u<<s)-1))));
        }
        return r;
    }
};
struct Totals {
    I links=0,masks[5]{},bytes[4]{},peak[4]{},unguarded=0,diff=0,tail=0,mixed=0,depths=0,cut=0;
    I spills[4]{},lines[4]{};
    void show() const{
        cout<<"links "<<links<<" coverage";
        for(int n=1;n<=4;n++)cout<<" "<<masks[n];
        cout<<" affectedLinks "<<unguarded<<" contractedDifferences "<<diff
            <<" sampleWords "<<depths<<" tailPixels "<<tail<<" mixedSizePixels "<<mixed<<endl;
        for(int k=0;k<4;k++)cout<<"layout "<<k<<" payload "<<bytes[k]<<" maxView "<<peak[k]
            <<" split32 "<<spills[k]<<" split64 "<<lines[k]<<endl;
    }
} total;
I view[4]{};
void verify(const Pool& pool,U head,const List& a){
    assert(a.size()<=4096);
    for(int i=int(a.size())-1;i>=0;--i){
        auto n=pool.read(head);
        auto p=a[i];
        assert(n.key==key(p)&&n.rg==p.rg&&n.ba==p.ba&&n.mask==p.mask);
        for(int s=0;s<4;s++)if(n.mask&(1u<<s)){
            assert(same(n.z[s],p.at(s)));
            if(pool.mode==Guard && words(p,Guard)<7){
                assert(same(n.z[s],contract(p,s,false,true)));
                assert(same(n.z[s],contract(p,s,true,false)));
            }
        }
        head=n.prev;
    }
    assert(!head);
}
void consume(const vector<Pixel>& stripe){
    U need[4]{};
    for(auto& p:stripe){
        bool mixed=false;
        total.tail+=p.list.size()>8;
        for(auto& n:p.list){
            total.links++;
            total.masks[popcount(n.mask)]++;
            U s=words(n,Sample),g=words(n,Guard);
            mixed|=g!=words(p.list.front(),Guard);
            total.unguarded+=s!=g;
            if(s<7)for(int k=0;k<4;k++)if(n.mask&(1u<<k)){
                ++total.depths;
                total.diff+=!same(n.at(k),contract(n,k,true,true));
            }
            need[Fixed]+=8;need[Plane]+=words(n,Plane);need[Sample]+=s;need[Guard]+=g;
        }
        total.mixed+=mixed;
    }
    for(Mode m:{Fixed,Plane,Sample,Guard}){
        Pool pool(m,need[m]);
        for(auto& p:stripe){
            U head=0;
            for(auto& r:p.list){
                I start=view[m]+pool.granted;
                pool.append(head,r,pool.guard.load());
                I last=view[m]+pool.granted-1;
                total.spills[m]+=(start/8!=last/8);
                total.lines[m]+=(start/16!=last/16);
            }
            verify(pool,head,p.list);
        }
        assert(pool.granted==need[m] && !pool.guard.rest);
        view[m]+=need[m];total.bytes[m]+=4LL*need[m];
    }
}
struct Outcome {
    Acc acc;
    vector<tuple<float,U,U,U>> order;
    bool operator==(const Outcome&)const=default;
};
Outcome result(vector<Frag>& a){
    sort(a.begin(),a.end());
    Outcome out{};
    for(size_t j=0;j<a.size();j++){
        auto f=a[j];
        out.order.emplace_back(f.z,f.id,f.rg,f.ba);
        if(!j || f.id!=a[j-1].id || f.z!=a[j-1].z)out.acc.under(f);
    }
    return out;
}
// As in the large tail, scratch carries links and depths, not node ordinals.
// Explicitly use the final slice and check that no ticket is overwritten.
void tailCheck(const Pool& pool,U head,const List& list,U pixels){
    constexpr U stride=5*4096;
    U scratch=max(2*pixels,stride),start=(scratch/stride-1)*stride;
    vector<U> keys(scratch+2,0xfefefefeu);
    for(U j=0;j<list.size();j++){
        U b=start+j*5;
        assert(b+4<scratch);
        auto a=pool.read(head);
        keys[b]=head;
        for(int s=0;s<4;s++)keys[b+1+s]=bit_cast<U>(a.z[s]);
        head=a.prev;
    }
    assert(!head && keys[scratch]==0xfefefefeu);
    for(int s=0;s<4;s++){
        vector<Frag> ref,got;
        for(auto& n:list)if(n.mask&(1u<<s))ref.push_back({n.at(s),key(n),n.rg,n.ba});
        for(U j=0;j<list.size();j++){
            U b=start+j*5;
            auto a=pool.read(keys[b]);
            if(a.mask&(1u<<s))got.push_back({bit_cast<float>(keys[b+1+s]),a.key,a.rg,a.ba});
        }
        assert(result(ref)==result(got));
    }
}
void stress(){
    // A later allocation can publish first. Reverse a pair of exchanges;
    // the earlier record now points forward, not to a smaller offset.
    for(Mode mode:{Fixed,Plane,Sample,Guard}){
        Node a{.5f,0,0,1,9,128u<<16,1},b{.5f,0,0,1,11,128u<<16,15};
        Pool pool(mode,16);
        U first=0,second=0;
        pool.append(first,a,true);
        pool.append(second,b,true);
        pool.buf[first-1]=second;
        assert(first==1 && second>first);
        verify(pool,first,{b,a});
        tailCheck(pool,first,{b,a},1);
    }
    List list;
    for(U i=0;i<4096;i++){
        U d=i%13?i%19:(65534u<<16)|65534u;
        list.push_back({.25f,0,0,d,i,128u<<16,1+i%15});
    }
    mt19937 rng(571);
    shuffle(list.begin(),list.end(),rng);
    for(Mode m:{Fixed,Plane,Sample,Guard}){
        U need=0;
        for(auto n:list)need+=words(n,m);
        for(U cap:{1u,need/2,need-1,need}){
            Pool pool(m,cap);
            U head=0;
            for(U i=0;i<list.size();){
                // Up to 32 requests see the same initial value before
                // the serialized adds. Only fully granted requests publish.
                U end=min(U(list.size()),i+1+U(rng()%32));
                bool load=pool.guard.load();
                for(;i<end;i++)pool.append(head,list[i],load);
            }
            assert(pool.guard.demand()==need);
            U prev=head,count=0;
            while(prev && count<4096){prev=pool.read(prev).prev;++count;}
            assert(!prev);
            if(cap<need){
                assert(pool.guard.rest && count<4096);
                cout<<"failed mode "<<m<<" cap "<<cap<<" written "<<pool.granted
                    <<" unreachableWords "<<cap-pool.granted<<" links "<<count
                    <<" used "<<pool.guard.used<<" rest "<<pool.guard.rest<<" retry "<<need<<endl;
                Pool retry(m,U(pool.guard.demand()));head=0;
                shuffle(list.begin(),list.end(),rng);
                for(auto& n:list)retry.append(head,n,retry.guard.load());
                verify(retry,head,list);tailCheck(retry,head,list,1920*1080);
            } else {
                verify(pool,head,list);tailCheck(pool,head,list,1);
            }
        }
    }
    Guarded g{wordLimit,wordLimit-5};
    U last=g.take(5,true);
    assert(last==wordLimit-4 && g.used==wordLimit && !g.take(8,true) && g.demand()==uint64_t(wordLimit)+8);
    cout<<"largestHeadWitness "<<last<<" cap "<<wordLimit<<" tailWords "<<4096*5<<endl;
    // A single f32 contraction changes order against a second equal-key link.
    for(U i=1;i<=4096;i++){
        Node a{.015625f,0,bit_cast<float>(0x3d000000u+i),2,101,128u<<16,1};
        float z=a.at(0),v=contract(a,0,true,true);
        if(same(z,v))continue;
        Node b{z,0,0,2,301,128u<<16,1};
        vector<Frag> cold{{z,key(a),a.rg,a.ba},{b.at(0),key(b),b.rg,b.ba}};
        auto warm=cold;warm[0].z=v;
        assert(result(cold).acc.layers==1 && result(warm).acc.layers==2 && words(a,Guard)==7);
        cout<<"contraction "<<i<<" zBits "<<bit_cast<U>(z)<<" alternative "<<bit_cast<U>(v)<<endl;
        return;
    }
    assert(false);
}
}
int main(){
    using namespace links;
    stress();
    for(auto [width,frame,steps]:vector<array<int,3>>{{320,51,8},{1920,51,8},{3840,51,1}}){
        total={};
        for(int k=0;k<steps;k++){
            Counts count;
            Waves wave(count);
            Routes routes;
            fill(begin(view),end(view),0);
            pose(width,frame+.5*k/8,count,wave,routes);
            for(int i=0;i<4;i++)total.peak[i]=max(total.peak[i],4*view[i]);
        }
        cout<<"width "<<width<<" f "<<frame<<" steps "<<steps<<endl;
        total.show();
    }
    cout<<"OK"<<endl;
}
