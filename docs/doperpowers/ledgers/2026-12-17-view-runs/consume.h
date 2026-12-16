#pragma once
#include "geometry.h"

// Scene-referred GGX from cinematic-shutter/region/render.h, with centre
// interpolation. The pixel-rate shader is shared across a face's MSAA lanes,
// never across views. Material 2 alone is opaque.
using H=uint16_t;
// Positive finite components only. Round binary32 to nearest even.
H pack(float x){
    assert(x>=0 && x<=65504);
    if(x<0x1p-14f) return H(nearbyintf(x*0x1p24f));
    U b=bit_cast<U>(x);
    return H(((b+4095+((b>>13)&1))>>13)-(112<<10));
}
float unpack(H x){
    if(x<1024) return x*0x1p-24f;
    return bit_cast<float>((U(x)<<13)+(112u<<23));
}
using Word=array<H,4>; // premultiplied RGB, W (black display background)
Word lit(const Tri& f,V v,int x,int y) {
    int u=x*S+128,r=y*S+128;
    V raw=f.a.n*(f.a.z*edge(f.b,f.c,u,r))+f.b.n*(f.b.z*edge(f.c,f.a,u,r))
        +f.c.n*(f.c.z*edge(f.a,f.b,u,r));
    V n=unit(raw);
    if(dot(n,v)<0) n=n*(-1);
    static const V sun=unit({-7,-9,10});
    auto [c,alpha]=mat[f.id];
    if(f.id==2) alpha=1;
    V light=c*.96+V{.04,.04,.04};
    double nl=dot(n,sun);
    if(nl>0){
        V h=unit(v+sun);
        double nh=max(0.,dot(n,h)),nv=max(1e-4,dot(n,v));
        constexpr double a2=.25*.25;
        double d=1+(a2-1)*nh*nh;
        double D=a2/(numbers::pi*d*d);
        double G=.5/(nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
        double F=.04+.96*pow(1-dot(v,h),5);
        double spec=F*D*G;
        light=light+(c*((1-F)/numbers::pi)+V{spec,spec,spec})*(1.5*nl);
    }
    V p=light*(alpha/1.2);
    assert(isfinite(p.x+p.y+p.z));
    return {pack(p.x),pack(p.y),pack(p.z),pack(alpha)};
}
struct Item { int face; U mask; };
using List=vector<Item>;
struct Result {
    array<Word,4> lanes{};
    float depth=0;
    int id=0;
    bool operator==(const Result&) const = default;
};
struct Shader {
    const Mesh& faces;
    Camera cam;
    int y;
    double scale;
    Work& w;
    vector<int> tags;
    vector<Word> cache;
    Shader(const Mesh& m,const Case& c,int t,int r,Work& count)
      :faces(m),cam(c.camera(t)),y(r),scale(1080./c.h),w(count),tags(m.size(),-1),cache(m.size()){}
    Word shade(int f,int x) {
        if(tags[f]!=x){
            tags[f]=x;
            ++w.shade;
            cache[f]=lit(faces[f],cam.view((x+.5)*scale,(y+.5)*scale),x,y);
        }
        return cache[f];
    }
    // Reuse identical ordered prefixes, but not a different face of the same material.
    Word fold(const vector<int>& stack,int x) {
        ++w.distinct;
        float sum[4]={},trans=1;
        for(int f:stack){
            ++w.fold;
            auto rgba=shade(f,x);
            for(int k=0;k<4;k++) sum[k]+=trans*unpack(rgba[k]);
            trans*=1-unpack(rgba[3]);
        }
        return {pack(sum[0]),pack(sum[1]),pack(sum[2]),pack(sum[3])};
    }
    void write(Result& out,const array<vector<int>,4>& stacks,int x,bool needDepth) {
        ++w.active;
        if(!stacks[0].empty()){
            out.id=faces[stacks[0].front()].id;
            int last=stacks[0].back();
            if(needDepth && faces[last].id==2) {
                ++w.opaque;
                out.depth=faces[last].z.sample(x,y,0);
            }
        }
        for(int s=0;s<4;s++){
            if(stacks[s].empty()) continue;
            int j=0;
            while(j<s && stacks[j]!=stacks[s]) ++j;
            out.lanes[s]=j==s?fold(stacks[s],x):out.lanes[j];
        }
    }
    struct Frag { int face; float z; };
    vector<Frag> tmp;
    array<vector<int>,4> stacks;
    // Fused fresh control. No linked hit list, one pixel's temporaries only.
    // A lone covered sample needs no depth unless it feeds opaque output.
    void point(Result& out,const List& active,int x) {
        for(int s=0;s<4;s++) {
            tmp.clear();
            auto& stack=stacks[s];
            stack.clear();
            for(auto [f,mask]:active) if(mask&(1u<<s)) tmp.push_back({f,0});
            if(tmp.empty()) continue;
            if(tmp.size()==1) {
                int f=tmp[0].face;
                stack.push_back(f);
                if(!s && faces[f].id==2){
                    ++w.opaque;
                    out.depth=faces[f].z.sample(x,y,s);
                }
                continue;
            }
            ++w.sorts;
            for(auto& p:tmp) { ++w.samples; p.z=faces[p.face].z.sample(x,y,s); }
            sort(tmp.begin(),tmp.end(),[&](Frag a,Frag b){
                ++w.compare;
                if(a.z!=b.z) return a.z>b.z;
                int i=faces[a.face].id,j=faces[b.face].id;
                if(i!=j) return i>j;
                if(i==2) return a.face>b.face;
                // Same transparent key: larger BA then RG, as packed uints.
                auto ra=shade(a.face,x),rb=shade(b.face,x);
                for(int k=3;k>=0;k--) if(ra[k]!=rb[k]) return ra[k]>rb[k];
                return a.face>b.face;
            });
            float last=-1;
            for(auto [f,z]:tmp) {
                if(z==last && faces[stack.back()].id==faces[f].id){ ++w.ties; continue; }
                stack.push_back(f);
                last=z;
                if(faces[f].id==2) {
                    if(!s) out.depth=z;
                    break;
                }
            }
        }
        write(out,stacks,x,false);
    }
    struct Rank { int f; I z; U mask; };
    vector<Rank> order;
    bool prove(const List& active,int l,int h) {
        if(active.size()>1){
            ++w.proofs;
            order.clear();
            for(auto [f,m]:active){
                ++w.centre;
                order.push_back({f,faces[f].z.at(l*S+128,y*S+128),m});
            }
            ++w.sorts;
            sort(order.begin(),order.end(),[&](auto a,auto b){ ++w.compare; return a.z>b.z; });
            for(size_t j=1;j<order.size();j++){
                ++w.checks;
                auto a=order[j-1],b=order[j];
                auto p=faces[a.f].z,q=faces[b.f].z;
                I dx=p.dx-q.dx,dy=p.dy-q.dy;
                // Minimum difference over the discrete 4x pattern and both x extrema.
                I low=a.z-b.z+min(I(0),dx*S*(h-l-1))-32*max(abs(3*dx-dy),abs(dx+3*dy));
                if(low<=(I{1}<<22)) return false;
            }
        } else order.assign(1,{active[0].face,0,active[0].mask});
        for(int s=0;s<4;s++){
            stacks[s].clear();
            for(auto a:order) if(a.mask&(1u<<s)){
                stacks[s].push_back(a.f);
                if(faces[a.f].id==2) break;
            }
        }
        return true;
    }
    void run(vector<Result>& dst,const List& active,int l,int h) {
        if(active.empty() || l==h) return;
        ++w.runs;
        if(!prove(active,l,h)){
            ++w.failed;
            for(int x=l;x<h;x++) point(dst[x],active,x);
        } else {
            w.certified+=h-l;
            for(int x=l;x<h;x++) write(dst[x],stacks,x,true);
        }
    }
};
