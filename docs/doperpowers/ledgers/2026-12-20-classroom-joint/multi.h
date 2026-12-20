#pragma once
// Standalone analytic multi-ink discriminator, after ink/compare.h.
// NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0);
// retain 01fd2283d:perf/c11/library/classroom/LICENSE.txt.
namespace room::multi {
namespace md=motion_detail;
using std::array;
using std::vector;
using std::cout;

// Both layers half opaque, B over A. Flatten premultiplied encoded
// colours at each point BEFORE integrating the Screen record.
struct Record {
    md::Line a,b;
    ink::State screen;
};
inline Record compose(md::Line a,md::Line b){
    auto square=md::square();
    md::Ring left,right,top,bottom,over,rest;
    md::divide(square[0].polygon,a,left,right);
    md::divide(square[0].polygon,b,top,bottom);
    if(!left.empty())md::divide(left,b,over,rest);
    double x=md::area(left),y=md::area(top),both=md::area(over);
    ink::State s;
    s.a=.5*(x+y)-.25*both;
    s.o=ink::pigment*(.5*x-.25*both)+V{1,.25,.125}*(.5*y);
    for(int k=0;k<4;++k){
        auto p=md::lanes[k];
        s.b[k]=1-(a.at(p)>=0?.5:1)*(b.at(p)>=0?.5:1);
    }
    return {a,b,s};
}

// Two diagonal bright quarters (upper left, lower right). A is the
// left half. B is either a top or bottom band missing all lanes.
// Even the individual masks and per-colour areas agree.
// Only the joint intersection with the bright region distinguishes them.
inline void alias(){
    constexpr double h=3./32;
    md::Line a{-1,0,.5};
    auto top=compose(a,{0,-1,h}),bottom=compose(a,{0,1,h-1});
    auto s=top.screen;
    double z=1-s.a;
    check(s==bottom.screen&&s.b==array<double,4>{.5,0,.5,0}&&z==.75*(1-h*.5),
          "multi-ink alias changed");
    double hi=(.5-.5*(.25+h/2)+.25*h/2)/z,lo=(.5-.5*(.25+h/2))/z;
    check(hi>.5&&lo<.5&&std::abs(hi+lo-1)<1e-14,"missing joint ink covariance");
    auto output=[&](double m){
        ink::Runs run;
        ink::RunBill cost;
        Light x;
        x.alpha=1;x.base=x.edit=V{.5,.5,.5}*m;
        for(int j=0;j<8;++j)run.add(s,x,cost);
        auto v=run.finish(cost);
        check(cost.runs==1&&cost.views==1,"multi-ink state split");
        return v.base;
    };
    auto x=output(hi),y=output(lo),m=output(.5);
    check(peak(x-y)>.01&&peak(x-m)>0&&peak(m-y)>0,"lost multi-ink display witness");
    cout<<"multiAlias top="<<hi<<" bottom="<<lo<<" marginal=.5 codeGap="<<peak(x-y)
        <<" marginalErrors="<<peak(x-m)<<","<<peak(m-y)<<'\n';
}

// Condition on face, preserving the whole and each single-ink integral.
// Drop only the product of the two centred transmissions. This retains
// first-order lighting variation, unlike multiplying mean RGB by area.
struct Marginal {
    ink::Side all,a,b;
    void add(Light& x,double& z)const{
        double m=all.mass;
        check(m>0,"zero multi-ink owner");
        double u=1-.5*a.mass/m,v=1-.5*b.mass/m;
        z+=m*u*v;
        x.add(all.high,u+v-u*v);
        x.add(a.high,-.5*v);x.add(b.high,-.5*u);
    }
};
enum Arm { Joint,Separate,Low,Count };
using Samples=array<Light,Count>;
inline bool dual(md::Line a,md::Line b){return a.b>0&&a.b<3&&b.b>0&&b.b<3;}
struct Cost {
    md::Count geometry;
    ink::Oracle joint,separate;
    array<ink::RunBill,Count> runs{};
    long cells=0,jointCuts=0,separateCuts=0,faces=0,dualSteps=0,reads=0;
    double zError=0,massError=0;
    Samples solve(const World& w,const Camera& c,Pixel p,const vector<md::Sheet>& sheets,
                  const Record& r){
        auto q=md::square();
        for(auto& s:sheets)md::insert(q,s,geometry);
        geometry.pieces+=long(q.size());
        geometry.peakPieces=std::max(geometry.peakPieces,long(q.size()));
        std::map<int,Marginal> marginal;
        array<ink::Side,4> regions{};
        for(auto& cell:q){
            ++cells;
            auto& m=marginal[cell.face];
            auto& poly=cell.polygon;
            // Independent single clips. No A-intersection-B region is
            // among the inputs to Marginal::add.
            md::Ring a,b,rest;
            md::divide(poly,r.a,a,rest);
            rest.clear();md::divide(poly,r.b,b,rest);separateCuts+=2;
            separate.integrate(w,c,p,cell.face,poly,m.all);
            separate.integrate(w,c,p,cell.face,a,m.a);
            separate.integrate(w,c,p,cell.face,b,m.b);

            // Oracle: split into four disjoint regions, B first.
            md::Ring sides[2];
            md::divide(poly,r.b,sides[1],sides[0]);++jointCuts;
            for(int j=0;j<2;++j)if(sides[j].size()>=3){
                md::Ring bits[2];
                md::divide(sides[j],r.a,bits[1],bits[0]);++jointCuts;
                for(int i=0;i<2;++i)joint.integrate(w,c,p,cell.face,bits[i],regions[2*j+i]);
            }
        }
        Light high,low,sep;
        double z=0,approx=0;
        for(int i=0;i<4;++i){
            double t=i==0?1:i==3?.25:.5;
            z+=regions[i].mass*t;
            high.add(regions[i].high,t);low.add(regions[i].low,t);
        }
        for(auto& pair:marginal)pair.second.add(sep,approx);
        faces+=long(marginal.size());
        check(approx>=.25-1e-9&&approx<=1+1e-9,"impossible separable mass");
        Samples x{};
        x[Joint]=ink::condition(r.screen,high,z);
        x[Low]=ink::condition(r.screen,low,z);
        x[Separate].add(sep,1/approx);
        if(!dual(r.a,r.b))
            check(std::abs(z-approx)<1e-9&&std::abs(x[Joint].target-x[Separate].target)<1e-9,
                  "separable mass disagrees with a single varying layer");
        zError=std::max(zError,std::abs(z-approx));
        massError=std::max(massError,std::abs(x[Joint].target-x[Separate].target));
        return x;
    }
};

using PixelRows=array<ink::Value,Count>;
using Tape=vector<Record>;
inline vector<PixelRows> frame(const World& w,const md::Window& win,int f,const Tape& tape,
                               const array<int,8>& index,Cost& bill){
    size_t n=win.sites.size();
    vector<array<ink::Runs,Count>> stream(n);
    for(int j=0;j<8;++j){
        auto node=timing::node(timing::Mid,j);
        Camera c(f+double(node.ticks)/timing::length);
        auto bins=win.project(w,c,bill.geometry);
        for(size_t i=0;i<n;++i){
            const auto& r=tape.at(index[j]*n+i);
            ++bill.reads;bill.dualSteps+=dual(r.a,r.b);
            auto x=bill.solve(w,c,win.sites[i],bins[i],r);
            for(int k=0;k<Count;++k)stream[i][k].add(r.screen,x[k],bill.runs[k]);
        }
    }
    vector<PixelRows> result(n);
    for(size_t i=0;i<n;++i)for(int k=0;k<Count;++k)
        result[i][k]=stream[i][k].finish(bill.runs[k]);
    return result;
}

inline void run(const World& w,const md::Window& crop){
    alias();
    // Intern paired plane equations at a common origin, not overlay
    // record equality. Site selection never inspects a 3D sample.
    array<int,8> index{};
    vector<int> unique;
    long probes=0;
    for(int j=0;j<8;++j){
        int k=0;
        for(int h:unique){
            ++probes;
            if(ink::plane({},0,j).b==ink::plane({},0,h).b&&
               ink::plane({},1,j).b==ink::plane({},1,h).b)break;
            ++k;
        }
        if(k==int(unique.size()))unique.push_back(j);
        index[j]=k;
    }
    Set sites;
    for(int j:unique)for(auto p:crop.sites)
        if(dual(ink::plane(p,0,j),ink::plane(p,1,j)))sites.insert(p);
    md::Window win(sites);
    Tape tape;
    for(int j:unique)for(auto p:win.sites)tape.push_back(compose(ink::plane(p,0,j),ink::plane(p,1,j)));
    Cost bill;
    auto a=frame(w,win,59,tape,index,bill),b=frame(w,win,60,tape,index,bill);
    check(unique.size()==4&&index==array<int,8>{0,0,1,2,3,2,1,0}&&
          bill.reads==long(16*sites.size())&&bill.dualSteps>0,
          "multi-ink replay changed");
    cout<<"multiScreen sites="<<sites.size()<<" unique="<<unique.size()<<" keyTests="<<probes
        <<" siteTests="<<unique.size()*crop.sites.size()<<" builds="<<tape.size()
        <<" bytes="<<sizeof(index)+sizeof(Record)*tape.size()<<" reads="<<bill.reads
        <<" dualSteps="<<bill.dualSteps<<" cells="<<bill.cells<<" owners="<<bill.faces
        <<" jointCuts="<<bill.jointCuts<<" jointFans="<<bill.joint.triangles
        <<" separateCuts="<<bill.separateCuts<<" separateFans="<<bill.separate.triangles
        <<" peakZ="<<bill.zError<<" peakTarget="<<bill.massError<<'\n';
    bill.geometry.print();
    bill.joint.high.print("multiJoint");bill.joint.low.print("multiLow");
    bill.separate.high.print("multiSeparate");bill.separate.low.print("multiSpareLow");
    bill.runs[Joint].print("multiJoint");
    for(int k:{Separate,Low}){
        const char* name=k==Separate?"multiSeparate":"multiLow";
        check(bill.runs[k].runs==bill.runs[Joint].runs,"multi-ink partition mismatch");
        bill.runs[k].print(name);
        for(int j=0;j<3;++j){
            md::Residual base,edit,effect;
            for(size_t i=0;i<sites.size();++i){
                auto add=[&](md::Residual& out,auto value,auto bytes){
                    auto diff=[&](auto read){
                        auto e=[&](const PixelRows& r){return read(r[k])-read(r[Joint]);};
                        return j==0?e(a[i]):j==1?e(b[i]):e(b[i])-e(a[i]);
                    };
                    out.add(win.sites[i],diff(value),diff(bytes));
                };
                add(base,[](auto v){return v.base;},[](auto v){return md::rounded(v.base);});
                add(edit,[](auto v){return v.edit;},[](auto v){return md::rounded(v.edit);});
                add(effect,[](auto v){return v.effect();},[](auto v){return v.bytes();});
            }
            cout<<"multiScore "<<name<<" "<<(j==0?"59":j==1?"60":"jump")<<" n="<<sites.size();
            base.print("base");edit.print("coral");effect.print("effect");cout<<'\n';
        }
    }
}
} // namespace room::multi
