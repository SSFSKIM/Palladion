// Finite CPU model of shaders/expr/expr_{interp,seam}.slang (grid, no B).
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>
using namespace std;
using U=uint32_t;
using I=int64_t;
constexpr int K=8;
using P=array<float,3>;
P operator-(P a,P b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
bool ok(P v){return isfinite(v[0])&&isfinite(v[1])&&isfinite(v[2]);}
float maxabs(P v){return max(abs(v[0]),max(abs(v[1]),abs(v[2])));}
bool normal(P& v){
    float m=maxabs(v);
    if(!ok(v)||!(m>0)){v={};return false;}
    for(float& a:v)a/=m;
    float r=sqrt(v[0]*v[0]+(v[1]*v[1]+v[2]*v[2]));
    for(float& a:v)a/=r;
    return true;
}
struct Grid {
    int w,h;
    bool reverse=false,open=false;
    int count() const{return w*h;}
};
struct Stream {
    Grid g;
    vector<P> p,n;
    vector<U> f,index,seams;
    explicit Stream(Grid grid):g(grid),p(g.count()),n(g.count()),f(g.count()),
        index(6*(g.w-1)*(g.h-1)),seams((g.w+g.h+63)/64){}
    void push(int i,P xyz,P du,P dv){
        auto d=cross(du,dv);
        f[i]=U(!normal(d))+(ok(du)&&ok(dv)?0:2)+(ok(xyz)?0:4);
        for(float& a:xyz) if(!isfinite(a))a=0;
        p[i]=xyz; n[i]=d;
    }
    bool bad(int i) const{return f[i]&4;}
    U seam(bool alongU,int k) const {
        int m=alongU?g.h:g.w, size=alongU?g.w:g.h, stride=alongU?1:g.w;
        if(size<3)return 0;
        int i=alongU?k*g.w:k,j=i+(size-1)*stride,other=alongU?g.w:1;
        float cell=0;
        for(int x=-1;x<=1;x++)if(0<=k+x&&k+x<m){
            int a=i+x*other,b=j+x*other;
            if(!bad(a)&&!bad(a+stride)) cell=max(cell,maxabs(p[a+stride]-p[a]));
            if(!bad(b)&&!bad(b-stride)) cell=max(cell,maxabs(p[b]-p[b-stride]));
        }
        U opened=alongU?1:2;
        if(!isfinite(cell))return opened;
        U extent=cell>0?(alongU?4:8):0;
        if(bad(i)||bad(j))return extent|(bad(i)==bad(j)?0:opened);
        for(int c=0;c<3;c++){
            float a=p[i][c],b=p[j][c];
            if(abs(a-b)>0x1p-14f*(size-1)*cell+0x1p-18f*max(abs(a),abs(b)))return extent|opened;
        }
        return extent;
    }
    void finish(){
        int w=g.w,h=g.h;
        auto dir=g.reverse?-1.f:1.f;
        for(int y=0;y<h;y++) for(int x=0;x<w;x++){
            int a=y*w+x;
            if(f[a]&1){
                constexpr int dx[]={1,1,0,-1,-1,-1,0,1},dy[]={0,1,1,1,0,-1,-1,-1};
                auto at=[&](int k){
                    int i=x+dx[k],j=y+dy[k];
                    return 0<=i&&i<w&&0<=j&&j<h?j*w+i:-1;
                };
                P sum{};
                for(int k=0;k<8;k++){
                    int b=at(k),c=at((k+1)%8);
                    if(b<0||c<0||bad(b)||bad(c))continue;
                    P q=cross(p[b]-p[a],p[c]-p[a]);
                    for(int r=0;r<3;r++)sum[r]+=q[r];
                }
                for(float& v:sum)v*=dir;
                if(bad(a)||!normal(sum)){f[a]|=8;sum={};}
                n[a]=sum;
            }
            if(x+1==w||y+1==h)continue;
            int b=a+1,c=a+w,d=c+1;
            int pos=6*(y*(w-1)+x);
            auto triangle=[&](int i,int j){
                if(bad(a)||bad(i)||bad(j))i=j=a;
                if(dir<0)swap(i,j);
                for(int k:{a,i,j})index[pos++]=k;
            };
            triangle(b,d);triangle(d,c);
        }
        U mask=0;
        for(int i=0;i<w+h;i++){
            U bits=seam(i<h,i<h?i:i-h);
            seams[i/64]|=bits; mask|=bits;
        }
        if(!(mask&1)&&(mask&4)) for(int y=0;y<h;y++)p[y*w+w-1]=p[y*w];
        if(!(mask&2)&&(mask&8)) for(int x=0;x<w;x++)p[(h-1)*w+x]=p[x];
    }
    I bytes() const{return 28LL*g.count()+4*(index.size()+seams.size());}
};
bool equal(P a,P b){return bit_cast<array<U,3>>(a)==bit_cast<array<U,3>>(b);}
