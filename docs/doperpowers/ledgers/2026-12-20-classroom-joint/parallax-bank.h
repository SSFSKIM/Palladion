#pragma once
// Private CPU probe after parallax-display.h. One immutable pose after
// seal; matching the tick, scene and transmission is the caller's job.
#include <bit>
#include <memory>

namespace room::refine {
class Bank {
    static constexpr int sites=sweep::count,blocks=(sites+63)/64;
    using Word=std::uint64_t;
    using Row=std::array<Word,9>; // base RGB, edit RGB, alpha, target, gain
    using Slab=std::array<Row,sites>;
    static_assert(sizeof(Light)==sizeof(Row)&&sizeof(V)==3*sizeof(Word));
    static_assert(9*sites<=65535);
    static constexpr Word one=std::bit_cast<Word>(1.);

    // Three bit planes: palette codes 0..3, RGB, RGB+alpha, full.
    // Literal displacement from the block start needs only three
    // popcounts, even if neighbouring sites have different widths.
    struct Block {
        Word literal=0,lo=0,hi=0;
        void mark(Word bit,int code){
            if(code&4)literal|=bit;
            if(code&1)lo|=bit;
            if(code&2)hi|=bit;
        }
        int width(Word bit)const{
            if(!(literal&bit))return 0;
            return hi&bit?9:lo&bit?4:3;
        }
        int before(Word bit)const{
            Word mask=literal&(bit-1);
            return 3*std::popcount(mask)+std::popcount(mask&lo)+6*std::popcount(mask&hi);
        }
    };

    struct Packed {
        std::array<Row,4> palette{};
        std::array<Block,blocks> tags{};
        std::array<std::uint16_t,blocks> start{};
        int words=0;
        std::unique_ptr<Word[]> payload;

        // Opaque and sky sites arrive as Light{}.
        // Cancel groups of four distinct nonzero values: any value
        // occurring in >1/4 of those sites must survive. A rare nominee
        // only costs space; every use still compares all nine words.
        void nominate(const Slab& slab){
            int votes[4]{};
            for(const auto& x:slab){
                if(x==palette[0])continue;
                int at=0;
                for(int j=1;j<=3;++j){
                    if(!votes[j])at=j;
                    else if(x==palette[j]){at=j;break;}
                }
                if(at){
                    if(!votes[at])palette[at]=x;
                    ++votes[at];
                }else for(int j=1;j<=3;++j)--votes[j];
            }
        }
        int code(const Row& x)const{
            for(int k=0;k<4;++k)if(x==palette[k])return k;
            if(x[7]||x[8]||x[0]!=x[3]||x[1]!=x[4]||x[2]!=x[5])return 6;
            return x[6]==one?4:5;
        }
        bool encode(const Slab& slab){
            nominate(slab);
            for(int i=0;i<sites;++i){
                if(i%64==0)start[i/64]=std::uint16_t(words);
                auto& block=tags[i/64];
                Word bit=Word{1}<<(i%64);
                block.mark(bit,code(slab[i]));
                words+=block.width(bit);
            }
            if(bytes()>=sizeof(Slab))return false;
            if(!words)return true;
            payload=std::make_unique<Word[]>(words);
            int pos=0;
            for(int i=0;i<sites;++i){
                int n=tags[i/64].width(Word{1}<<(i%64));
                if(!n)continue;
                std::copy_n(slab[i].begin(),n==9?9:3,payload.get()+pos);
                if(n==4)payload[pos+3]=slab[i][6];
                pos+=n;
            }
            check(pos==words,"bank literal length");
            return true;
        }
        Row read(int i)const{
            const auto& b=tags[i/64];
            Word bit=Word{1}<<(i%64);
            int n=b.width(bit);
            if(!n)return palette[int(bool(b.lo&bit))+2*int(bool(b.hi&bit))];
            int at=start[i/64]+b.before(bit);
            check(at+n<=words,"bank literal address");
            Row x{};
            std::copy_n(payload.get()+at,n==9?9:3,x.begin());
            if(n!=9){
                x[3]=x[0];x[4]=x[1];x[5]=x[2];
                x[6]=n==4?payload[at+3]:one;
            }
            return x;
        }
        size_t bytes()const{return sizeof(*this)+size_t(words)*sizeof(Word);}
    };

