// Second representation: re-index receiver points on a lamp edit. Choose
// the point at which the first count is needed as the coordinate origin,
// so a triangle's projected footprint and depth test use the same grid.
struct Chart {
    static constexpr int B=96;
    array<int,B*B> head;
    array<int,S> link;
    array<V,S> points;
    V o;
    static V map(V p,V o) {
        double r=1/(H-p.z);
        return {(p.x-o.x)*r,(p.y-o.y)*r,r};
    }
    static int index(double x){return clamp(int(floor((x+1.25)*B/2.5)),0,B-1);}
    Chart(const Wave& wave,Lamp lamp):o(lamp.lo){
        head.fill(-1);
        for(int i=0;i<S;i++){
            V p=points[i]=map(wave.sites[i],o);
            int bin=B*index(p.y)+index(p.x);
            link[i]=head[bin];head[bin]=i;
        }
    }
};
struct ChartCost {
    long projected=0,triangles=0,rejected=0,cells=0,candidates=0,covered=0,increment=0;
    long words=0,deltaTests=0,deltaEdges=0,deltaCandidates=0,deltaCells=0,peak=0;
    void show(int d)const{
        cout<<"chart "<<d<<" projected "<<projected<<" faces "<<triangles<<" behind "<<rejected
            <<" cells "<<cells<<" candidates "<<candidates<<" covered "<<covered<<" increment "<<increment
            <<" vertexBytes "<<words<<" shiftCells "<<deltaCells<<" shiftCandidates "<<deltaCandidates
            <<" shiftEdges "<<deltaEdges<<" shiftTests "<<deltaTests<<" scratchPeak "<<peak<<"\n";
    }
};
struct Anchor3 {
    vector<V> chart;
    array<int,S> counts{};
    Anchor3(const Chart& receivers,const Wave& wave,const Scene& scene,const Indexed& topology,
             ChartCost& cost,bool depth) {
        chart.reserve(scene.v.size());
        for(auto p:scene.v)chart.push_back(Chart::map(p,receivers.o));
        cost.projected+=scene.v.size();
        cost.words+=chart.size()*sizeof(V);
        cost.peak=max(cost.peak,long(chart.capacity()*sizeof(V)+sizeof(counts)));
        auto& id=topology.source;
        for(size_t i=0;i<id.size();i+=3) {
            ++cost.triangles;
            V a=chart[id[i]],b=chart[id[i+1]],c=chart[id[i+2]];
            if(max({a.z,b.z,c.z})<=wave.near){++cost.rejected;continue;}
            int x0=Chart::index(min({a.x,b.x,c.x})),x1=Chart::index(max({a.x,b.x,c.x}));
            int y0=Chart::index(min({a.y,b.y,c.y})),y1=Chart::index(max({a.y,b.y,c.y}));
            V e=b-a,f=c-a;
            double d=cross(e,f).z;
            if(d==0)continue;
            for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++) {
                ++cost.cells;
                for(int j=receivers.head[y*Chart::B+x];j>=0;j=receivers.link[j]) {
                    ++cost.candidates;
                    V p=receivers.points[j];
                    double u=cross(p-a,f).z/d,v=cross(e,p-a).z/d;
                    if(u<0||v<0||u+v>1)continue;
                    ++cost.covered;
                    // 1/(H-z) is affine on a chart-projected triangle.
                    if(!depth||p.z<a.z+e.z*u+f.z*v){++counts[j];++cost.increment;}
                }
            }
        }
    }
};
// A light expressed relative to its lower-left point is positive in
// both coordinates. Tight support is one-sided, unlike a world-origin
// interval. The clipped portion of a straddling edge is still included.
void relative(const Scene& m,const Indexed& topo,const Wave& wave,const Lamp& lamp,
              const Chart& chart,const Anchor3& anchor,array<Changes,S>& changes,ChartCost& cost) {
    Stats3 w;
    vector<int> signs;
    for(auto f:m.signs) {
        double x=f.eval(lamp.lo+V{sizeL,sizeL,0}),d=sizeL*(abs(f.n.x)+abs(f.n.y));
        signs.push_back(x>d?1:x< -d?-1:0);
    }
    for(int i=0;i<int(topo.mate.size());i++) {
        if(topo.mate[i]==Indexed::skip)continue;
        int f=i/3,g=topo.mate[i];
        int a0=signs[f],b0=g?(g>0?1:-1)*signs[abs(g)-1]:0;
        if(a0&&g&&b0==-a0)continue;
        auto link=topo.edge(i);
        V a=anchor.chart[link.a],b=anchor.chart[link.b];
        if(max(a.z,b.z)<=wave.near)continue;
        Bounds box;
        for(auto v:{a,b}) {
            box.add(v);
            box.add(v-V{1,1,0}*max(0.,2*sizeL*(v.z-wave.near)));
        }
        int x0=Chart::index(box.x),x1=Chart::index(box.z);
        for(int y=Chart::index(box.y);y<=Chart::index(box.t);y++)for(int x=x0;x<=x1;x++) {
            ++cost.deltaCells;
            for(int j=chart.head[y*Chart::B+x];j>=0;j=chart.link[j]) {
                ++cost.deltaCandidates;
                V p=wave.sites[j];
                int jump=a0?a0:-m.signs[f].sign(p);
                if(g)jump+=b0?b0:(g>0?-1:1)*m.signs[abs(g)-1].sign(p);
                if(jump)changes[j].add(m.v[link.a],m.v[link.b],p,jump,lamp,j,w,false);
            }
        }
    }
    cost.deltaTests+=w.tests;cost.deltaEdges+=w.passed;
}
