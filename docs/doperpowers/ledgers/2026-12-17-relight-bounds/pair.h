#pragma once
#include <unordered_set>
namespace many {
// Signed zeros cannot affect positive diffuse or specular contributions
// here. Retain the actual words in the normal census nevertheless.
using Key=array<uint32_t,4>;
struct Hash {
    size_t operator()(Key a)const{
        size_t z=0;
        for(auto k:a)z=(z^k)*1099511628211ull;
        return z;
    }
};
using Seen=unordered_set<Key,Hash>;
Key key(const Factor& f){
    auto b=[](double v){return bit_cast<uint32_t>(float(v));};
    return {b(f.normal.x),b(f.normal.y),b(f.normal.z),b(f.material.rough)};
}
struct NormalTerm {double nl,root;};
NormalTerm normalTerm(V n,double a,V l){
    double nl=stored(dot(n,l));
    if(nl<=0)return {};
    return {nl,sqrt(sq(nl)*(1-a)+a)};
}
struct EyeTerm {V h;double F;};
EyeTerm eyeTerm(V v,V l){
    V h=normalize(v+l);
    return {h,.04+.96*pow(1-clamp(dot(v,h),0.,1.),5)};
}
struct Shared {
    V v;
    unsigned mask=0;
    array<EyeTerm,8> data{};
};
struct Axes {
    array<array<NormalTerm,8>,18> table;
    explicit Axes(const Rig& r){
        int j=0;
        for(double a:{.35f,.50f,.90f})
            for(V n:array<V,6>{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}}){
                for(int i=0;i<8;i++)table[j][i]=normalTerm(n,sq(sq(a)),r[i].l);
                ++j;
            }
    }
    int lookup(const Factor& f)const{
        V n=f.normal;
        if(abs(n.x)+abs(n.y)+abs(n.z)!=1.||peak(n)!=1.)return -1;
        // Do not accept a nonzero transverse component lost in addition.
        if((n.x!=0)+(n.y!=0)+(n.z!=0)!=1)return -1;
        double a=f.material.rough;
        int b=a==.35f?0:a==.50f?6:a==.90f?12:-1;
        if(b<0)return -1;
        return b+(n.x?int(n.x<0):n.y?2+int(n.y<0):4+int(n.z<0));
    }
};
struct Lost {
    long changed=0,pixels=0;
    double peakCode=0;
    void print(const char* s)const{
        cout<<" "<<s<<" half "<<changed<<" pixels "<<pixels<<" peak "<<peakCode;
    }
};
struct Census {
    long hits=0,refs=0,faces=0,pixels=0,unsafe=0,old=0,newOld=0,axis=0,oldNonAxis=0;
    long lit=0,axisLit=0,eyeTerms=0,idealTerms=0,views=0,compares=0,shared=0,maxViews=0;
    Seen now;
    Lost first,ray;
    void process(const Pixel& p,const Rig& r,const Axes& axes,const Seen& prev){
        ++pixels;unsafe+=p.unsafe;refs+=p.refs;
        vector<Shared> eyes;
        unsigned unionMask=0;
        vector<Words> truth,checked,one,canonical;
        for(auto& f:p.factors){
            Key k=key(f);bool before=prev.contains(k);
            old+=before;++hits;
            newOld+=now.insert(k).second&&before;
            int ai=axes.lookup(f);
            axis+=ai>=0;oldNonAxis+=before&&ai<0;
            size_t at=0;
            for(;at<eyes.size();at++){
                ++compares;
                if(!peak(eyes[at].v-f.eye))break;
            }
            if(at==eyes.size())eyes.push_back(Shared{f.eye});
            else ++shared;
            auto& group=eyes[at];
            V normal=f.normal;
            double nv=max(1e-4,dot(normal,f.eye)),a=sq(max(.002,sq(f.material.rough)));
            // Hoist the view Smith radical once across the lights.
            double root=sqrt(sq(nv)*(1-a)+a);
            V sum=f.base;
            for(int i=0;i<8;i++){
                auto t=ai>=0?axes.table[ai][i]:normalTerm(normal,a,r[i].l);
                if(!t.nl)continue;
                ++lit;axisLit+=ai>=0;
                unsigned bit=1u<<i;unionMask|=bit;
                if(!(group.mask&bit)){
                    ++eyeTerms;group.mask|=bit;
                    group.data[i]=eyeTerm(f.eye,r[i].l);
                }
                auto [h,F]=group.data[i];
                double nh=clamp(dot(normal,h),0.,1.);
                double D=a/(kPi*sq(1+sq(nh)*(a-1)));
                double g=t.nl*root+nv*t.root;
                V b=f.material.base*((1-F)/kPi)+scalar(F*D*.5/max(1e-7,g));
                sum=fp(sum+Weight{fp(b),float(t.nl)}(r[i].e));
            }
            auto original=[&](V v){
                Factor x=f;x.eye=v;
                V out=x.base;
                for(auto b:r)out=fp(out+kernel(x,b.l)(b.e));
                return out;
            };
            auto packSum=[&](V x){return packHalf(fp(x*f.alpha),f.alpha);};
            V ref=original(f.eye);
            assert(peak(ref-sum)==0);
            truth.push_back(packSum(ref));checked.push_back(packSum(sum));
            one.push_back(packSum(original(eyes[0].v)));canonical.push_back(packSum(original(f.ray)));
            first.changed+=truth.back()!=one.back();ray.changed+=truth.back()!=canonical.back();
        }
        idealTerms+=popcount(unionMask);views+=eyes.size();maxViews=max(maxViews,long(eyes.size()));
        auto code=[&](const vector<Words>& w){
            auto b=fold(p,w);
            return encode(b.env.o+Series::view(b.s/b.env.w)*b.env.w);
        };
        auto goal=code(truth);assert(!peak(goal-code(checked)));
        auto compare=[&](Lost& l,V got){
            l.pixels+=pack(goal)!=pack(got);
            l.peakCode=max(l.peakCode,peak(goal-got));
        };
        compare(first,code(one));compare(ray,code(canonical));
    }
    void show()const{
        cout<<" pixels "<<pixels<<" unsafe "<<unsafe<<" faces "<<faces<<" refs "<<refs<<" hits "<<hits
            <<" distinctNormals "<<now.size()<<" previousDistinct "<<newOld<<" previousHits "<<old
            <<" previousNonAxis "<<oldNonAxis<<" axialHits "<<axis<<" lit "<<lit<<" axialLit "<<axisLit<<"\n"
            <<" views "<<views<<" maxViews "<<maxViews<<" viewHit "<<shared<<" comparisons "<<compares
            <<" eyeTerms "<<eyeTerms<<" idealTerms "<<idealTerms;
        first.print("first");ray.print("ray");cout<<endl;
    }
};
void move(World& w,int frame,int width,int x0,int y0,int nx,int ny,bool shift){
    originShift=shift?V{1024,-1024,1024}:V{};
    Rig r=rig(false);Axes axes(r);
    Seen prev;
    for(double dt:{0.,.0625,1.}){
        if(shift&&dt)break;
        Census c;vector<Camera> cams;
        cams.emplace_back(w,width,frame+dt);
        Pixel p;
        for(int y=y0;y<y0+ny;y++)for(int x=x0;x<x0+nx;x++){
            p.collect(cams,x,y,c.faces);
            if(p.refs)c.process(p,r,axes,prev);
        }
        cout<<"frame "<<frame+dt<<" width "<<width<<" shift "<<shift;
        c.show();prev=std::move(c.now);
    }
}
} // namespace many
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="pair")return 2;
    World w;
    many::move(w,51,320,0,0,320,180,false);
    many::move(w,17,1920,768,336,192,144,false);
    many::move(w,17,1920,768,336,192,144,true);
}
