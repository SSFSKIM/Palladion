#pragma once
// Negative size control: literal address, tags and five doubles per fan.
#include <cstring>
namespace pqbeam {
inline std::vector<uint8_t> encode(const std::vector<Site>& sites){
    std::vector<uint8_t> bytes;
    auto put=[&](auto v){
        auto b=std::bit_cast<std::array<uint8_t,sizeof(v)>>(v);
        bytes.insert(bytes.end(),b.begin(),b.end());
    };
    put(uint32_t(sites.size()));
    for(auto& s:sites){
        put(s.x);put(s.y);
        for(auto& r:s.steps){
            put(r.raw);put(r.owner);put(r.type);put(uint32_t(r.edges.size()));
            for(auto e:r.edges)put(e);
        }
    }
    return bytes;
}
inline std::vector<Site> decode(std::span<const uint8_t> data){
    auto get=[&](auto& v){
        demand(data.size()>=sizeof(v));
        std::memcpy(&v,data.data(),sizeof(v));data=data.subspan(sizeof(v));
    };
    uint32_t n=0;get(n);demand(n<=16200);
    std::vector<Site> all(n);
    for(auto& s:all){
        get(s.x);get(s.y);
        for(auto& r:s.steps){
            get(r.raw);get(r.owner);get(r.type);
            uint32_t k=0;get(k);demand(k<=data.size()/sizeof(Edge));
            r.edges.resize(k);
            for(auto& e:r.edges)get(e);
        }
    }
    demand(data.empty());
    return all;
}
} // namespace pqbeam
