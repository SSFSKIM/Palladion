// FOCUS2. What remains of the directional error on W3d if the gather
// is given every correct off-axis visible point (even a hidden one)?
#include "../2026-12-17-shot-ggx/world.h"

constexpr double radius=.025;
constexpr int poses=8;
struct Site{int x,y;};
struct Work{
    long rays=0,candidates=0,hits=0,shades=0;
    void report(const char* stage)const{
        cout<<stage<<" rays "<<rays<<" candidates "<<candidates<<" hits "<<hits
            <<" visible "<<shades<<endl;
    }
};
struct Dose {
    Film fresh{},frozen{};
    vector<int> order;
};
struct Record {
    Film fresh{},frozen{},pinhole{};
    double peakRay=0,peakAngle=0,shift=0;
    int changed=0;
    V angular()const{return frozen.code()-fresh.code();}
    V flat()const{return pinhole.code()-fresh.code();}
};
struct Trace {
    vector<Face> faces;
    Stack hits;
    double pinCheck=0;
    Dose sample(const Camera& c,V delta,double F,Site p,bool direct,Work& w,Record& r){
        V o=c.right*delta.x+c.up*delta.y;
        double x=p.x+.5-c.focal*delta.x/F,y=p.y+.5+c.focal*delta.y/F;
        V dir=c.ray(x,y),view=normalize(dir*(-1));
        assert(peak(dir*F+o-c.ray(p.x+.5,p.y+.5)*F)<1e-12);
        c.collect(int(floor(x)),int(floor(y)),faces);
        stackAt(faces,dir,direct,hits);
        ++w.rays;w.candidates+=faces.size();w.hits+=hits.size();
        Dose d;
        double trans=1;
        for(auto h:hits){
            auto& f=faces[h.at];
            auto m=f.draw->m;
            // Reconstruct the same world hit relative to the original
            // pinhole. Never change the normal side, alpha or depth order.
            V toPin=normalize((dir*h.z+o)*(-1));
            double weight=trans*m.opacity;
            d.fresh.add({shade(m,h.normal,view).total(),1},weight);
            d.frozen.add({shade(m,h.normal,toPin).total(),1},weight);
            d.order.push_back(f.front?h.draw:-h.draw);
            r.peakAngle=max(r.peakAngle,sqrt(dot2(view-toPin)));
            r.shift=max(r.shift,c.focal*radius*abs(1/F-1/h.z));
            ++w.shades;
            trans*=1-m.opacity;
            if(!trans)break;
        }
        double e=peak(d.fresh.code()-d.frozen.code());
        if(!dot2(o))pinCheck=max(pinCheck,e);
        else r.peakRay=max(r.peakRay,e);
        return d;
    }
    vector<Record> run(const World& world,const vector<Site>& sites,double F,int n,bool direct,Work& w,Work& centre){
        vector<Record> result(sites.size());
        vector<vector<int>> ids(sites.size());
        for(int t=0;t<poses;t++){
            Camera base(world,1920,17+.5*t/poses),cam=base;
            for(int i=-1;i<n;i++){
                V delta{};
                if(i>=0){
                    double a=kPi*(3-sqrt(5.))*i;
                    delta=V{cos(a),sin(a),0}*(radius*sqrt((i+.5)/n));
                }
                V o=base.right*delta.x+base.up*delta.y;
                cam.eye=base.eye+o;
                for(size_t j=0;j<cam.poses.size();j++)cam.poses[j].origin=base.poses[j].origin-o;
                for(size_t j=0;j<sites.size();j++){
                    auto& r=result[j];
                    auto v=sample(cam,delta,F,sites[j],direct,i<0?centre:w,r);
                    if(i<0){
                        ids[j]=std::move(v.order);
                        r.pinhole.add(v.fresh,1./poses);
                    }else{
                        r.changed+=ids[j]!=v.order;
                        r.fresh.add(v.fresh,1./(n*poses));
                        r.frozen.add(v.frozen,1./(n*poses));
                    }
                }
            }
        }
        return result;
    }
};
struct Error {
    long n=0,wrong=0,bad=0;
    double sum=0,high=0;
    Site worst{};
    void add(Site p,V truth,V out){
        ++n;
        V e=out-truth;
        sum+=dot2(e);
        if(peak(e)>high){high=peak(e);worst=p;}
        auto byte=[](double x){return round(x);};
        double b=peak(each(out,byte)-each(truth,byte));
        wrong+=b>0;bad+=b>1;
    }
    void report(const char* key)const{
        cout<<key<<" n "<<n<<" rms "<<sqrt(sum/(3*max(1L,n)))<<" peak "<<high
            <<" worst "<<worst.x<<","<<worst.y<<" changed8 "<<wrong<<" gt1 "<<bad<<endl;
    }
};
void summary(const vector<Site>& sites,const vector<Record>& records){
    Error all,stable,change,none;
    double single=0,maxShift=0,angle=0;
    long changed=0;
    for(size_t j=0;j<sites.size();j++){
        auto p=sites[j];auto& r=records[j];
        V goal=r.fresh.code();
        all.add(p,goal,r.frozen.code());
        (r.changed?change:stable).add(p,goal,r.frozen.code());
        none.add(p,goal,r.pinhole.code());
        changed+=r.changed;single=max(single,r.peakRay);angle=max(angle,r.peakAngle);
        maxShift=max(maxShift,r.shift);
    }
    all.report("eyeOnly");stable.report("sameStack");change.report("changedStack");none.report("noLens");
    cout<<"singleRayPeak "<<single<<" changedRays "<<changed<<" maxCoC "<<maxShift
        <<" eyeChord "<<angle<<endl;
}
void test(const World& world,double F){
    Trace trace;
    vector<Site> sites;
    for(int y=336;y<480;y+=4)for(int x=768;x<960;x+=4)sites.push_back({x,y});
    Work rays,centre;
    cout<<"F "<<F<<" focal "<<Camera(world,1920,17).focal<<" radius "<<radius<<endl;
    auto coarse=trace.run(world,sites,F,64,false,rays,centre);
    summary(sites,coarse);
    rays.report("screen");centre.report("centre");
    vector<Site> picked;
    vector<int> order(sites.size());
    iota(order.begin(),order.end(),0);
    // From each list take eight sites apart from all previous picks.
    for(int mode=0;mode<4;mode++){
        auto rank=[&](int j){
            auto& r=coarse[j];
            if(mode==0)return peak(r.angular());
            if(mode==1)return peak(r.flat());
            if(mode==2)return r.peakRay;
            return double((uint32_t(j)*2654435761u)^0x19476a73u);
        };
        sort(order.begin(),order.end(),[&](int i,int j){
            double a=rank(i),b=rank(j);return a==b?i<j:a>b;
        });
        int n=0;
        for(int j:order){
            auto p=sites[j];
            if(any_of(picked.begin(),picked.end(),[&](Site q){
                return max(abs(q.x-p.x),abs(q.y-p.y))<=4;
            }))continue;
            picked.push_back(p);
            if(++n==8)break;
        }
        assert(n==8);
    }
    Work checks,ctrl;
    auto high=trace.run(world,picked,F,1597,true,checks,ctrl);
    auto low=trace.run(world,picked,F,377,true,checks,ctrl);
    auto equal=trace.run(world,picked,F,64,true,checks,ctrl);
    summary(picked,high);
    checks.report("audit");ctrl.report("centreAudit");
    double delta=0,full=0,same=0,refTop=0,paired=0;
    for(size_t j=0;j<picked.size();j++){
        auto p=picked[j];
        auto& a=high[j];auto& b=low[j];
        auto& c=coarse[(p.x-768)/4+48*((p.y-336)/4)];
        full=max(full,peak(a.fresh.code()-b.fresh.code()));
        delta=max(delta,peak(a.angular()-b.angular()));
        same=max({same,peak(c.fresh.code()-equal[j].fresh.code()),peak(c.frozen.code()-equal[j].frozen.code())});
        if(peak(a.angular())>refTop){
            refTop=peak(a.angular());
            paired=peak(a.angular()-b.angular());
        }
    }
    cout<<"pinPeak "<<trace.pinCheck<<" equalDirect "<<same<<" denseFresh "<<full
        <<" denseAngular "<<delta<<" denseAngularAtWorst "<<paired<<endl;
    assert(same<1e-6&&trace.pinCheck<1e-8);
}
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="shot")return 2;
    cout<<setprecision(9);
    World world;
    test(world,2.);
    test(world,sqrt(dot2(camera_eye(17./60)-kTarget)));
}