    struct State {
        std::unique_ptr<Slab> dense=std::make_unique<Slab>();
        std::unique_ptr<Packed> packed;
        int next=0;
        bool sealed=false;
    };
    std::unique_ptr<State> state;
    friend void bankControls();
public:
    void put(int i,const Light& x){
        check(i>=0&&i<sites&&i==(state?state->next:0),"out-of-order bank write");
        if(!state)state=std::make_unique<State>();
        (*state->dense)[i]=std::bit_cast<Row>(x);
        ++state->next;
    }
    void seal(){
        check(state&&state->next==sites&&!state->sealed,"unfinished or sealed bank");
        auto packed=std::make_unique<Packed>();
        if(packed->encode(*state->dense)){
            state->packed=std::move(packed);
            state->dense.reset();
        }
        state->sealed=true;
    }
    Light get(int i)const{
        check(state&&state->sealed&&i>=0&&i<sites,"invalid bank read");
        return std::bit_cast<Light>(state->packed?state->packed->read(i):(*state->dense)[i]);
    }
    // Inclusive live storage. During seal the packed version can briefly
    // coexist with the one 103,680-byte staging slab. No allocator model.
    size_t bytes()const{
        if(!state)return sizeof(*this);
        return sizeof(*this)+sizeof(State)+(state->packed?state->packed->bytes():sizeof(Slab));
    }
};

inline void bankControls(){
    auto reject=[](auto op){
        try{op();}catch(const std::runtime_error&){return;}
        check(false,"bank admitted invalid lifetime or address");
    };
    Bank b;
    check(b.bytes()==sizeof(Bank),"eager bank storage");
    reject([&]{b.put(1,{});});
    reject([&]{b.seal();});
    reject([&]{(void)b.get(0);});
    auto sample=[](int i){
        Light x;
        if(i%5==0)return x;
        x.alpha=1;x.base=x.edit={.25,.5,0};
        if(i%3==0)return x;
        x.base.x=x.edit.x=double(i+1);
        switch(i%7){
        case 0:x.edit.z=-0.;break;
        case 1:x.alpha=-0.;break;
        case 2:x.target=-0.;break;
        case 3:x.gain=-0.;break;
        case 4:x.alpha=.75;break;
        case 5:x.base.y=x.edit.y=-0.;break;
        }
        return x;
    };
    for(int i=0;i<Bank::sites;++i)b.put(i,sample(i));
    reject([&]{b.put(0,{});});
    reject([&]{(void)b.get(0);});
    b.seal();
    reject([&]{b.seal();});
    reject([&]{(void)b.get(Bank::sites);});
    check(b.state->packed&&b.bytes()<sizeof(Bank::Slab),"bank failed to pack mixed widths");
    Bank moved=std::move(b);
    for(int k=0;k<Bank::sites;++k){
        int i=(719*k)%Bank::sites;
        check(parallax::sameLight(moved.get(i),sample(i)),"bank mixed-width rank drift");
    }
    auto unique=[](int i){
        Light x;
        x.base={.1,.3,double(i)};x.edit={.5,.7,.9};
        x.alpha=.875;x.target=.5;x.gain=.125;
        return x;
    };
    for(int i=0;i<Bank::sites;++i)b.put(i,unique(i));
    b.seal();
    check(!b.state->packed,"missing dense bank fallback");
    auto compact=moved.bytes();
    moved=std::move(b);
    for(int i=Bank::sites-1;i>=0;--i)
        check(parallax::sameLight(moved.get(i),unique(i)),"bank dense drift");
    for(int i=0;i<Bank::sites;++i)b.put(i,{});
    b.seal();
    check(b.state->packed&&!b.state->packed->words&&parallax::sameLight(b.get(Bank::sites-1),{}),
          "opaque bank literal");
    std::cout<<"bankControls sites="<<Bank::sites<<" empty_B="<<sizeof(Bank)
             <<" mixed_B="<<compact<<" dense_B="<<moved.bytes()<<" opaque_B="<<b.bytes()
             <<" signedZero=1 move=1 order=1\n";
}
} // namespace room::refine
