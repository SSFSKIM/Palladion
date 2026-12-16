// For smooth illumination, accumulate moments by complete layer-count tuple.
// The opacity edit happens after these are computed. No product of means.
struct Domain {
    struct Edge {V a,b;int draw,jump;};
    vector<Edge> edges;
    array<int,layers> root{};
    void append(int d,const Scene& m,const Indexed& topo,const Profile& profile,V p) {
        root[d]=profile.root;
        for(auto mark:profile.edges){
            auto e=topo.edge(mark.id);
            V a=(onLight(p,m.v[e.a])-corner)/(2*sizeL);
            V b=(onLight(p,m.v[e.b])-corner)/(2*sizeL);
            edges.push_back({a,b,d,mark.jump});
        }
    }
};
struct SweepCost {
    long pairs=0,events=0,cross=0,slabs=0,visits=0,compares=0,cells=0,find=0,high=0;
};
struct Power {
    // u,v in [-1,1]. Basis 1,u,v,u²,uv,v², area normalized to one.
    double a=0,x=0,y=0,xx=0,xy=0,yy=0;
    void add(Power p,double w){
        a+=p.a*w;x+=p.x*w;y+=p.y*w;xx+=p.xx*w;xy+=p.xy*w;yy+=p.yy*w;
    }
    void chord(double u,double low,double high,double w){
        double mass=(high-low)*w, v=low+high-1;
        a+=mass;x+=u*mass;y+=v*mass;xx+=u*u*mass;xy+=u*v*mass;
        yy+=(v*v+sq(high-low)/3)*mass;
    }
};
struct Histogram {
    using Key=array<int,layers>;
    struct Bin {Key key;Power p;};
    vector<Bin> bins;
    Power& bucket(Key key,SweepCost& c){
        for(auto& b:bins){++c.find;if(b.key==key)return b.p;}
        bins.push_back({key,{}});return bins.back().p;
    }
    Power evaluate(const array<double,layers>& opacity)const{
        Power p;
        for(auto& b:bins){
            double t=1;
            for(int i=0;i<layers;i++)for(int j=0;j<b.key[i];j++)t*=1-opacity[i];
            p.add(b.p,t);
        }
        return p;
    }
};
#include "weighted.h"
Histogram integrate(const Domain& domain,SweepCost& c,Angular* angular=nullptr) {
    struct Cut {double x;int d,jump;};
    struct Line {
        V a,b;int d,jump;
        double at(double x)const{return clamp(a.y+(b.y-a.y)*((x-a.x)/(b.x-a.x)),0.,1.);}
    };
    Histogram out;
    vector<Cut> events{{0,0,0},{1,0,0}};
    vector<Line> lines;
    for(auto [a,b,d,jump]:domain.edges) {
        if((a.y<=0)!=(b.y<=0)){
            double x=a.x-(b.x-a.x)*a.y/(b.y-a.y);
            if(x>=0&&x<1)events.push_back({x,d,a.y<b.y?-jump:jump});
        }
        if(a.x==b.x)continue;
        if(a.x>b.x){swap(a,b);jump=-jump;}
        double l=max(a.x,0.),h=min(b.x,1.);
        if(a.y!=b.y){
            auto x=[&](double y){return a.x+(b.x-a.x)*((y-a.y)/(b.y-a.y));};
            double v=x(0),z=x(1);
            l=max(l,min(v,z));h=min(h,max(v,z));
        }
        if(l>=h)continue;
        Line e{a,b,d,jump};
        lines.push_back({{l,e.at(l),0},{h,e.at(h),0},d,jump});
        events.push_back({l,0,0});events.push_back({h,0,0});
    }
    sort(lines.begin(),lines.end(),[&](auto a,auto b){++c.compares;return a.a.x<b.a.x;});
    for(size_t i=0;i<lines.size();i++) {
        auto a=lines[i];
        for(size_t j=i+1;j<lines.size()&&lines[j].a.x<a.b.x;j++){
            ++c.pairs;
            auto b=lines[j];
            double l=b.a.x,h=min(a.b.x,b.b.x);
            double y=a.at(l)-b.at(l),z=a.at(h)-b.at(h);
            if(y*z<0){events.push_back({l+(h-l)*(y/(y-z)),0,0});++c.cross;}
        }
    }
    c.events+=events.size();
    sort(events.begin(),events.end(),[&](auto a,auto b){++c.compares;return a.x<b.x;});
    auto base=domain.root;
    vector<int> active;
    size_t next=0;
    for(size_t k=1;k<events.size();k++){
        auto [x,d,delta]=events[k-1];
        base[d]+=delta;
        double y=events[k].x,mid=.5*(x+y);
        if(y-x<1e-13)continue; // round-off slivers logged by moment checks
        ++c.slabs;
        while(next<lines.size()&&lines[next].a.x<=mid)active.push_back(int(next++));
        erase_if(active,[&](int j){return lines[j].b.x<=mid;});
        c.visits+=active.size();
        sort(active.begin(),active.end(),[&](int a,int b){
            ++c.compares;return lines[a].at(mid)<lines[b].at(mid);
        });
        auto count=base;
        double h=(y-x)*.28867513459481287,x0=mid-h,x1=mid+h,lo0=0,lo1=0;
        auto add=[&](double a,double b) {
            if((a-lo0)+(b-lo1)>1e-13){
                for(int n:count)assert(n>=0);
                ++c.cells;
                auto& m=out.bucket(count,c);
                m.chord(2*x0-1,lo0,a,.5*(y-x));
                m.chord(2*x1-1,lo1,b,.5*(y-x));
                if(angular) {
                    auto side=[&](double u,double v,double sign){
                        return .5*(u+v)+sign*.5*sqrt(3.)*(v-u);
                    };
                    int bin=0;
                    while(&out.bins[bin].p!=&m)++bin;
                    angular->add(bin,Angular::position(x,side(lo0,lo1,-1)),
                                     Angular::position(y,side(lo0,lo1,1)),
                                     Angular::position(y,side(a,b,1)),
                                     Angular::position(x,side(a,b,-1)));
                }
            }
            lo0=a;lo1=b;
        };
        for(int j:active) {
            auto& e=lines[j];
            add(e.at(x0),e.at(x1));
            count[e.d]+=e.jump;
        }
        add(1,1);
    }
    c.high=long(events.capacity()*sizeof(Cut)+lines.capacity()*sizeof(Line)+active.capacity()*sizeof(int)+
                out.bins.capacity()*sizeof(Histogram::Bin));
    return out;
}

