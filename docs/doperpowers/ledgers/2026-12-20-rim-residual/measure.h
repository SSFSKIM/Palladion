#pragma once
namespace residual {
using transfer::Record;
using transfer::Stat;
struct Extra {
    array<bool,8> use{};
    array<Four,8> wt{};
    array<Result,8> quad{};
    Energy all{},selected{};
    int flags=0,failed=0;
    bool found=false;
    void retain(const Record& r,int j){
        const auto& s=r.samples[j];
        Energy old{s.wave,s.ball,s.background};
        const auto& paid=r.active()?quad[j].value:old;
        double w=(j?2.:1.)/15;
        if(r.active()){
            insist(peak(paid.wave-old.wave)<1e-10&&peak(paid.ball-old.ball)<1e-10,
                   "changed non-background term");
            failed+=quad[j].fallback;
            flags+=use[j];
        }
        all.add(paid,w);
        selected.add(use[j]?paid:old,w);
    }
};
using Extras=map<Pixel,Extra>;
struct Signal {
    long tp=0,fp=0,fn=0,tn=0;
    void add(bool flag,bool positive){
        if(positive)++(flag?tp:fn);
        else ++(flag?fp:tn);
    }
    void print(const char* name)const{
        cout<<"signal "<<name<<" tp="<<tp<<" fp="<<fp<<" fn="<<fn<<" tn="<<tn<<'\n';
    }
};

// Half L1 between transmitted suffix weights by signed draw sequence.
// For a virtual centroid, assign all mass to its one observed path.
// This is a path measure, not a radiance or perceptual error estimate.
inline double pathDistance(transfer::Histogram delta,const transfer::Histogram& truth){
    for(const auto& [key,m]:truth)delta[key]-=m;
    double d=0;
    for(const auto& item:delta)d+=abs(item.second);
    return d*.5;
}
struct FlagAudit {
    Signal pose,site,pair,change,ordered;
    long checked=0,missing=0,invalid=0;
    double discrepancy=0,centroid=0,quad=0,adaptive=0;
    mixed::oracle::Cost work;
    void inspect(const Camera& c,int f,Pixel p,const Record& r,Extra& x,
                 int j,const transfer::Reference& ref){
        const auto& out=x.quad[j];
        int sizes=0;
        for(const auto& it:ref.suffix)sizes+=it.second>transfer::eps;
        const bool varied=sizes>1;
        pose.add(x.use[j],varied);
        x.found|=x.use[j]&&varied;
        if(varied&&!x.use[j])cout<<"flagMiss f="<<f<<" p="<<p.first<<","<<p.second<<" j="<<j<<'\n';
        auto q=subcells(c,p,work);
        if(out.fallback||r.samples[j].fallback){++invalid;return;}
        transfer::Histogram truth,old,paid;
        for(int k=0;k<4;++k){
            for(const auto& [key,v]:q.paths[k])truth[key]+=v;
            double m=x.wt[j][k];
            discrepancy=max(discrepancy,abs(q.mass[k]-m));
            if(m<=1e-12)continue;
            if(out.suffix[k].empty()){insist(m<1e-9,"missing residual path");continue;}
            ++checked;
            missing+=!q.paths[k].count(out.suffix[k]);
            paid[out.suffix[k]]+=m;
            old[r.samples[j].suffix]+=m;
        }
        double a=pathDistance(old,truth),b=pathDistance(paid,truth),w=(j?2.:1.)/15;
        centroid+=w*a;quad+=w*b;adaptive+=w*(x.use[j]?b:a);
    }
    void print()const{
        pose.print("pose");site.print("site");pair.print("pair");
        change.print("changedDominant");ordered.print("permutedOrSide");
        cout<<"quadrants checked="<<checked<<" noLocalSupport="<<missing<<" skippedPoses="<<invalid
            <<" maxDelta="<<discrepancy<<" centroidTV="<<centroid<<" quadTV="<<quad
            <<" adaptiveTV="<<adaptive<<'\n';
        insist(discrepancy<1e-8,"quadrant area vs depth partition");
        work.print();
    }
};

enum Mode { Fixed,Centroid,Quad,Adaptive };
struct Values {
    array<V,4> rgb{},back{};
    V truth{},clip{},truthBack{};
    Values(const Record& r,const Extra& x){
        rgb={r.code[transfer::Fixed],r.code[transfer::Split],
             ballLight::display(x.all.total()),ballLight::display(x.selected.total())};
        back={r.energy[transfer::Fixed].suffix,r.energy[transfer::Split].suffix,
              x.all.suffix,x.selected.suffix};
        truth=r.code[transfer::Goal];
        clip=r.code[transfer::Clip];
        truthBack=r.energy[transfer::Clip].suffix;
        if(!x.flags)insist(peak(rgb[Adaptive]-rgb[Centroid])==0,"ungated change");
    }
};
struct Delta {
    long better=0,worse=0;
    Stat harm;
    void take(int f,Pixel p,double d){
        better+=d< -1e-6;worse+=d>1e-6;
        harm.take(f,p,d);
    }
    void print(const char* tag)const{
        cout<<" "<<tag<<"="<<better<<","<<worse<<",";harm.where();
    }
};
struct Compare {
    long n=0;
    array<Stat,4> total{},space{},back{};
    array<long,4> bytes{};
    Delta quad,adaptive,selector;
    void add(int f,Pixel p,const Values& b,const Values* a=nullptr){
        ++n;
        double e[4]{};
        for(int i=0;i<4;++i){
            V u=b.rgb[i]-b.truth,v=b.rgb[i]-b.clip,w=b.back[i]-b.truthBack;
            if(a){
                u=u-(a->rgb[i]-a->truth);v=v-(a->rgb[i]-a->clip);
                w=w-(a->back[i]-a->truthBack);
            }else bytes[i]+=rim::bytePeak(b.rgb[i],b.truth)>1;
            total[i].add(f,p,u);space[i].add(f,p,v);back[i].add(f,p,w);
            e[i]=peak(u);
        }
        quad.take(f,p,e[Quad]-e[Centroid]);
        adaptive.take(f,p,e[Adaptive]-e[Centroid]);
        selector.take(f,p,e[Adaptive]-e[Quad]);
    }
    void print(const string& group)const{
        cout<<"score "<<group<<" n="<<n;
        const char* tags[]{"fixed","centroid","quad","adaptive"};
        const char* same[]{"fixed8","centroid8","quad8","adaptive8"};
        const char* scene[]{"fixedB","centroidB","quadB","adaptiveB"};
        for(int i=0;i<4;++i)total[i].print(tags[i]);
        for(int i=0;i<4;++i)space[i].print(same[i]);
        for(int i=0;i<4;++i)back[i].print(scene[i]);
        cout<<" over1="<<bytes[0]<<","<<bytes[1]<<","<<bytes[2]<<","<<bytes[3];
        quad.print("quadVsC");adaptive.print("adaptiveVsC");selector.print("adaptiveVsQ");
        cout<<'\n';
    }
};
} // namespace residual
