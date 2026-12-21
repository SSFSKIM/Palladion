// Private eight-colour handoff for the two fixed SDK frames. MID
// carries a separate Screen selection at the opening, not a ninth
// display pose. LEFT aliases that selection to display pose zero.
#pragma once
#include "../../../pq_shot/beam.h"
#include "beam_patch.h"
#include <cstdio>

namespace pqbeam::eight {
namespace detail {
using U=uint32_t;
using View=std::span<const uint8_t>;
using Block=std::array<Record,8>;
constexpr size_t count=1440,prefix=20,literal=count*sizeof(U);
constexpr U left=0x314c3842,mid=0x314d3842; // B8L1 / B8M1
constexpr int64_t length=11760000;
inline int64_t start(int f){
    demand(f==0||f==1);
    return (200+f)*length;
}
inline int64_t expected(int f,int j,bool midpoint){
    demand(j>=0&&j<8);
    return start(f)+(2*j+int(midpoint))*length/16;
}

// Each opening has its own clock and length. An exact literal length
// selects uncompressed labels; shorter payloads are sorted XY runs.
// The run value is an absolute owner word: zero is meaningful.
inline int64_t readLabels(tape::Reader& r,int f,std::span<U> out){
    const auto tick=std::bit_cast<int64_t>(r.get(8));
    const auto n=size_t(r.get(2));
    demand(tick==start(f)&&n&&n<=literal&&n<=r.data.size()&&out.size()==count);
    tape::Reader block{r.data.first(n),{}};
    r.data=r.data.subspan(n);
    if(n==literal){
        for(auto& label:out)label=U(block.get(4));
    }else{
        for(size_t i=0;i<count;){
            const U run=block.var(),label=block.var();
            demand(run&&run<=count-i);
            std::fill_n(out.begin()+i,run,label);
            i+=run;
        }
    }
    demand(block.data.empty());
    return tick;
}

// Shared opening-only codec. No display records or display clock
// need to be allocated to send a selection before the first centre.
struct LabelWriter {
    tape::Writer w;
    size_t runs=0,rle=0,literals=0,labelBytes=0,labelScratch=0;
    void appendLabels(int f,int64_t tick,std::span<const U> labels){
        demand(tick==start(f)&&labels.size()==count);
        const size_t begin=w.out.size();
        tape::Writer packed;
        packed.out.reserve(literal);
        packed.cost.allocated=packed.out.capacity();
        for(size_t i=0;i<count;){
            size_t end=i+1;
            while(end<count&&labels[end]==labels[i])++end;
            packed.var(U(end-i));packed.var(labels[i]);
            i=end;++runs;
        }
        w.put(uint64_t(tick),8);
        if(packed.out.size()<literal){
            ++rle;w.put(packed.out.size(),2);
            for(auto v:packed.out)w.put(v,1);
        }else{
            ++literals;w.put(literal,2);
            for(auto label:labels)w.put(label,4);
        }
        labelBytes+=w.out.size()-begin;
        std::array<U,count> back{};
        tape::Reader check{View(w.out).subspan(begin),{}};
        demand(readLabels(check,f,back)==tick&&check.data.empty()&&
               std::equal(back.begin(),back.end(),labels.begin()));
        labelScratch=std::max(labelScratch,packed.cost.allocated+sizeof(back));
    }
};

struct Builder : LabelWriter {
    const bool midpoint;
    std::vector<Block> frame;
    int next=0;
    bool opened=false;
    size_t framePeak=0,auditEdges=0,auditTests=0;
    explicit Builder(bool m):midpoint(m),frame(count){
        w.put(m?mid:left,4);w.put(200,4);
        for(U v:{2u,8u,918u,344u,16u,90u})w.put(v,2);
        demand(w.out.size()==prefix);
    }
    void open(int f,int64_t tick,std::span<const U> labels){
        demand(midpoint&&!opened&&next%8==0&&f==next/8);
        appendLabels(f,tick,labels);
        opened=true;
    }

