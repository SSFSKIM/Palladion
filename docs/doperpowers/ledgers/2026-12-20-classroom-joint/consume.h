#pragma once
// One pose, one scenario. No oracle, projected sheets, case index,
// shutter step, axis, direction, paint style or target predicate.
namespace room::joint {
namespace md=room::motion_detail;
using std::array;
using std::cout;
using std::vector;

enum Arm { Point,Patch,Area,Overlap,Move,IndependentHigh,Low,Reference,Count };
constexpr const char* names[]{"point4","patch","area","overlap","move","independentHigh","low","reference"};
using Input=link::Decoded;
struct Work {
    RayBill rays;
    LightBill light;
    ink::RunBill runs;
    long whole=0,weighted=0,inputs=0,skips=0;
    void print(Arm k,long n)const{
        check(runs.steps==n&&whole+weighted+runs.points+skips==n&&
              rays.rays==4*runs.points&&light.calls>=rays.rays,"lost or doubled shading");
        cout<<"jointPaid "<<names[k]<<" skipped="<<skips<<" pointSteps="<<runs.points
            <<" wholeSteps="<<whole<<" weightedSteps="<<weighted<<" weightedParts="<<inputs
            <<" areaCalls="<<light.calls-rays.rays<<" rays="<<rays.rays
            <<" boxes="<<rays.boxes<<" tests="<<rays.tests<<'\n';
        light.print(names[k]);
    }
};

// Combine all visible fragments of a face, not per mesh. Include
// sky in the denominator. The packed alpha is not an argument.
template<class Shade>
inline Light transmit(const ink::Cut& cut,double opacity,Shade shade,long& inputs,double& z){
    ink::Moments sums;
    auto add=[&](const moments::Parts& parts,double weight){
        if(weight==0)return;
        for(auto& part:parts){
            ++inputs;
            sums[part.face].add(weight*part.mass,part.center);
        }
    };
    add(cut.out,1);add(cut.in,1-opacity);
    Light sum;
    z=0;
    for(auto& [face,v]:sums){
        check(v.mass>0,"empty transmitted face");
        sum.add(shade(face,v.first*(1/v.mass)),v.mass);
        z+=v.mass;
    }
    check(z>0&&z<=1+1e-9,"invalid transmitted mass");
    Light unit;unit.add(sum,1/z);
    return unit;
}

struct Discovery {
    Sparse geometry;
    long scans=0,requests=0,peakBytes=0,poses=0;
    struct Map {
        vector<int> index;
        vector<ink::Cut> cuts;
        const ink::Cut* get(size_t i)const{
            return index[i]<0?nullptr:&cuts[index[i]];
        }
    };
    // Separate executions: patch queries only visible cuts, area
    // has no geometric hint from Screen, overlap and move share
    // the same fused discovery but have independent shade bills.
    Map solve(Arm k,const World& w,const Camera& c,const vector<Pixel>& sites,const vector<Input>& rows){
        Map map;
        vector<Pixel> keys;
        vector<md::Line> lines;
        ++poses;
        for(size_t i=0;i<sites.size();++i){
            ++scans;
            const auto& d=rows[i];
            if(d.screen.a==1||(k==Patch&&!d.cut)){map.index.push_back(-1);continue;}
            map.index.push_back(int(keys.size()));
            keys.push_back(sites[i]);
            lines.push_back(k==Area?md::Line{0,0,-1}:d.line);
        }
        requests+=long(keys.size());
        peakBytes=std::max(peakBytes,long(map.index.capacity()*sizeof(int)+
            keys.capacity()*sizeof(Pixel)+lines.capacity()*sizeof(md::Line)));
        if(!keys.empty()){
            map.cuts=geometry.solve(w,c,keys,lines);
            check(map.cuts.size()==keys.size()&&geometry.uniform.size()==keys.size(),"sparse size");
        }
        return map;
    }
    void print(Arm k,long n,long expected)const{
        check(scans==n&&requests==expected&&poses==16,"sparse admission");
        cout<<"jointDiscovery "<<names[k]<<" scans="<<scans<<" requests="<<requests
            <<" peakCompactBytes="<<peakBytes<<'\n';
        geometry.print();
    }
};

struct Sample {
    array<Light,Count> v{};
    array<double,IndependentHigh> transmission{};
    array<int,4> face{}; // recorded for the missed-owner audit, never used to admit
    bool patch=false,overlap=false;
};
inline void consume(Arm k,const World& w,const Camera& c,Pixel p,const Input& d,
                    const ink::Cut* cut,bool uniform,Work& work,Sample& sample){
    if(d.screen.a==1){++work.skips;return;}
    auto& v=sample.v[k];
    bool adjust=d.cut&&(k==Move||((k==Patch||k==Overlap)&&!uniform));
    if(k==Patch)sample.patch=adjust;
    if(k==Overlap)sample.overlap=adjust;
    if(k==Point||(k==Patch&&!adjust)){
        array<Light,4> samples;
        for(int s=0;s<4;++s){
            V ray=md::rayAt(c,p,md::lanes[s]);
            auto h=nearest(w,c,ray,work.rays);
            if(k==Point)sample.face[s]=h.face;
            samples[s]=radiance(w,c,h.face,ray,work.light);
        }
        v=ink::point(d.screen,samples,work.runs);
        return;
    }
    check(cut&&!cut->whole.empty(),"missing candidate geometry");
    auto shade=[&](int face,md::P u){
        return radiance(w,c,face,md::rayAt(c,p,u),work.light);
    };
    if(adjust){
        ++work.weighted;
        v=transmit(*cut,d.opacity,shade,work.inputs,sample.transmission[k]);
    }else{
        ++work.whole;
        for(auto& part:cut->whole)v.add(shade(part.face,part.center),part.mass);
    }
}
} // namespace room::joint
