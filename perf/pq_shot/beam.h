#pragma once
// Same-host CPU trial. Only stock colour/pick words and discontinuities
// cross this boundary. No arrangement, ordinal history or oracle flags.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace pqbeam {
struct Point { double x,y; };
struct Edge { Point a,b; double weight; };
enum class Type : uint8_t { Zero,Constant,Boundary };
struct Record {
    std::array<uint16_t,8> raw{};
    uint32_t owner=0;
    Type type=Type::Constant;
    std::vector<Edge> edges;
};
struct Site {
    int x,y;
    std::array<Record,16> steps;
};

inline void demand(bool ok){
    if(!ok)throw std::runtime_error("beam handoff mismatch");
}
inline void verify(const std::vector<Site>& all){
    std::pair<int,int> previous{-1,-1};
    for(const auto& s:all){
        std::pair key{s.x,s.y};
        demand(s.x>=0&&s.x<1920&&s.y>=0&&s.y<1080&&key>previous);
        previous=key;
        for(const auto& d:s.steps){
            demand(d.type<=Type::Boundary&&(d.type==Type::Boundary)==!d.edges.empty());
            for(auto e:d.edges){
                auto unit=[](double x){return x>=0&&x<=1;};
                demand(unit(e.a.x)&&unit(e.a.y)&&unit(e.b.x)&&unit(e.b.y)&&
                       e.weight!=0&&unit(std::abs(e.weight)));
                demand(static_cast<long double>(e.a.x)*e.b.y>static_cast<long double>(e.a.y)*e.b.x);
            }
        }
    }
}
inline void compare(const std::vector<Site>& a,const std::vector<Site>& b){
    demand(a.size()==b.size());
    for(size_t i=0;i<a.size();++i){
        demand(a[i].x==b[i].x&&a[i].y==b[i].y);
        for(int j=0;j<16;++j){
            auto& l=a[i].steps[j];auto& r=b[i].steps[j];
            demand(l.raw==r.raw&&l.owner==r.owner&&l.type==r.type&&l.edges.size()==r.edges.size());
            for(size_t k=0;k<l.edges.size();++k){
                using Words=std::array<uint64_t,5>;
                demand(std::bit_cast<Words>(l.edges[k])==std::bit_cast<Words>(r.edges[k]));
            }
        }
    }
}
} // namespace pqbeam

#include "../c11/pq_incremental/n1/beam_wire.h"

namespace pqbeam {
using Header=std::array<uint32_t,4>;
constexpr uint32_t signature=0x42585131;
inline std::vector<Site> load(const char* path,int& first){
    std::ifstream in(path,std::ios::binary);
    Header h{};
    in.read(reinterpret_cast<char*>(h.data()),sizeof(h));
    demand(in&&h[0]==signature&&(h[1]==200||h[1]==535)&&h[2]==16200&&h[3]<1u<<28);
    first=int(h[1]);
    std::vector<uint8_t> data(h[3]);
    in.read(reinterpret_cast<char*>(data.data()),h[3]);
    demand(in&&in.peek()==EOF&&!in.bad());
    auto out=decode(data);
    demand(out.size()==h[2]);verify(out);
    return out;
}
inline void save(const char* path,int first,const std::vector<Site>& all){
    demand(path&&!std::filesystem::exists(path)&&all.size()==16200&&(first==200||first==535));
    verify(all);
    {
        auto data=encode(all);
        demand(data.size()<1u<<28);
        Header h{signature,uint32_t(first),uint32_t(all.size()),uint32_t(data.size())};
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(h.data()),sizeof(h));
        out.write(reinterpret_cast<const char*>(data.data()),std::streamsize(data.size()));
        out.close();demand(bool(out));
    }
    int actual=-1;
    compare(all,load(path,actual));demand(actual==first);
    std::cout<<"beamSaved first="<<first<<" sites="<<all.size()
             <<" recordBytes="<<all.size()*16*20<<" totalBytes="<<std::filesystem::file_size(path)
             <<" header="<<sizeof(Header)<<'\n';
}
} // namespace pqbeam
