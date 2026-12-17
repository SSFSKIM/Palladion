#pragma once
using Pic=array<Row,8>;
// Oracle single-vector baseline: even give it the true *current*
// front velocity, rather than looking it up in an old flattened image.
Pic warp(const Shot& s) {
    Pic a;
    for(int j=0;j<8;j++) for(int x=0;x<n;x++)
        a[j][x]=direct(s,(x-j*direct(s,x,j).v+4*n)%n,0).value;
    return a;
}
// Retain the opening fragments through first opaque plus k behind.
// Scatter to exact integer positions, then resolve in current order.
Pic gather(const Shot& s,int hidden,bool update,WorkLog& w) {
    using Order=vector<pair<int,int>>;
    array<Order,n> src;
    for(int x=0;x<n;x++) {
        auto& h=src[x];
        for(int i=0;i<int(s.size());i++) if(s[i].covers(x,0)) h.emplace_back(s[i].z,i);
        sort(h.rbegin(),h.rend());
        for(size_t j=0;j<h.size();j++) if(s[h[j].second].alpha==1) {
            h.resize(min(h.size(),j+1+hidden));
            break;
        }
        w.records+=h.size();
        w.peak=max(w.peak,I(h.size()));
    }
    Pic out{};
    for(int t=0;t<8;t++) {
        array<Order,n> dst;
        for(int x=0;x<n;x++) for(auto [z,i]:src[x]) {
            dst[(x+s[i].v*t+4*n)%n].emplace_back(z+(update?t*s[i].dz:0),i);
            ++w.moves;
        }
        for(int x=0;x<n;x++) {
            auto& h=dst[x];
            sort(h.rbegin(),h.rend());
            double trans=1;
            for(auto key:h) {
                auto& b=s[key.second];
                ++w.blends;
                out[t][x]+=trans*b.alpha*b.ink;
                trans*=1-b.alpha;
                if(!trans) break;
            }
        }
    }
    return out;
}
