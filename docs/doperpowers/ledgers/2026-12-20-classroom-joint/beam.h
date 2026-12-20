#pragma once
#include "../../../../perf/pq_shot/beam.h"

// No reference type or admission state in the playback path. In
// particular, loading these records cannot invoke film::selected.
namespace room::beam {
class Pair {
public:
    int first=-1;
    std::vector<Pixel> sites;
    const std::vector<pqbeam::Site>& data()const{return records;}
    Pair(std::vector<pqbeam::Site>&& source,int start):first(start),records(std::move(source)){
        pqbeam::verify(records);
        index();
    }
    explicit Pair(const char* file):records(pqbeam::load(file,first)){index();}
private:
    void index(){
        for(auto& item:records)sites.emplace_back(item.x,item.y);
    }
public:
    const pqbeam::Record& step(size_t i,int f,int j)const{
        check(f>=0&&f<2&&j>=0&&j<8,"beam address");
        return records.at(i).steps[8*f+j];
    }
    link::Decoded read(size_t i,int f,int j)const{
        const auto& r=step(i,f,j);
        auto h=[&](int k){return double(std::bit_cast<_Float16>(r.raw[k]));};
        return {{{h(0),h(1),h(2)},h(3),{h(4),h(5),h(6),h(7)}},{0,0,-1},0,false};
    }
    boundary::Edges edges(size_t i,int f,int j)const{
        auto& src=step(i,f,j).edges;
        boundary::Edges out;
        out.reserve(src.size());
        for(auto e:src)out.push_back({{e.a.x,e.a.y},{e.b.x,e.b.y},e.weight});
        return out;
    }
private:
    std::vector<pqbeam::Site> records;
};
} // namespace room::beam