    void add(int f,int j,int64_t tick,std::span<const Record> rows){
        demand(tick==expected(f,j,midpoint)&&next==8*f+j&&opened==midpoint&&rows.size()==count);
        w.put(uint64_t(tick),8);
        for(size_t i=0;i<count;++i)frame[i][j]=rows[i];
        ++next;
        if(j!=7)return;
        size_t capacity=frame.capacity()*sizeof(Block);
        for(auto& block:frame){
            const size_t begin=w.out.size();
            repair::writeBlock(w,block.data());
            tape::Reader check{View(w.out).subspan(begin),{}};
            Block back{};
            repair::readBlock(check,back.data());
            demand(check.data.empty());
            size_t local=0;
            for(size_t k=0;k<8;++k){
                const auto& a=block[k];const auto& b=back[k];
                demand(a.raw==b.raw&&a.owner==b.owner&&a.type==b.type&&
                       tape::equal(a.edges,b.edges,check.cost));
                capacity+=a.edges.capacity()*sizeof(Edge);
                local+=b.edges.capacity()*sizeof(Edge);
            }
            auditEdges=std::max(auditEdges,local);
            auditTests+=check.cost.compares;
            block={};
        }
        framePeak=std::max(framePeak,capacity);
        opened=false;
    }
    View data()const{
        const auto& c=w.cost;
        demand(next==16&&!opened&&w.out.size()<(1u<<28));
        demand(w.out.size()==prefix+labelBytes+16*8+c.stock+c.owners+c.tags+c.geometry);
        return w.out;
    }
    void report()const{
        const auto& c=w.cost;
        std::cout<<"eightEncode arm="<<(midpoint?"MID":"LEFT")<<" bytes="<<w.out.size()
            <<" header_B="<<prefix<<" display_ticks_B="<<16*8
            <<" display_B="<<c.stock+c.owners+c.tags+c.geometry
            <<" raw_B="<<c.stock<<" owner_B="<<c.owners<<" tags_B="<<c.tags
            <<" geometry_B="<<c.geometry<<" opening_B="<<labelBytes
            <<" opening_runs="<<runs<<" opening_rle="<<rle<<" opening_literal="<<literals
            <<" label_scratch_B="<<labelScratch<<" frame_peak_B="<<framePeak
            <<" output_peak_B="<<c.allocated<<" growth_B="<<c.moved
            <<" audit_block_B="<<sizeof(Block)+auditEdges<<" audit_fans="<<auditTests
            <<" display_verified="<<16*count<<" label_verified="<<(rle+literals)*count<<'\n';
    }
};
} // namespace detail

class Writer {
    std::string path;
    detail::Builder builder;
public:
    Writer(const char* file,bool midpoint):path(file?file:""),builder(midpoint){
        demand(!path.empty()&&!std::filesystem::exists(path));
    }
    void open(int f,int64_t tick,std::span<const uint32_t> labels){
        builder.open(f,tick,labels);
    }
    void add(int f,int j,int64_t tick,std::span<const Record> rows){
        builder.add(f,j,tick,rows);
    }
    size_t finish(){
        auto bytes=builder.data();
        auto* file=std::fopen(path.c_str(),"wbx");
        if(!file)throw std::runtime_error("eight requires a new file");
        const auto n=std::fwrite(bytes.data(),1,bytes.size(),file);
        const auto closed=std::fclose(file);
        demand(!closed&&n==bytes.size()&&std::filesystem::file_size(path)==n);
        builder.report();
        return n;
    }
};

class Reader {
    std::vector<detail::Block> blocks;
    std::vector<uint32_t> labels;
    std::array<int64_t,2> starts{};
    std::array<int64_t,16> ticks{};
    size_t held=0;
    friend void controls();
    Reader(detail::View data,bool log){
        using namespace detail;
        tape::Reader r{data,{}};
        const auto tag=r.get(4);
        demand((tag==mid||tag==left)&&r.get(4)==200);
        for(U v:{2u,8u,918u,344u,16u,90u})demand(r.get(2)==v);
        if(tag==mid)labels.resize(2*count);
        blocks.resize(2*count);
        held=sizeof(*this)+blocks.capacity()*sizeof(Block)+labels.capacity()*sizeof(U);
        for(int f=0;f<2;++f){
            if(midpoint())starts[f]=readLabels(r,f,std::span(labels).subspan(f*count,count));
            for(int j=0;j<8;++j){
                auto& t=ticks[8*f+j];
                t=std::bit_cast<int64_t>(r.get(8));
                demand(t==expected(f,j,midpoint()));
            }
            if(!midpoint())starts[f]=ticks[8*f];
            for(size_t i=0;i<count;++i){
                auto& block=blocks[f*count+i];
                repair::readBlock(r,block.data());
                for(const auto& item:block)held+=item.edges.capacity()*sizeof(Edge);
            }
        }
        demand(r.data.empty());
        if(log)std::cout<<"eightDecode arm="<<(midpoint()?"MID":"LEFT")
            <<" packet_B="<<data.size()<<" decoded_B="<<held
            <<" opening_B="<<labels.capacity()*sizeof(U)<<" fans="<<r.cost.fans<<'\n';
    }
    static void frame(int f){demand(f==0||f==1);}
    static void step(int f,int j){frame(f);demand(j>=0&&j<8);}
public:
    explicit Reader(const char* file):Reader(repairPacket(file),true){}
    bool midpoint()const{return !labels.empty();}
    int64_t opening(int f)const{frame(f);return starts[f];}
    int64_t tick(int f,int j)const{step(f,j);return ticks[8*f+j];}
    int index(int f,int64_t flick)const{
        frame(f);
        for(int j=0;j<8;++j)if(ticks[8*f+j]==flick)return j;
        throw std::runtime_error("no display at this tick");
    }
    const Record& at(size_t i,int f,int j)const{
        step(f,j);demand(i<detail::count);
        return blocks[f*detail::count+i][j];
    }
    uint32_t label(size_t i,int f)const{
        frame(f);demand(i<detail::count);
        return midpoint()?labels[f*detail::count+i]:at(i,f,0).owner;
    }
    size_t bytes()const{return held;}
};

inline void controls(){
    using namespace detail;
    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid eight-pose input accepted");
    };
    std::array<uint32_t,count> labels{};
    std::vector<Record> slab(count);
    Builder m(true),l(false);
    constexpr int64_t base=2352000000,delta=1470000;
    reject([&]{m.add(0,0,base+delta/2,slab);});
    reject([&]{l.open(0,base,labels);});
    reject([&]{m.open(0,base+delta/2,labels);});
    reject([&]{m.open(0,base,std::span(labels).first(count-1));});
    reject([&]{l.add(0,0,base+delta/2,slab);});
    for(int f=0;f<2;++f){
        const int64_t t=base+f*8*delta;
        if(!f)labels.back()=UINT32_MAX;
        else for(size_t i=0;i<count;++i)labels[i]=UINT32_MAX-uint32_t(i);
        m.open(f,t,labels);
        labels.fill(0); // sender may immediately reuse the borrowed slab
        reject([&]{m.open(f,t,labels);});
        reject([&]{m.add(f,0,t,slab);});
        for(int j=0;j<8;++j){
            auto& r=slab.front();
            r={};r.owner=17+8*f+j;r.raw[5]=uint16_t(0x8000+j);
            if(j==1||j==2){
                r.type=Type::Boundary;
                r.edges={{{1,-0.},{1,1},-.25},{{1,1},{0,1},.5}};
            }
            m.add(f,j,t+j*delta+delta/2,slab);
            l.add(f,j,t+j*delta,slab);
        }
    }
    const Reader middle(m.data(),false),opening(l.data(),false);
    demand(middle.midpoint()&&!opening.midpoint());
    demand(middle.label(0,0)==0&&middle.at(0,0,0).owner==17&&opening.label(0,0)==17);
    demand(middle.label(count-1,0)==UINT32_MAX&&middle.label(0,1)==UINT32_MAX);
    demand(middle.label(count-1,1)==UINT32_MAX-(count-1));
    demand(m.rle==1&&m.literals==1);
    for(int f=0;f<2;++f){
        const int64_t t=base+f*8*delta;
        demand(middle.opening(f)==t&&opening.opening(f)==t);
        reject([&]{middle.index(f,t);});
        for(int j=0;j<8;++j){
            const auto& r=middle.at(0,f,j);
            demand(middle.index(f,t+j*delta+delta/2)==j&&opening.index(f,t+j*delta)==j);
            demand(r.owner==uint32_t(17+8*f+j)&&r.raw[5]==0x8000+j);
            if(j==1||j==2)demand(r.edges.size()==2&&std::signbit(r.edges[0].a.y));
            else demand(r.edges.empty());
        }
    }
    reject([&]{middle.at(count,0,0);});
    reject([&]{Reader bad(m.data().first(m.data().size()-1),false);});
    std::cout<<"eightControl separate=1 alias=1 wrong_time=1 omitted=1"
             <<" zero=1 max=1 rle=1 literal=1 signed_zero=1 truncated=1\n";
}
} // namespace pqbeam::eight
