#pragma once
// Project only the nine edges incident to at least one visible face.
// A convex cube contributes one front layer. Different cubes are disjoint.
struct XY {double x,y;};
struct Edge { XY a,b; };
struct Work {
    I lines=0,bin=0,pairs=0,pieces=0,probes=0,states=0,terms=0,extra=0,miss=0,active=0;
    I largest=0,maxPieces=0,peak=0,interior=0;
};
vector<Edge> project(const Shot& s,Cube cube){
    XY p[8];
    for(int i=0;i<8;i++){
        V v=cube.c+V{i&1?halfBox:-halfBox,i&2?-halfBox:halfBox,i&4?halfBox:-halfBox};
        p[i]={s.width*.5+dot(v,s.right)*s.scale,s.height*.5-dot(v,s.up)*s.scale};
    }
    vector<Edge> edges;
    for(int i=1;i<8;i++)for(int bit:{1,2,4})
        if(!(i&bit))edges.push_back({p[i],p[i|bit]});
    assert(edges.size()==9);
    return edges;
}
struct Bin {
    vector<int> candidates;
    vector<Edge> edges;
};
bool trim(Edge e,int x,int y,Edge& result){
    double a=0,b=1,dx=e.b.x-e.a.x,dy=e.b.y-e.a.y;
    auto slab=[&](double origin,double d){
        if(!d)return origin>0 && origin<1;
        double l=-origin/d,r=(1-origin)/d;
        a=max(a,min(l,r));b=min(b,max(l,r));return a<b;
    };
    if(!slab(e.a.x-x,dx)||!slab(e.a.y-y,dy))return false;
    auto at=[&](double t){return XY{clamp(e.a.x-x+t*dx,0.,1.),clamp(e.a.y-y+t*dy,0.,1.)};};
    result={at(a),at(b)};
    return true;
}
struct Weight {Key key;double area;};
using Words=vector<Weight>;
void add(Words& w,Key key,double area){
    for(auto& item:w)if(item.key==key){item.area+=area;return;}
    w.push_back({key,area});
}
struct Line {
    double lo,hi,base,slope;
    double x(double y)const{return base+y*slope;}
};
template<class F>
Words integrate(const vector<Edge>& edges,F sample,Work* work,bool transpose=false){
    if(edges.empty()){
        if(work)++work->pieces;
        return {{sample(.5,.5),1}};
    }
    vector<double> stops{0,1};
    vector<Line> lines;
    for(auto [a,b]:edges){
        if(transpose){swap(a.x,a.y);swap(b.x,b.y);}
        if(a.y>b.y)swap(a,b);
        stops.push_back(a.y);stops.push_back(b.y);
        if(b.y-a.y<1e-12)continue;
        double slope=(b.x-a.x)/(b.y-a.y);
        Line q{a.y,b.y,a.x-a.y*slope,slope};
        for(auto e:lines){
            if(work)++work->pairs;
            if(q.slope==e.slope)continue;
            double y=(e.base-q.base)/(q.slope-e.slope);
            if(y>max(q.lo,e.lo) && y<min(q.hi,e.hi))stops.push_back(y);
        }
        lines.push_back(q);
    }
    sort(stops.begin(),stops.end());
    Words out;
    vector<double> columns;
    double total=0;I pieces=0;
    for(size_t j=1;j<stops.size();j++){
        double dy=stops[j]-stops[j-1],y=stops[j]-.5*dy;
        if(dy<1e-12)continue;
        columns={0,1};
        for(auto e:lines)if(y>e.lo && y<e.hi)columns.push_back(clamp(e.x(y),0.,1.));
        sort(columns.begin(),columns.end());
        for(size_t i=1;i<columns.size();i++){
            double dx=columns[i]-columns[i-1],x=columns[i]-.5*dx;
            if(dx*dy<1e-13)continue;
            add(out,transpose?sample(y,x):sample(x,y),dx*dy);
            total+=dx*dy;++pieces;
        }
    }
    assert(abs(total-1)<1e-8);
    if(work){
        work->pieces+=pieces;work->maxPieces=max(work->maxPieces,pieces);
        work->largest=max(work->largest,I(edges.size()));
    }
    return out;
}
