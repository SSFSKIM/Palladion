#pragma once
// Same-host scratch exchange between CPU experiments. No engine schema,
// persistent identity or compression. The candidate gets no cell data.
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace pqfilm {
struct Point { double x,y; };
struct Cell {
    double t;
    std::vector<Point> polygon;
};
enum class Kind : uint8_t { Zero,Uniform,Line,Complex,Uncertain };
struct Step {
    std::array<uint16_t,8> raw{};
    uint32_t owner=0;
    bool certified=false;
    Kind kind=Kind::Uncertain;
    double x=0,y=0,b=0,opacity=0;
    std::vector<Cell> cells;
    double scale=1;
};
struct Site {
    int x,y;
    std::array<Step,16> steps;
};

namespace detail {
constexpr uint32_t magic=0x50465131;
constexpr uint32_t count=1920*1080/128;

inline void require(bool ok){
    if(!ok)throw std::runtime_error("invalid transmission exchange");
}
// No struct padding on disk. Decode one site at a time so the oracle
// need not hold the full unfiltered pair.
template<class Stream>
void field(Stream& s,auto& v){
    static_assert(std::is_trivially_copyable_v<std::remove_reference_t<decltype(v)>>);
    if constexpr(std::is_same_v<Stream,std::ifstream>)
        s.read(reinterpret_cast<char*>(&v),sizeof(v));
    else s.write(reinterpret_cast<const char*>(&v),sizeof(v));
    require(bool(s));
}
template<class Stream>
void row(Stream& s,auto& site){
    constexpr bool reading=std::is_same_v<Stream,std::ifstream>;
    field(s,site.x);field(s,site.y);
    for(auto& r:site.steps){
        field(s,r.raw);field(s,r.owner);
        uint8_t cert=r.certified;
        field(s,cert);require(cert<=1);
        if constexpr(reading)r.certified=cert;
        field(s,r.kind);require(r.kind<=Kind::Uncertain);
        field(s,r.scale);
        if(r.kind==Kind::Line){
            field(s,r.x);field(s,r.y);field(s,r.b);field(s,r.opacity);
        }
        uint64_t n=r.cells.size();
        field(s,n);require(n<=1048576);
        if constexpr(reading)r.cells.resize(n);
        for(auto& c:r.cells){
            field(s,c.t);
            uint64_t m=c.polygon.size();
            field(s,m);require(m>=3&&m<=1048576);
            if constexpr(reading)c.polygon.resize(m);
            for(auto& p:c.polygon){field(s,p.x);field(s,p.y);}
        }
    }
}
} // namespace detail

inline void write(const char* path,int first,const std::vector<Site>& all){
    using namespace detail;
    require(path&&!std::filesystem::exists(path)&&(first==200||first==535)&&all.size()==count);
    std::ofstream s(path,std::ios::binary);
    field(s,magic);field(s,first);field(s,count);
    for(const auto& item:all)row(s,item);
    s.close();require(bool(s));
}
} // namespace pqfilm
