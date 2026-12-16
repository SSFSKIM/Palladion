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
            V a=(project(p,m.v[e.a])-corner)/(2*sizeL);
            V b=(project(p,m.v[e.b])-corner)/(2*sizeL);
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
Histogram integrate(const Domain& domain,SweepCost& c) {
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
