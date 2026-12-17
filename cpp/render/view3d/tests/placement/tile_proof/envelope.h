#pragma once
struct Cell {Poly p;int id;};
struct Stop {const char* reason;};
struct Work : Count {
    I comparisons=0,shifts=0,pixels=0;
    int kept=0;
    string why="ok";
    void print(string label) const {
        cout<<label<<" "<<why<<" keep="<<kept<<" gate="<<find<<","<<reject
            <<" sort="<<comparisons<<","<<shifts<<" cells="<<visits
            <<" tests="<<planes<<","<<verts<<" clips="<<cut.clips<<","<<cut.vertices
            <<" peak="<<peak<<","<<maxV<<" writes="<<emits<<" pieces="<<pixels
            <<" ink="<<vectorWork.edges<<","<<vectorWork.clips<<endl;
    }
};
// Order is only a work optimization; draw ID settles positive-area
// depth ties in every order. Inputs are opaque with affine reversed Z.
void order(IDs& ids,const Tile& t,Work& w) {
    for(int i=1;i<int(ids.size());i++) {
        int j=i,a=ids[i];
        double z=t.faces[a].z({4,4});
        while(j>0) {
            ++w.comparisons;
            int b=ids[j-1];
            double v=t.faces[b].z({4,4});
            if(z<v || (z==v && a<b)) break;
            ids[j]=b;--j;++w.shifts;
        }
        ids[j]=a;
    }
}
constexpr size_t maxCells=24,maxCorners=12;
vector<Cell> solve(const Tile& t,const IDs& ids,Work& w,bool cap) {
    vector<Cell> cells{{box(0,0,8,8),-1}};
    for(int i:ids) {
        vector<Cell> next;
        auto emit=[&](Poly p,int id) {
            if(p.size()<3 || moment(p,{}).a==0) return;
            if(cap && next.size()==maxCells) throw Stop{"cells"};
            if(cap && p.size()>maxCorners) throw Stop{"vertices"};
            w.maxV=max(w.maxV,int(p.size()));
            next.push_back({move(p),id});
            ++w.emits;
            w.peak=max(w.peak,int(next.size()));
        };
        auto& a=t.faces[i];
        for(auto& cell:cells) {
            ++w.visits;
            int j=cell.id;
            auto side=[&](int k,Pt x) {
                if(k<3) return a.side(k,x);
                if(j==-1) return 1.;
                return a.z(x)-t.faces[j].z(x);
            };
            // Look for an early separating plane, depth first.
            bool skip=false;
            int mask=0;
            for(int k:{3,0,1,2}) {
                ++w.planes;
                double l=1e30,h=-1e30;
                for(auto x:cell.p) {
                    double d=side(k,x);l=min(l,d);h=max(h,d);
                    ++w.verts;
                }
                if(h<0 || (h==0 && (l<0 || k!=3 || i<j))) {
                    skip=true;
                    break;
                }
                if(l<0) mask|=1<<k;
            }
            if(skip || !mask) {emit(cell.p,skip?j:i);continue;}
            // Peel the convex complement in disjoint pieces. Areas
            // on a shared edge have zero measure.
            Poly inside=cell.p;
            for(int k=0;k<4 && !inside.empty();k++) if(mask&(1<<k)) {
                auto rem=clip(inside,[&](Pt x){return -side(k,x);},w.cut);
                emit(move(rem),j);
                inside=clip(inside,[&](Pt x){return side(k,x);},w.cut);
                if(cap && inside.size()>maxCorners) throw Stop{"vertices"};
            }
            emit(move(inside),i);
        }
        cells=move(next);
    }
    return cells;
}
using Picture=vector<array<M,64>>;
Picture render(const Tile& t,Work& w,bool bounded,bool front,bool pairOnly=false) {
    if(bounded && t.faces.size()>128) throw Stop{"input"};
    if(bounded && t.ink.size()>32) throw Stop{"ink"};
    auto ids=bounded?gate(t,w):all(t);
    w.kept=ids.size();
    if(bounded && ids.size()>64) throw Stop{"survivors"};
    if(pairOnly) {
        // Two max selections by centre depth, no sorting of the tail.
        for(int k=0;k<min(2,int(ids.size()));k++) {
            int m=k;
            for(int j=k+1;j<int(ids.size());j++) {
                ++w.comparisons;
                auto z=[&](int i){return t.faces[ids[i]].z({4,4});};
                if(z(j)>z(m) || (z(j)==z(m) && ids[j]>ids[m])) m=j;
            }
            if(k!=m) {swap(ids[k],ids[m]);w.shifts+=2;}
        }
    } else if(front) order(ids,t,w);
    auto cells=solve(t,ids,w,bounded);
    // The full owner histogram is audit output, not tile scratch.
    Picture p(t.faces.size()+1);
    for(auto& a:cells) {
        double l=8,r=0,b=8,h=0;
        for(auto q:a.p) {
            l=min(l,q.x);r=max(r,q.x);b=min(b,q.y);h=max(h,q.y);
        }
        for(int y=max(0,int(floor(b)));y<min(8,int(ceil(h)));y++)
            for(int x=max(0,int(floor(l)));x<min(8,int(ceil(r)));x++) {
                ++w.pixels;
                auto z=clip(a.p,[&](Pt v){return v.x-x;},w.cut);
                z=clip(z,[&](Pt v){return x+1-v.x;},w.cut);
                z=clip(z,[&](Pt v){return v.y-y;},w.cut);
                z=clip(z,[&](Pt v){return y+1-v.y;},w.cut);
                auto m=repair(z,t.ink,{double(x),double(y)},t.opacity,w.vectorWork);
                auto& dst=p[a.id+1][8*y+x];
                dst=dst+m.visible;
            }
    }
    return p;
}
