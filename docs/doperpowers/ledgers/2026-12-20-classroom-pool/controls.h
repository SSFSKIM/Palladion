#pragma once
namespace room::pool {
namespace md=room::motion_detail;
namespace mm=room::moments;
using std::array;
using std::vector;
using std::cout;

// Compare replayed 912f03bd3 with a2146c97a (whole pairs only).
inline void previous(int f,long calls,long fallback,const md::Errors& e){
    struct Pin {int f;long calls,fallback;double total,hi;};
    constexpr Pin expected[]={
        {58,24655,0,13.050751014694,1.16834669095476},
        {59,25805,47,181.585868949425,4.0270850479439},
        {65,33064,308,755.49664667661,11.7958492855426},
        {77,36665,1039,1929.31125475685,9.90797905913175},
        {89,40464,615,1323.48448424548,10.9199564851778}
    };
    for(auto p:expected)if(p.f==f){
        check(calls==p.calls&&fallback==p.fallback&&std::abs(e.effect.sse-p.total)<1e-5&&
              std::abs(e.effect.hi-p.hi)<1e-5,"previous moment comparator changed");
        return;
    }
    throw std::invalid_argument("unknown moment pair");
}

// Supplied planner receives one occupancy mask per distinct class,
// the mandatory fallback mask and costs of reverting the whole pose.
template<class Select> inline void testMasks(Select select){
    vector<unsigned> keys;
    array<double,8> loss{};
    for(int j=1;j<=7;++j){
        keys.insert(keys.end(),j==7?5:4,1u<<j);
        loss[j]=.1*j;
    }
    // 29 classes. Reverting any of 1-6 saves no slots.
    check(select(keys,0,loss)==128,"wrong class-count fallback");
    keys.erase(keys.begin());keys.push_back(2u<<4); // 3 at j1, 5 at j5 and j7
    check(select(keys,0,loss)==32,"ignored cheaper lost mass");
    keys.back()|=2; // shared at j1: reverting only j5 cannot save its slot
    check(select(keys,0,loss)==128,"double-counted shared class savings");
    check(select({},254,loss)==254,"lost mandatory fallback");
}
template<class Groups,class Merge> inline void testMeans(Merge merge){
    // A low-mass outlier is cheaper to join than the two heavy,
    // slightly closer directions. Preserve the separately keyed one.
    Groups g;
    for(int i=0;i<4;++i){
        V dir=normalize({.1*(i==3?2:i),0,1});
        double m=i==2?.01:.33;
        g.push_back({Key{i==3?1:0,{0,0,1}},i,i,dir,m,dir*m,1});
    }
    merge(g,3);
    check(g.size()==3&&g[0].count==1&&g[1].count==2&&g[2].key.mesh==1&&
          std::abs(g[1].mass-.34)<1e-12,"lost weighted view split or merged across keys");
}
} // namespace room::pool
