#pragma once
#include <queue>
namespace angular {
struct Atom {V l;double flux;};
using Sky=vector<Atom>;
Sky bake(const Patch* map,int m,int n){
    Sky sky;
    vector<array<double,3>> lon(n);
    for(int j=0;j<n;j++)for(int k=0;k<3;k++)lon[j][k]=ring(map[k],tau*(j+.5)/n);
    for(int i=0;i<m;i++){
        double u=(i+.5)/m,theta=kPi*u*u,z=cos(theta),r=sin(theta);
        array<double,3> a;
        for(int k=0;k<3;k++)a[k]=radial(map[k],theta);
        for(int j=0;j<n;j++){
            double p=tau*(j+.5)/n;
            double w=inner_product(a.begin(),a.end(),lon[j].begin(),0.);
            sky.push_back({{r*cos(p),r*sin(p),z},w*r*tau*tau*u/(m*n)});
        }
    }
    return sky;
}
Site moving(int i,bool grazing){
    double p=tau*(i+.127)/96;
    double c=grazing?.085+.055*cos(3*p):.46+.24*cos(3*p);
    Site s(c);
    // Change the reflection axis as well as rolling the local basis.
    double t=.165*sin(p+.3),q=2*p+.12*cos(p);
    auto twist=[&](V l){
        V a{l.x*cos(q)-l.y*sin(q),l.x*sin(q)+l.y*cos(q),l.z};
        return V{a.x*cos(t)+a.z*sin(t),a.y,a.z*cos(t)-a.x*sin(t)};
    };
    s.n=twist(s.n);s.v=twist(s.v);
    assert(abs(dot(s.n,s.v)-c)<1e-12);
    return s;
}
double brute(const Sky& sky,Site s){
    double sum=0;
    for(auto a:sky)sum+=a.flux*s.response(a.l);
    return sum;
}
struct Node {
    Atom rep;
    double extent,cost;
    int begin,end,left=-1;
};
struct Tree {
    Sky sky;
    vector<Node> nodes;
    long visits=0,compares=0;
    using Queue=priority_queue<pair<double,int>>;
    Queue work;
    void insert(int start,int end){
        V moment{};double flux=0;
        for(int j=start;j<end;j++){
            flux+=sky[j].flux;
            moment=moment+sky[j].l*sky[j].flux;
        }
        V l=normalize(moment);
        double cost=0,radius=0;
        for(int j=start;j<end;j++){
            double d=dot2(l-sky[j].l);
            cost+=d*sky[j].flux;radius=max(radius,d);
        }
        visits+=2*(end-start);
        if(cost>0&&end-start>1)work.push({cost,int(nodes.size())});
        nodes.push_back({{l,flux},sqrt(radius),cost,start,end});
    }
    explicit Tree(Sky samples):sky(std::move(samples)){
        insert(0,sky.size());
        while(nodes.size()<8191&&!work.empty()){
            int id=work.top().second;work.pop();
            auto node=nodes[id];V m{};
            for(int j=node.begin;j<node.end;j++){
                V d=sky[j].l-node.rep.l;
                m=m+d*d*sky[j].flux;
            }
            auto key=[&](Atom a){return m.x>max(m.y,m.z)?a.l.x:m.y>m.z?a.l.y:a.l.z;};
            double cut=key(node.rep);
            int mid=partition(sky.begin()+node.begin,sky.begin()+node.end,[&](Atom a){
                ++compares;return key(a)<cut;
            })-sky.begin();
            visits+=node.end-node.begin;
            if(mid==node.begin||mid==node.end)continue;
            nodes[id].left=nodes.size();
            insert(node.begin,mid);insert(mid,node.end);
        }
    }
    // The creation index of the children defines the fixed budget frontier.
    Sky fixed(int count)const{
        Sky out;
        int stop=2*count-1;
        assert(stop<=int(nodes.size()));
        for(int j=0;j<stop;j++)if(nodes[j].left<0||nodes[j].left>=stop)out.push_back(nodes[j].rep);
        assert(int(out.size())==count);
        return out;
    }
    Sky quantile(int count)const{
        Sky out;
        int j=0;double sum=0;
        double step=nodes[0].rep.flux/count;
        for(int i=0;i<count;i++){
            while(sum+sky[j].flux<(i+.5)*step)sum+=sky[j++].flux;
            out.push_back({sky[j].l,step});
        }
        return out;
    }
    // A conservative ceiling on the GGX integral in this cluster.
    // Independent extrema over the chord ball are deliberately broad.
    static double cap(Site s,const Node& b) {
        double d=b.extent,nv=s.nv,nl=dot(s.n,b.rep.l),vl=dot(s.v,b.rep.l);
        double high=min(1.,nl+d);
        if(high<=0)return 0;
        double vh=sqrt(max(0.,(1+vl-d)*.5));
        V raw=b.rep.l+s.v;
        double transverse=sqrt(dot2(raw-s.n*(nl+nv)));
        double sine2=sq(max(0.,transverse-d))/max(1e-30,2*(1+min(1.,vl+d)));
        double a=sq(sq(s.m.rough));
        double D=a/(kPi*sq(a+(1-a)*sine2));
        // nl * Vsmith increases in nl. F decreases in vh.
        double g=high*sqrt(nv*nv*(1-a)+a)+nv*sqrt(high*high*(1-a)+a);
        return b.rep.flux*D*(.04+.96*pow(1-vh,5))*.5*high/g;
    }
    struct Work {long evals=0,caps=0,pops=0,peakQueue=0;};
    double adapt(Site s,int budget,Work& met,bool useBound)const{
        struct Entry {
            double priority;
            int id;
            double estimate;
            bool operator<(const Entry& b)const{
                return priority!=b.priority?priority<b.priority:id<b.id;
            }
        };
        priority_queue<Entry> q;
        double sum=0;
        auto value=[&](int i){
            ++met.evals;
            return nodes[i].rep.flux*s.response(nodes[i].rep.l);
        };
        auto score=[&](int i,double a){
            auto& n=nodes[i];
            if(n.left<0)return;
            double score;
            if(useBound){
                double bound=cap(s,n);
                ++met.caps;
                assert(bound+1e-8>=a);
                score=bound;
            }else score=a;
            // Refinement heuristic, not a bound on the discarded integral.
            double footprint=sq(s.m.rough)*max(.05,s.nv);
            double priority=score*min(1.,sq(n.extent/footprint));
            q.push({priority+.00001*n.cost,i,a});
            met.peakQueue=max(met.peakQueue,long(q.size()));
        };
        // Begin with eight prebuilt cells. Both children replace their
        // parent. Cache active values to avoid evaluating parents twice.
        int used=0;
        for(int i=0;i<15;i++)if(nodes[i].left<0||nodes[i].left>=15){
            double a=value(i);sum+=a;score(i,a);++used;
        }
        while(!q.empty()&&used+2<=budget){
            int i=q.top().id;sum-=q.top().estimate;q.pop();++met.pops;
            for(int j=nodes[i].left;j<=nodes[i].left+1;j++){
                double a=value(j);sum+=a;score(j,a);++used;
            }
        }
        return sum;
    }
};
void compare(const Patch* map){
    auto base=bake(map,256,1024),dense=bake(map,512,2048);
    Tree tree(base);
    cout<<"map "<<(map==room?"room":"strip")<<" samples "<<base.size()<<" nodes "<<tree.nodes.size()
        <<" visits "<<tree.visits<<" partitionTests "<<tree.compares<<" bytes "<<sizeof(Node)*tree.nodes.size()<<"\n";
    for(bool graze:{false,true}){
        array<double,96> goals{};
        double delta=0;
        for(int i=0;i<96;i++){
            auto s=moving(i,graze);
            goals[i]=brute(base,s);
            if(i%8==0)delta=max(delta,peak(s.code(goals[i])-s.code(brute(dense,s))));
        }
        cout<<"grazing "<<graze<<" denseDelta12 "<<delta<<"\n";
        for(int n:{32,128,512}){
            auto points=tree.quantile(n),centres=tree.fixed(n);
            Error q,c,h,b;
            Tree::Work local,bound;
            for(int j=0;j<96;j++){
                Site s=moving(j,graze);
                q.add(s,goals[j],brute(points,s));c.add(s,goals[j],brute(centres,s));
                h.add(s,goals[j],tree.adapt(s,n,local,false));
                b.add(s,goals[j],tree.adapt(s,n,bound,true));
            }
            cout<<"budget "<<n<<" calls "<<bound.evals<<" caps "<<bound.caps<<" pops "<<bound.pops
                <<" peakQueue "<<bound.peakQueue<<"\n";
            q.print("equalFlux");c.print("centres");h.print("local");b.print("bound");
        }
    }
}
} // namespace angular
void shared(){
    angular::compare(room);
    angular::compare(strip);
}
