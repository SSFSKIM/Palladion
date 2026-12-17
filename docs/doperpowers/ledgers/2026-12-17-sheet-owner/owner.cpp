// Private standalone inverse ownership model. No native shader or job.
#include <bit>
#define SHEET_OWNER
#include "../2026-12-17-sheet-cells/cells.cpp"
namespace review {
struct Box {
    U x=0,y=0,w=0,h=0;
    U count()const{return w*h;}
    N index(U j,U pitch)const{return N(y+j/w)*pitch+x+j%w;}
};
Box footprint(const Size& a,U i){
    if(i>=a.boxes())return {}; // uniform barriers even on the last group
    U x=i%a.x,y=i/a.x;
    auto edge=[](U j,U n,U d){return U(N(j)*n/d);};
    U l=edge(x,a.w,a.x),t=edge(y,a.h,a.y);
    return {l,t,edge(x+1,a.w,a.x)-l,edge(y+1,a.h,a.y)-t};
}
// Stand-in for the code immediately before writing the final target.
// Independent of dispatch order, not an emulation of upstream shading.
array<B,4> finalCode(N i){
    U z=U(i)*0x9e3779b1u;
    z=(z^(z>>13))*0x7feb352du;
    return {B(z),B(z>>8),B(z>>16),255};
}
Bytes source(const Size& a){
    Bytes data(4*a.pixels());
    for(N j=0;j<a.pixels();j++){
        auto t=finalCode(j);
        copy(t.begin(),t.end(),data.begin()+4*j);
    }
    return data;
}
struct Bill {
    N groups=0,loads=0,slots=0,sectors=0,reductions=0,worst=0,active=0;
};
// A 32-lane issue touches each distinct linear 32-byte sector once;
// report a proxy, not a texture-layout or cache prediction.
struct Wave {
    array<N,32> keys{};
    U size=0;
    void access(N px){
        N k=px/8;
        if(size && keys[size-1]==k)return;
        keys[size++]=k;
    }
    U unique(){
        // Consecutive boxes can revisit the same sectors at a row seam.
        if(!is_sorted(keys.begin(),keys.begin()+size))sort(keys.begin(),keys.begin()+size);
        return std::unique(keys.begin(),keys.begin()+size)-keys.begin();
    }
};
// Four consecutive output owners share a packing boundary. L=1
// models independent scalar owners, L=16 or 64 a cooperating team.
template<U L> void owner(const Size& a,const Bytes& rgba,const Packed& gold,bool fused){
    constexpr U outputs=L==1?64:4,lanes=outputs*L;
    static_assert(lanes%32==0 && outputs%4==0);
    Bill c;
    Bytes target(fused?rgba.size():0);
    vector<B> touched(a.pixels());
    vector<Colour> rgb(a.boxes()); // checker access to the group results
    U groups=U((a.boxes()+outputs-1)/outputs);
    for(U g=groups;g-->0;){
        array<Box,outputs> boxes;
        for(U k=0;k<outputs;k++)boxes[k]=footprint(a,g*outputs+k);
        array<Sum,lanes> partial{};
        ++c.groups;
        for(U wave=0;wave<lanes;wave+=32){
            U rounds=0;
            for(U j=wave;j<wave+32;j++)rounds=max(rounds,(boxes[j/L].count()+L-1)/L);
            c.worst=max(c.worst,N(rounds));
            for(U r=0;r<rounds;r++){
                Wave mem;
                for(U j=wave;j<wave+32;j++){
                    auto b=boxes[j/L];U local=r*L+j%L;
                    if(local>=b.count())continue;
                    N i=b.index(local,a.w);
                    assert(!touched.at(i));touched[i]=1;++c.active;
                    mem.access(i);
                    if(fused){
                        auto z=finalCode(i);
                        copy(z.begin(),z.end(),target.begin()+4*i);
                        partial[j].add(z.data());
                    }else{
                        partial[j].add(rgba.data()+4*i);++c.loads;
                    }
                }
                c.slots+=32;c.sectors+=mem.unique();
            }
        }
        for(U step=L/2;step;step/=2){
            // All lanes arrive before each reduction stage.
            for(U k=0;k<outputs;k++)for(U j=0;j<step;j++){
                partial[k*L+j].merge(partial[k*L+j+step]);++c.reductions;
            }
        }
        for(U k=0;k<outputs;k++)if(boxes[k].count())
            rgb[g*outputs+k]=partial[k*L].end(boxes[k].count());
    }
    assert(c.active==a.pixels() && all_of(touched.begin(),touched.end(),[](B b){return b==1;}));
    if(fused)assert(target==rgba && !c.loads);
    else assert(c.loads==a.pixels());
    Packed packed(a.boxes(),[&](N i){return rgb[i];});
    assert(packed.words==gold.words);
    cout<<(fused?"fused":"post")<<" team "<<L<<" groups "<<c.groups<<" slots "<<c.slots
        <<" sectors "<<c.sectors<<" maxRounds "<<c.worst<<" rgbMerges "<<c.reductions
        <<" scratchPerGroup "<<(L==1?4*outputs:12*lanes)<<" barriersPerGroup "<<(1+countr_zero(L))
        <<" targetLoadB "<<4*c.loads<<endl;
}
void producer(const Size& a,const Bytes& rgba,const Packed& gold,U tw,U th){
    Cuts cuts(a,tw,th);
    for(U i=0;i<cuts.nx*cuts.ny;i++)cuts.accept(i,rgba);
    assert(cuts.finish().words==gold.words);
    auto q=cuts.w;
    // Each source tile contributes a sum. Whole boxes can bypass the
    // cross-group plane, but still need distinct output-word ownership.
    cout<<"source "<<tw<<"x"<<th<<" groups "<<q.tiles<<" whole "<<a.boxes()-q.split
        <<" split "<<q.split<<" updates "<<q.updates<<" compactB "<<12*q.split
        <<" partialB "<<12*q.updates<<" slots "<<q.tiles*tw*th<<" earlyError "<<q.early<<endl;
}
void trial(Size a){
    assert(a.admitted(1,1) && a.safe());
    auto rgba=source(a);
    auto gold=gather(a,rgba);
    assert(expand(a,gold)==control(a,rgba));
    cout<<"frame "<<a.w<<"x"<<a.h<<" cell "<<a.cw<<"x"<<a.ch
        <<" unique "<<a.boxes()<<" maxArea "<<a.bound()<<" pixels "<<a.pixels()
        <<" targetB "<<rgba.size()<<" transferB "<<gold.bytes()
        <<" gpuPeakPlusB "<<2*gold.bytes()<<" cpuBothB "<<rgba.size()+gold.bytes()<<endl;
    producer(a,rgba,gold,8,8);
    producer(a,rgba,gold,64,4);
    owner<1>(a,rgba,gold,false);
    owner<16>(a,rgba,gold,false);
    owner<64>(a,rgba,gold,false);
    owner<16>(a,rgba,gold,true);
    owner<64>(a,rgba,gold,true);
}
}
int main(){
    review::trial({3840,2160,480});
    review::trial({3839,2159,479});
    review::trial({4093,2159,480});
    review::trial({1920,1080,480});
    review::trial({311,701,93});
    review::trial({17,7,23});
    review::trial({512,65,8});
    cout<<"OK"<<endl;
}
