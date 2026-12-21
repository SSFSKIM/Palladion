#pragma once
// Private PQ_ARCHIVE arm. Each edge parks its displaced colours, not
// both versions. On traversal exchange them with the live donor in
// ordinal order. A full RGB XOR obscures repeated *one-sided* paint.
#include <algorithm>
#include <array>
#include <bit>
#include <memory>

namespace room::scatter {
class LightLog {
    friend void lightLogControls();
    using B=std::uint8_t;
    using U=std::uint64_t;
    using RGB=std::array<U,3>;
    using Value=ink::Value;
    static RGB bits(V x){return std::bit_cast<RGB>(x);}
    static constexpr size_t limit=32400,block=512;
    struct Chunk {std::unique_ptr<B[]> data;std::uint16_t size=0;};
    std::array<Chunk,(limit+block-1)/block> chunks{};

    // A dictionary belongs to one traversal, not a chunk. No encoding
    // of the donor needs to reproduce bytes from a previous traversal.
    struct Dict {
        std::array<U,4096> words{};
        std::array<RGB,64> triples{};
        static unsigned index(U x){return unsigned(((x^(x>>32))*0x9e3779b97f4a7c15ULL)>>52);}
        static unsigned line(const RGB& x){
            return index(x[0]^std::rotl(x[1],21)^std::rotl(x[2],42))>>6;
        }
        void learn(RGB x){
            triples[line(x)]=x;
            for(U v:x)words[index(v)]=v;
        }
    };
    struct Writer {
        Dict dict;
        // Two tags and up to six full binary64 literals per endpoint.
        std::array<B,50*block> out;
        size_t used=0;
        void put(U x,unsigned n){
            for(unsigned k=0;k<n;++k)out[used++]=B(x>>(8*k));
        }
    };
    struct Bill {
        size_t unchanged=0,second=0,repeat=0,copy=0,refs=0,shorts=0,full=0;
        size_t read=0,written=0,overlap=0,peak=0;
        void print(const char* label,const char* path,size_t scratch)const{
            std::cout<<"archiveLightPass edge="<<label<<" path="<<path
                <<" unchanged="<<unchanged<<" second="<<second<<" repeatedRGB="<<repeat
                <<" sameChannel="<<copy<<" refs12="<<refs<<" literal56="<<shorts
                <<" literal64="<<full<<" read_B="<<read<<" written_B="<<written
                <<" scratch_B="<<scratch<<" replaceOverlap_B="<<overlap
                <<" peakWithScratch_B="<<peak<<'\n';
        }
    };
    Bill build,undo,redo;
    std::unique_ptr<Writer> writer;
    std::unique_ptr<Dict> reader;
    enum Phase {Writing,Ready,Reading} phase=Writing;
    size_t count=0,payload=0,cursor=0,offset=0,passes=0,readBytes=0,writeBytes=0;
    Bill& bill(){return phase==Writing?build:passes%2?redo:undo;}

