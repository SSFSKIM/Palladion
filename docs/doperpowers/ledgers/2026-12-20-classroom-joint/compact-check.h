#pragma once
// Comparison only. Neither fresh inputs nor the audit copy of B are
// available to the receiver when it constructs the C publication.
namespace room::chain {
namespace rv=revision;
namespace bt=beam_trial;
using std::array;
using std::vector;
using std::cout;
using rv::Pair;
using rv::Frame;
using rv::Pick;

inline bool equal(const Frame& a,const Frame& b){
    return a.selected==b.selected&&rv::same(a.linear,b.linear)&&rv::same(a.codes,b.codes);
}
inline uint16_t difference(const pqbeam::Site& a,const pqbeam::Site& b){
    check(a.x==b.x&&a.y==b.y,"chain address mismatch");
    uint16_t bits=0;
    for(int j=0;j<16;++j)if(!rv::same(a.steps[j],b.steps[j]))bits|=uint16_t(1u<<j);
    return bits;
}
struct Audit {
    vector<size_t> index;
    vector<uint16_t> masks;
    rv::RefillAudit queried;

    size_t maskBytes()const{
        return sizeof(index)+sizeof(masks)+index.capacity()*sizeof(size_t)+masks.capacity()*sizeof(uint16_t);
    }
    uint16_t next(size_t i,size_t& cursor)const{
        if(cursor==index.size()||index[cursor]!=i)return 0;
        return masks[cursor++];
    }
};

// Check both links against independent files, including a return to
// A. Comparing just A and C would hide the move and its reversal.
struct Changes {
    long ab=0,bc=0,ac=0,both=0,returned=0,sameSlots=0,revertedSlots=0;
    void add(uint16_t x,uint16_t y,uint16_t z){
        ab+=x!=0;bc+=y!=0;ac+=z!=0;
        both+=x&&y;returned+=x&&y&&!z;
        sameSlots+=std::popcount(unsigned(x&y));
        revertedSlots+=std::popcount(unsigned(x&y&~z));
    }
    void print()const{
        cout<<"compactOverlap changedAB="<<ab<<" changedBC="<<bc<<" changedAC="<<ac
            <<" both="<<both<<" returned="<<returned
            <<" slotsBoth="<<sameSlots<<" slotsReturned="<<revertedSlots<<'\n';
    }
};
inline void checkControls(){
    pqbeam::Site a{},b{};
    b.steps[0].owner=17;
    b.steps[15].raw[6]=1;
    auto c=b;c.steps[0].owner=0;
    Changes t;
    t.add(difference(a,b),difference(b,c),difference(a,c));
    check(difference(a,b)==0x8001&&t.both==1&&!t.returned&&t.revertedSlots==1,
          "missed change relative to B");
    Frame x{},y{};y.linear.edit.y=-0.;
    check(!equal(x,y),"linear audit omitted");
    y=x;y.selected.screen=true;
    check(!equal(x,y),"tag lost in comparison");
}
} // namespace room::chain
