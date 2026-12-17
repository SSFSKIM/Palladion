#pragma once
#include "field.h"
using Times=vector<I>;
void canonical(Times& v) {
    sort(v.begin(),v.end());
    v.erase(unique(v.begin(),v.end()),v.end());
}
Times switches(Box a) {
    if(a.radius<=0 || (9*S)%(a.radius*U) || abs(a.sign)!=1 ||
       a.center<a.radius || a.center+a.radius>256)
        throw runtime_error("outside integer tent model");
    return {0,(a.center-a.radius)*U,a.center*U,(a.center+a.radius)*U,T};
}
// Partition integer samples by the sign of the separation of two
// boundaries. At exact contact either side has the same area.
void contact(Times& dest,I a,I b,I left,I right,Bill& bill) {
    bill.pieces++;
    if((left>=0 && right>=0) || (left<=0 && right<=0)) return;
    I den=abs(right-left);
    dest.push_back(a+(abs(left)*(b-a)+den-1)/den);
    bill.roots++;
}
Times discover(const Scene& s,const Tile& tile,bool pairs,Bill& bill) {
    Times dest{0,T};
    for(int i:tile.ids) {
        auto a=s[i];
        auto t=switches(a);
        dest.insert(dest.end(),t.begin()+1,t.end()-1);
        for(int k:{1,2}) {
            I x=a.at(t[k]),y=a.at(t[k+1]);
            for(int p=tile.x;p<=tile.x+B;p++) for(int side:{0,18})
                contact(dest,t[k],t[k+1],x+(side-p)*S,y+(side-p)*S,bill);
        }
        if(!pairs) continue;
        for(int j:tile.ids) {
            if(j==i) break;
            bill.pairs++;
            auto b=s[j];
            if(max(a.y,b.y)>=min(a.y,b.y)+18) continue;
            Times span=switches(b);
            span.insert(span.end(),t.begin()+1,t.end()-1);
            canonical(span);
            for(size_t k=1;k<span.size();k++) {
                I l=span[k-1],r=span[k];
                I x=a.at(l)-b.at(l),y=a.at(r)-b.at(r);
                // Same-size boxes share the left/left and right/right root.
                for(int d:{-18,0,18}) contact(dest,l,r,x+d*S,y+d*S,bill);
            }
        }
    }
    canonical(dest);
    return dest;
}
// On each [l,r) every owner length is affine. Integrate the mean of
// the integer ticks exactly at one tick, or two neighbouring ticks.
Plan quadrature(const Times& t) {
    Plan p;
    for(size_t k=1;k<t.size();k++) {
        I l=t[k-1],r=t[k],n=r-l,m=(l+r-1)/2;
        if(n%2) p.push_back({m,2*n});
        else {
            p.push_back({m,n});
            p.push_back({m+1,n});
        }
    }
    return p;
}
// Keep every selected pose while any local actor moves. All other
// poses have the same simultaneous stack; retain an actual one of them.
Plan compact(const Scene& s,const Tile& tile,const Plan& p,Bill& b) {
    vector<pair<I,I>> ranges;
    for(int i:tile.ids) {
        auto t=switches(s[i]);
        ranges.emplace_back(t[1],t[3]);
    }
    sort(ranges.begin(),ranges.end());
    Plan out;
    I end=0,idle=2*T,first=-1;
    auto it=p.begin();
    for(auto [l,r]:ranges) {
        if(r<=end) continue;
        if(l>end) {
            if(first<0) first=it->tick;
            it=lower_bound(it,p.end(),l,[](Pose q,I x){return q.tick<x;});
            ++b.busy;
        } else if(end==0) ++b.busy;
        while(it!=p.end() && it->tick<r) {
            out.push_back(*it);
            idle-=it->weight;
            ++it;
        }
        end=r;
    }
    if(idle) out.push_back({first<0?it->tick:first,idle});
    return out;
}
Image render(const Scene& s,Mode mode,Bill& b) {
    Image out(s.size());
    auto tiles=bin(s,b);
    Plan common;
    if(mode==Global || mode==Held) {
        Times all;
        for(auto& k:tiles) {
            auto t=discover(s,k,true,b);
            all.insert(all.end(),t.begin(),t.end());
        }
        canonical(all);
        b.cuts=all.size();
        common=quadrature(all);
    } else if(mode==U8) common=uniformEight();
    for(auto& k:tiles) {
        if(mode==Global || mode==U8) draw(s,k,common,out,b);
        else if(mode==Held) draw(s,k,compact(s,k,common,b),out,b);
        else {
            auto t=discover(s,k,mode!=NoPairs,b);
            b.cuts+=t.size();
            draw(s,k,compact(s,k,quadrature(t),b),out,b);
        }
    }
    out.check();
    return out;
}