    // A zero endpoint tag means unchanged. Otherwise bit 7 requests a
    // second colour (predicted by the restored base); bit 6 references a
    // whole triple. Other tags give two bits/channel: same as predictor,
    // 12-bit dictionary index, common 0x3f high byte, or all eight bytes.
    void pack(RGB x,RGB predictor,unsigned tag,Bill& m){
        auto& w=*writer;
        const auto slot=Dict::line(x);
        if(w.dict.triples[slot]==x){
            ++m.repeat;
            w.put(tag|64|slot,1);return;
        }
        U refs=0;
        unsigned shift=0;
        for(int k=0;k<3;++k){
            if(x[k]==predictor[k]){++m.copy;continue;}
            unsigned p=Dict::index(x[k]);
            if(w.dict.words[p]==x[k]){
                tag|=1u<<(2*k);refs|=U(p)<<shift;shift+=12;++m.refs;
            }else if((x[k]>>56)==0x3f){tag|=2u<<(2*k);++m.shorts;}
            else{tag|=3u<<(2*k);++m.full;}
        }
        w.put(tag,1);w.put(refs,(shift+7)/8);
        for(int k=0;k<3;++k)if(tag&(2u<<(2*k)))w.put(x[k],7+((tag>>(2*k))&1u));
        w.dict.learn(x);
    }
    void park(const Value& displaced,const Value& live){
        auto& m=bill();
        const RGB a=bits(displaced.base),b=bits(displaced.edit),p=bits(live.base);
        if(a==p&&b==bits(live.edit)){
            ++m.unchanged;writer->put(0,1);return;
        }
        // If only edit changes, reserve the base marker even when the
        // parked colours coincide: tag zero is the whole-endpoint no-op.
        const bool second=a!=b||a==p;
        pack(a,p,second?128:0,m);
        if(second){++m.second;pack(b,a,0,m);}
    }
    U get(const Chunk& c,unsigned n){
        check(offset+n<=c.size,"short archived light block");
        U x=0;
        for(unsigned k=0;k<n;++k)x|=U(c.data[offset++])<<(8*k);
        return x;
    }
    RGB unpack(const Chunk& c,RGB x,unsigned tag){
        if(tag&64)return reader->triples[tag&63];
        unsigned n=std::popcount(tag&~(tag>>1)&0x15u);
        U refs=get(c,(12*n+7)/8);
        for(int k=0;k<3;++k){
            unsigned mode=(tag>>(2*k))&3;
            if(mode==1){x[k]=reader->words[refs&4095];refs>>=12;}
            else if(mode==2)x[k]=(U(0x3f)<<56)|get(c,7);
            else if(mode==3)x[k]=get(c,8);
        }
        reader->learn(x);
        return x;
    }
    void flush(size_t index){
        auto& c=chunks[index];
        auto& m=bill();
        check(c.size==offset,"unconsumed linear block");
        const size_t n=writer->used;
        check(n&&n<=writer->out.size(),"archived linear extent");
        auto replacement=std::make_unique_for_overwrite<B[]>(n);
        std::copy_n(writer->out.data(),n,replacement.get());
        m.peak=std::max(m.peak,bytes()+n);
        m.overlap=std::max(m.overlap,size_t(c.size));
        m.read+=c.size;m.written+=n;
        payload=payload-c.size+n;
        c.data=std::move(replacement);c.size=std::uint16_t(n);
        offset=writer->used=0;
    }

public:
    void append(const Value& before,const Value& after){
        check(phase==Writing&&count<limit,"invalid linear archive append");
        if(!writer)writer=std::make_unique<Writer>();
        park(before,after);
        if(++count%block==0)flush(count/block-1);
    }
    void seal(){
        check(phase==Writing,"duplicate linear archive seal");
        if(count%block)flush(count/block);
        writer.reset();phase=Ready;
    }
    void reset(){
        check(phase==Ready,"unfinished linear archive");
        phase=Reading;cursor=0;bill()={};
        if(count){
            reader=std::make_unique<Dict>();
            writer=std::make_unique<Writer>();
        }
    }
    Value flip(const Value& current){
        check(phase==Reading&&cursor<count,"linear archive overread");
        const auto index=cursor/block;
        const Chunk& c=chunks[index];
        unsigned tag=unsigned(get(c,1));
        Value restored=current;
        if(tag){
            const RGB a=unpack(c,bits(current.base),tag&127);
            const RGB b=tag&128?unpack(c,a,unsigned(get(c,1))):a;
            restored={std::bit_cast<V>(a),std::bit_cast<V>(b)};
        }
        park(current,restored);
        ++cursor;
        if(cursor%block==0||cursor==count)flush(index);
        return restored;
    }
    void finish(){
        check(phase==Reading&&cursor==count&&!offset&&bill().written==payload,
              "incomplete linear archive");
        readBytes+=bill().read;writeBytes+=payload;
        writer.reset();reader.reset();++passes;phase=Ready;
    }
    size_t bytes()const{
        return sizeof(*this)+payload+(writer?sizeof(Writer):0)+(reader?sizeof(Dict):0);
    }
    void print(const char* label)const{
        check(phase==Ready,"linear archive not sealed");
        std::cout<<"returnLight edge="<<label<<" archive=1 entries="<<count
            <<" object_B="<<sizeof(*this)<<" payload_B="<<payload<<" held_B="<<bytes()
            <<" passes="<<passes<<" read_B="<<readBytes<<" rewritten_B="<<writeBytes
            <<" block="<<block<<" dict_B="<<sizeof(Dict)<<'\n';
        build.print(label,"build",count?sizeof(Writer):0);
        const size_t scratch=count?sizeof(Writer)+sizeof(Dict):0;
        if(passes)undo.print(label,"lastUndo",scratch);
        if(passes>1)redo.print(label,"lastRedo",scratch);
    }
};

inline void lightLogControls(){
    LightLog empty;
    empty.seal();empty.reset();empty.finish();
    auto reject=[](auto fn){
        try{fn();}catch(const std::runtime_error&){return;}
        throw std::logic_error("invalid archive operation accepted");
    };
    using Value=ink::Value;
    // Asymmetric populations: constant donor vs changing material.
    // Exercise both meanings of a copied base (edit-only versus no-op),
    // a signed-zero join, dictionary reuse and a short trailing block.
    auto pair=[](int i)->std::pair<Value,Value>{
        V a{.25,.375,.5},b{.125,.625,.875};
        double u=(i+1)/2048.;
        V x{u,std::nextafter(u,1.),-0.};
        switch(i%11){
        case 0:return {{a,a},{b,b}};
        case 1:return {{a,b},{a,a}};
        case 2:return {{a,a},{a,b}};
        case 3:return {{a,b},{a,b}};
        case 4:return {{{a.z,a.x,a.y},b},{x,b}};
        case 5:return {{{-0.,0.,0.},{}},{{},{0.,-0.,0.}}};
        case 6:return {{a,b},{b,a}};
        default:return {{a,a},{x,b}};
        }
    };
    LightLog edge;
    constexpr int n=2*LightLog::block+1;
    reject([&]{edge.reset();});
    for(int i=0;i<n;++i){
        auto [a,b]=pair(i);
        edge.append(a,b);
    }
    edge.seal();
    check(edge.build.unchanged&&edge.build.second&&edge.build.refs&&edge.build.full&&
          edge.build.repeat&&edge.build.shorts,"missing archive control path");
    reject([&]{edge.append({},{});});
    reject([&]{edge.flip({});});
    const auto original=edge.bytes();
    for(bool undo:{true,false,true,false}){
        edge.reset();
        reject([&]{edge.reset();});
        reject([&]{edge.finish();});
        for(int i=0;i<n;++i){
            auto [a,b]=pair(i);
            check(revision::same(edge.flip(undo?b:a),undo?a:b),"displaced linear bits");
        }
        reject([&]{edge.flip({});});
        edge.finish();
        check(undo?edge.bytes()>original:edge.bytes()==original,"archive rotation extent");
    }
    std::cout<<"lightLogControls archive=1 signedZero=1 nextafter=1 material=1"
             <<" empty=1 partialBlock=1 rotations=4\n";
}
} // namespace room::scatter
