// Dense PQ_ARCHIVE comparison. Include only after beam_patch.h.
// Positions are stable. Offsets, unlike pointers, also survive a move
// or independent copy of the complete resident generation.
#pragma once
#include <cstring>
#include <memory>

namespace pqbeam::slab {
using B=uint8_t;
using U=tape::U;
using View=std::span<const B>;
constexpr size_t limit=1u<<28;

struct Head {
    U header,end;
    U key()const{return header>>8;}
};
static_assert(sizeof(Head)==8);
struct Ref {
    U header,length;
    const B* start;
    U key()const{return header>>8;}
    U flags()const{return header&255;}
    View body()const{return {start,length};}
};

struct Index {
    std::vector<Head> rows;
    size_t size()const{return rows.size();}
    auto begin()const{return rows.begin();}
    auto end()const{return rows.end();}
    size_t headers()const{return rows.capacity()*sizeof(Head);}
    size_t offset(size_t i)const{return i?rows[i-1].end:0;}
    size_t used()const{return offset(size());}
    Ref view(const B* base,size_t i)const{
        const auto h=rows[i];
        const auto first=offset(i);
        return {h.header,U(h.end-first),first<h.end?base+first:nullptr};
    }
    void push(U key,U mode,size_t length){
        const size_t start=used();
        demand(key<tape::positions&&mode<64&&length<=limit-start);
        rows.push_back({(key<<8)|mode,U(start+length)});
    }
};

struct Directory:Index {
    size_t capacityBytes=0;
    std::unique_ptr<B[]> bytes;
    Directory()=default;
    Directory(Directory&&)noexcept=default;
    Directory& operator=(Directory&&)noexcept=default;
    Directory(const Directory& r):Index(r){
        allocate(r.capacityBytes);
        if(capacityBytes)std::memcpy(bytes.get(),r.bytes.get(),capacityBytes);
    }
    Directory& operator=(const Directory& r){return *this=Directory(r);}
    void allocate(size_t n){
        demand(n<=limit);
        if(n)bytes=std::make_unique_for_overwrite<B[]>(n);
        capacityBytes=n;
    }
    size_t allocations()const{return bool(rows.capacity())+bool(bytes);}
    Ref operator[](size_t i)const{return view(bytes.get(),i);}
    Ref at(size_t i)const{
        if(i>=size())throw std::out_of_range("beam slab index");
        return (*this)[i];
    }
};

// Forward packets have unknown output sizes. Grow a temporary contiguous
// set of changed bodies only. Replay never constructs this buffer.
struct Pending:Index {
    std::vector<B> data;
    size_t count=0,payload=0,resident=0,tails=0;
    size_t growth=0,overlap=0,allocations=0;
    void reserve(size_t bound){rows.reserve(bound);allocations+=bound!=0;}
    void append(size_t pos,Ref live,U flags,View body){
        push(U(pos),flags,body.size());
        if(used()>data.capacity()){
            growth+=data.size();overlap=std::max(overlap,data.capacity());
            const auto cap=std::max(used(),std::max<size_t>(4096,2*data.capacity()));
            data.reserve(std::min(cap,limit));
            ++allocations;
        }
        if(!body.empty())data.insert(data.end(),body.begin(),body.end());
        ++count;
        payload=data.size();
        resident=resident-live.length+body.size();
        tails=tails-(live.length!=0)+!body.empty();
    }
    Ref operator[](size_t i)const{return view(data.data(),i);}
};

struct Bill {
    size_t held=0,ranges=0,copied=0,repacked=0;
    size_t staging=0,stagingAlloc=0,growth=0,overlap=0;
    size_t target=0,headers=0,offsetReads=0;
    void print(const char* label)const{
        std::cout<<"beamSlab stage="<<label<<" held="<<held<<" runs="<<ranges
            <<" heldCopy_B="<<copied<<" changedCopy_B="<<repacked
            <<" slotWrite_B="<<headers<<" target_B="<<target
            <<" priorOffsetRead_B="<<offsetReads
            <<" staging_B="<<staging<<" stagingAllocs="<<stagingAlloc
            <<" stagingGrowthCopy_B="<<growth<<" stagingOverlap_B="<<overlap<<'\n';
    }
};

// Build the successor directly in position order. Only unchanged runs
// require copying during replay. Publication is a no-throw ownership move.
class Generation {
    const Directory& live;
    const size_t expected;
    size_t changes=0,filled=0;
    void carry(size_t to){
        const size_t first=fresh.size();
        demand(first<=to&&to<=live.size());
        if(first==to)return;
        const size_t old=live.offset(first),start=filled;
        const size_t len=live.offset(to)-old;
        bill.offsetReads+=(1+size_t(first!=0))*sizeof(U);
        demand(len<=expected-start);
        // Payloads are contiguous in both generations, but offsets
        // after changed lengths may differ. Rebase even empty slots.
        if(len)std::memcpy(fresh.bytes.get()+start,live.bytes.get()+old,len);
        for(size_t i=first;i<to;++i){
            const auto row=live.rows[i];
            fresh.rows.push_back({row.header,U(start+(row.end-old))});
        }
        bill.held+=to-first;
        ++bill.ranges;
        bill.copied+=len;
        filled+=len;
    }
public:
    Directory fresh;
    Bill bill;
    size_t count=0,payload=0,tails;
    Generation(const Directory& source,size_t n,size_t nonempty)
        :live(source),expected(n),tails(nonempty){}
    void reserve(size_t n){
        demand(n<=live.size()&&expected<=limit);
        changes=n;
        if(!n)return;
        fresh.rows.reserve(live.size());
        fresh.allocate(expected);
        bill.target=expected+fresh.headers();
    }
    B* target(size_t pos,Ref old,U flags,U length){
        demand(count<changes&&pos<live.size());
        carry(pos);
        const size_t start=filled;
        demand(flags<64&&length<=expected-start);
        filled+=length;
        fresh.rows.push_back({(old.key()<<8)|flags,U(filled)});
        bill.offsetReads+=(pos!=0)*sizeof(U);
        ++count;
        payload+=length;
        tails=tails-(old.length!=0)+(length!=0);
        return length?fresh.bytes.get()+start:nullptr;
    }
    void finish(){
        demand(count==changes);
        if(!count){demand(live.used()==expected);return;}
        carry(live.size());
        demand(filled==expected&&fresh.used()==expected&&bill.copied+payload==expected&&
               fresh.size()==live.size()&&count+bill.held==live.size());
        bill.headers=fresh.size()*sizeof(Head);
    }
    void forward(const Pending& pending){
        reserve(pending.count);
        for(size_t i=0;i<pending.count;++i){
            const auto item=pending[i];
            const auto pos=item.key();
            auto* dst=target(pos,live.at(pos),item.flags(),item.length);
            if(item.length)std::memcpy(dst,item.start,item.length);
        }
        finish();
        demand(payload==pending.payload&&tails==pending.tails);
        bill.repacked=payload;
        bill.staging=sizeof(pending)+pending.headers()+pending.data.capacity();
        bill.stagingAlloc=pending.allocations;
        bill.growth=pending.growth;
        bill.overlap=pending.overlap;
    }
    void publish(Directory& out,size_t& bytes,size_t& nonempty,auto& work)noexcept{
        work.slab=bill;
        work.allocated=fresh.allocations();
        work.released=count?live.allocations():0;
        if(count){
            bytes=expected;
            nonempty=tails;
            out=std::move(fresh);
        }
    }
};
} // namespace pqbeam::slab