// Six point quadratic interpolant on a circle plus its centre. Orthogonality
// of the pentagon harmonics separates the linear and traceless quadratic.
V estimate(Power p,const Site& site,double exposure,int degree){
    if(p.a==0)return {};
    auto f=[&](double u,double v){
        return site.density(V{lx+u*sizeL,ly+v*sizeL,H}-site.p)*(4*sizeL*sizeL*exposure);
    };
    if(degree==0)return f(0,0)*p.a;
    if(degree==1)return f(p.x/p.a,p.y/p.a)*p.a;
    constexpr double r=.816496580927726; // sqrt(2/3)
    V v=f(0,0)*(p.a-(p.xx+p.yy)/sq(r));
    for(int i=0;i<5;i++){
        double t=i*pi2/5,a=cos(t),b=sin(t);
        double w=(p.xx+p.yy)+2*r*(a*p.x+b*p.y)+2*((a*a-b*b)*(p.xx-p.yy)+4*a*b*p.xy);
        v=v+f(r*a,r*b)*(w/(5*sq(r)));
    }
    return v;
}
int halfPanes(bool product){
    Domain s;
    array<double,layers> opacity{};
    for(int i:{0,1}) {
        opacity[i]=.5;
        s.root[i]=1;
        s.edges.push_back({{.5,-.5,0},{.5,1.5,0},i,1});
    }
    SweepCost c;
    auto h=integrate(s,c);
    auto p=h.evaluate(opacity);
    if(product)p.a=sq(.75);
    cout<<"coincident area "<<p.a<<" expected .625; first "<<p.x<<" expected .1875\n";
    if(p.a!=.625||abs(p.x-.1875)>1e-12){cerr<<"FAIL coincident attenuation\n";return 1;}
    // Crossing sheets, one side of each diagonal: four cells.
    s.edges={{{0,.25,0},{1,.75,0},0,1},{{0,.75,0},{1,.25,0},1,1}};
    s.root={};
    auto m=integrate(s,c);
    assert(m.bins.size()==4);
    for(auto& b:m.bins)assert(abs(b.p.a-(b.key[0]==b.key[1]?.375:.125))<1e-12);
    return 0;
}
struct LayerTest {
    array<Domain,S*poses> all;
    array<array<double,layers>,S*poses> counts{};
    struct Truth {
        array<array<double,total>,2> t;
        Truth(){for(auto& a:t)a.fill(1);}
    };
    array<Truth,sites*poses> dense;
};
struct Metric {
    vector<long> x;
    void print(){
        sort(x.begin(),x.end());
        cout<<" "<<accumulate(x.begin(),x.end(),0.)/x.size()<<"/"<<x[ceil(.99*x.size())-1]<<"/"<<x.back();
    }
};
int moments(bool product,bool angular=false){
    if(int bad=halfPanes(product))return bad;
    auto test=make_unique<LayerTest>();
    auto draws=model::scene();
    array<array<double,layers>,2> opacity{};
    Work setup;
    for(int d=0;d<layers;d++) {
        auto& draw=draws[d];
        opacity[0][d]=draw.opacity;opacity[1][d]=.14+.5*draw.opacity;
        Indexed topo(draw.mesh,setup);
        int count=draw.kind==model::Motion::Static?1:poses;
        for(int k=0;k<count;k++) {
            Scene scene(draw,(49+k)/60.,setup);
            array<Profile,S> active;
            bin(scene,topo,active,setup,true);
            for(int j=0;j<S;j++){
                V p=ground(j);
                auto mean=average(scene,topo,active[j],p);
                for(int f=k;f<(count==1?poses:k+1);f++){
                    test->all[f*S+j].append(d,scene,topo,active[j],p);
                    test->counts[f*S+j][d]=mean.n;
                }
            }
            for(int j=0;j<sites;j++){
                V p=ground(probe(j));
                for(int i=0;i<total;i++){
                    int n=scene.layers(p,lattice(i),setup.pointBox,setup.pointTri);
                    for(int edit:{0,1}){
                        double tr=pow(1-opacity[edit][d],n);
                        for(int f=k;f<(count==1?poses:k+1);f++)test->dense[f*sites+j].t[edit][i]*=tr;
                    }
                }
            }
        }
    }
    array<Metric,11> measures;
    long bins=0,constant=0,edgeBytes=0;
    double err=0;
    vector<Histogram> cache;
    for(int i=0;i<S*poses;i++){
        const auto& domain=test->all[i];
        SweepCost c;
        auto h=integrate(domain,c);
        auto check=h.evaluate({});
        for(double z:{check.a-1,check.x,check.y,check.xx-1./3,check.xy,check.yy-1./3})
            err=max(err,abs(z));
        for(int d=0;d<layers;d++){
            double mean=0;
            for(auto& b:h.bins)mean+=b.p.a*b.key[d];
            err=max(err,abs(mean-test->counts[i][d]));
        }
        if(err>1e-8){cerr<<"FAIL moment conservation "<<i<<" "<<err<<"\n";return 1;}
        int j=0;
        for(long x:{long(domain.edges.size()),c.pairs,c.cross,c.events,c.slabs,c.visits,c.compares,c.cells,c.find,c.high,long(h.bins.size())})
            measures[j++].x.push_back(x);
        bins+=h.bins.size();constant+=h.bins.size()==1;edgeBytes+=domain.edges.size()*sizeof(Domain::Edge);
        cache.push_back(move(h));
    }
    long verified=0;
    for(int i=S*poses-1;i>=0;i--){
        SweepCost audit;
        auto rebuilt=integrate(test->all[i],audit);
        Power a=cache[i].evaluate(opacity[1]),b=rebuilt.evaluate(opacity[1]);
        assert((bit_cast<array<uint64_t,6>>(a)==bit_cast<array<uint64_t,6>>(b)));
        ++verified;
    }
    cout<<scientific<<"max conservation error "<<err<<" verified "<<verified<<" bins "<<bins<<" constant "<<constant
        <<" logicalBinB "<<bins*sizeof(Histogram::Bin)<<" expandedEdgeB "<<edgeBytes<<"\n";
    cout<<"mean/p99/max edges pairs crossings events slabs activeVisits compares cells binScans scratchB bins\n"<<fixed<<setprecision(2);
    for(auto& m:measures)m.print();
    cout<<endl;
    for(int row:{0,1,2}){
        int edit=row==1;
        array<Score,5> scores;
        Metric edgeCosts;
        double exposure=edit?16.:8.;
        for(int f=0;f<poses;f++)for(int j=0;j<sites;j++){
            int id=probe(j);
            V p=ground(id);
            auto eye=model::camera_eye((49+f)/60.);
            Site s{p,unit(V{eye.x,eye.y,eye.z}-p),{.18,.18,.18},.81};
            if(row==2){
                // Off-model stress: move a narrow peak through the lamp.
                s.view=unit(V{p.x-lx+.31-.19*f,p.y-ly+.09,H});
                s.alpha=.012;
            }
            V ref,coarse;
            const auto& dense=test->dense[f*sites+j].t[edit];
            for(int i=0;i<total;i++){
                V v=s.density(lattice(i)-p)*(dense[i]*4*sizeL*sizeL*exposure);
                if(i<rough)coarse=coarse+v/rough;else ref=ref+v/fine;
            }
            scores[0].add(coarse,ref,f,j);
            Power power=cache[f*S+id].evaluate(opacity[edit]);
            for(int n=0;n<3;n++)scores[n+1].add(estimate(power,s,exposure,n),ref,f,j);
            if(angular) {
                Angular fit(s);
                SweepCost work;
                auto h=integrate(test->all[f*S+id],work,&fit);
                scores[4].add(fit.evaluate(h,opacity[edit],exposure),ref,f,j);
                edgeCosts.x.push_back(2*fit.count);
            }
        }
        cout<<setprecision(8)<<"row "<<row<<" linearRMS codeRMS code99 codeMax adjacentRMS negatives\n";
        for(int i=0;i<(angular?5:4);i++)scores[i].print(array<string,5>{"refDelta","center","centroid","quadratic","warp"}[i]);
        if(angular){cout<<"angles";edgeCosts.print();cout<<endl;}
    }
    return 0;
}
