// Single private TU, both controls imported through the line before main.
#include "region_control.inc"
#include "sections.h"

namespace bevel {
using Estimates=array<V,Count>;
struct Row {
    Estimates value{};
    V reference{},low{};
    bool active=false;
};
struct Quality {
    Error absolute,active,jump;
    long better=0,worse=0;
    double loss=0;
    int where=0;
    Pixel which{};
    void add(int frame,Pixel site,const Row& row,const Row* prev,int i){
        V answer=row.value[i],truth=row.reference;
        absolute.add(frame,site,answer,truth);
        if(row.active)active.add(frame,site,answer,truth);
        double change=peak(answer-truth)-peak(row.value[Centre]-truth);
        better+=change< -1e-6;worse+=change>1e-6;
        if(change>loss){loss=change;where=frame;which=site;}
        if(prev){
            V d=(answer-truth)-(prev->value[i]-prev->reference);
            jump.add(frame,site,d,V{});
        }
    }
    void print(int i,long work)const{
        cout<<method[i]<<" topShades="<<work<<" better="<<better<<" worse="<<worse
            <<" loss="<<loss<<"@"<<where<<":"<<which.first<<","<<which.second<<" ";
        absolute.print("all");
        cout<<"  litRms="<<active.rms()<<" adjacent="<<jump.n;
        if(jump.n)cout<<" jumpRms="<<jump.rms()<<" flash="<<jump.worst
            <<" at="<<jump.frame<<":"<<jump.pixel.first<<","<<jump.pixel.second;
        cout<<"\n";
    }
};
struct Experiment {
    const World& world;
    Surface mat;
    V dark;
    Bill bill;
    OracleCost reference;
    explicit Experiment(const World& w):world(w),mat(w,Bevel),
        dark(shade(w.draws[2].m,{-1,0,0},{-1,0,0}).total()){}
    Row query(Pixel site,const Cells& cells,const vector<Camera>& cs,
              const vector<Reference>& refs,const array<axis::detail::Face,8>& top){
        Row row;
        double bar=0,floorMass=0;
        V floorLight{};
        for(int j=0;j<8;j++){
            double w=weight(j);
            auto& a=cells[j];auto& c=cs[j];
            bar+=w*a.top;floorMass+=w*a.floor;
            if(a.floor>eps){
                V view=normalize(c.ray(site.first+.5,site.second+.5))*(-1);
                floorLight=floorLight+shade(world.draws[0].m,up,view).total()*(w*a.floor);
                ++bill.floorLights;
            }
            if(a.top<=eps){++bill.empty;continue;}
            Patch patch{c,mat,site,j,bill};
            patch.polygon(top[j],a.top);
            Estimates colors{};
            colors[Centre]=patch.light({.5,.5},Centre);
            patch.controls(a.top,colors);
            colors[Strip]=patch.strips(a.top);
            for(int i=0;i<Count;i++)row.value[i]=row.value[i]+colors[i]*(a.top*w);
        }
        row.active=bar>eps;bill.litSites+=row.active;
        for(auto& v:row.value)v=code(dark*(1.-bar-floorMass)+floorLight+v);
        // No reconstruction input below. Reuse the exact old test and
        // spatial sensitivity control rather than a new dense schedule.
        Refs brute;
        for(int j=0;j<8;j++)brute.integrate(world,refs[j],site,j,reference);
        auto& b=brute.colors[Bevel];
        bill.reference+=b.shades;
        row.reference=code(b.high);row.low=code(b.low);
        return row;
    }
};
void reportSite(int frame,Pixel p,const Row& row){
    cout<<"site "<<frame<<" "<<p.first<<","<<p.second<<" ref="
        <<row.reference.x<<","<<row.reference.y<<","<<row.reference.z;
    for(int i=0;i<Count;i++){
        V d=row.value[i]-row.reference;
        cout<<" "<<method[i]<<"="<<d.x<<","<<d.y<<","<<d.z;
    }
    cout<<"\n";
}
void run(const World& world,int width){
    Experiment experiment(world);
    auto& bill=experiment.bill;
    map<Pixel,Row> previous;
    Quality score[Count];
    Error diff;
    double maxLoss=0;
    int atFrame=0;
    Pixel atPixel{};
    Row lossRow;
    for(int f=50;f<=52;f++){
        axis::Frame g(f,width);
        Guard guard(world,width,f);
        vector<Camera> cs;
        vector<Reference> refs;
        array<axis::detail::Face,8> top{};
        for(int j=0;j<8;j++){
            cs.emplace_back(world,width,f+j/15.);
            top[j]=axis::detail::project(f,width,j)[0];
        }
        for(const auto& c:cs)refs.emplace_back(c,experiment.reference);
        map<Pixel,Row> current;
        Error local[Count];
        for(auto& [site,cells]:g.cells){
            if(!guard.accepts(site))continue;
            check(valid(cells),"changed population");
            Row row=experiment.query(site,cells,cs,refs,top);
            current.emplace(site,row);
            auto it=previous.find(site);
            const Row* prior=it==previous.end()?nullptr:&it->second;
            diff.add(f,site,row.low,row.reference);
            for(int i=0;i<Count;i++){
                score[i].add(f,site,row,prior,i);
                local[i].add(f,site,row.value[i],row.reference);
            }
            double delta=peak(row.value[Strip]-row.reference)-peak(row.value[Fan]-row.reference);
            if(delta>maxLoss){maxLoss=delta;atFrame=f;atPixel=site;lossRow=row;}
            if((width==320&&f==51&&site==Pixel{109,174})||
               (f==52&&site==(width==320?Pixel{108,172}:Pixel{638,1044})))
                reportSite(f,site,row);
        }
        constexpr int small[]={108,109,111},large[]={2992,3019,3050};
        check(int(current.size())==(width==320?small:large)[f-50],"changed cohort");
        cout<<"width="<<width<<" frame="<<f<<" pieces="<<g.pieces<<" union="<<g.cells.size()<<"\n";
        for(int i=0;i<Count;i++)local[i].print(method[i]);
        previous=std::move(current);
    }
    cout<<"summary width="<<width<<"\n";
    bill.print();
    experiment.reference.print("baseReference");
    for(int i=0;i<Count;i++)score[i].print(i,bill.lights[i]);
    diff.print("referenceSensitivity");
    cout<<"worstStripLossVsFan="<<maxLoss<<"\n";
    if(maxLoss>0)reportSite(atFrame,atPixel,lossRow);
    auto& baseline=score[Centre].absolute;
    check(baseline.over==(width==320?175:1613)&&
          abs(baseline.worst-(width==320?71.98113692:10.5029374))<1e-5&&
          abs(baseline.rms()-(width==320?14.75509163:1.040656774))<1e-6,
          "old per-pose baseline");
    check(bill.reference==(width==320?15651840:15172800)&&
          abs(diff.worst-(width==320?2.84466762e-5:.0007030012089))<1e-7,
          "old reference");
    check(bill.tiltGap<1e-8&&bill.lights[Strip]==3*bill.panels&&
          bill.clips>0&&bill.active+bill.empty==8L*baseline.n,"bad section counts");
}
}
int main()try{
    cout<<setprecision(10);
    axis::check();
    bevel::algebraControl();
    const World w;
    for(int width:{320,1920})bevel::run(w,width);
    cout<<"PASS controls; compare actual reconstruction errors and costs\n";
}catch(const std::exception& e){
    cerr<<"FAIL "<<e.what()<<"\n";return 1;
}
