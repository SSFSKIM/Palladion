#pragma once
// Evaluation only. No BVH or candidate camera bounds in the projected
// triangle oracle. Every competitor participates, including back faces.
namespace audit {
using axis::Pixel;
using barlight::check;
struct Bill {
    long vertices=0,triangles=0,rows=0,pairs=0,overlaps=0;
    long laneTests=0,lanes=0,firstForeign=0,behind=0;
    size_t peakVertexBytes=0;
};
struct Cell {
    unsigned touches=0,laneSupport=0;
    bool old=false;
};
struct Point {double x,y;};
bool overlaps(Point a,Point b,Point c,int x,int y){
    // x/y intervals were checked by the inclusive raster range.
    // Include boundary contact; do not use the triangle winding to cull.
    for(auto [u,v]:{pair{a,b},pair{b,c},pair{c,a}}){
        double nx=v.y-u.y,ny=u.x-v.x;
        auto project=[&](Point q){return nx*(q.x-u.x)+ny*(q.y-u.y);};
        double root=project({double(x),double(y)});
        double lo=root+min(nx,0.)+min(ny,0.);
        double hi=root+max(nx,0.)+max(ny,0.);
        double third=project(a)+project(b)+project(c);
        double e=1e-9*(1+abs(nx)+abs(ny));
        if(lo>max(0.,third)+e || hi<min(0.,third)-e)return false;
    }
    return true;
}
struct Raster {
    vector<vector<pair<int,int>>> rows;
    int minY,maxY=0;
    explicit Raster(const vector<Pixel>& sites,int h):rows(h),minY(h){
        for(int i=0;i<int(sites.size());++i){
            auto [x,y]=sites[i];
            rows.at(y).emplace_back(x,i);
            minY=min(y,minY);maxY=max(y,maxY);
        }
        for(auto& row:rows)sort(row.begin(),row.end());
    }
    void scan(const Camera& c,int j,vector<Cell>& cells,Bill& work)const{
        vector<Point> q;
        for(const auto& p:c.poses){
            if(p.d->id==1||p.d->id==3)continue;
            q.clear();
            for(auto v:p.d->verts){
                V h=p.origin+p.rot.map(v.p);
                double z=dot(h,c.forward);
                check(z>.1&&z<100,"audit needs clipping");
                q.push_back({.5*c.width+c.focal*dot(h,c.right)/z,
                             .5*c.height-c.focal*dot(h,c.up)/z});
            }
            work.vertices+=long(q.size());
            work.peakVertexBytes=max(work.peakVertexBytes,q.capacity()*sizeof(Point));
            for(auto f:p.d->faces){
                ++work.triangles;
                Point a=q[f[0]],b=q[f[1]],d=q[f[2]];
                constexpr double eps=1e-9;
                double bottom=max({a.y,b.y,d.y})+eps,top=min({a.y,b.y,d.y})-eps;
                if(bottom<minY||top>maxY+1)continue;
                int y0=max(minY,int(ceil(top))-1),y1=min(maxY,int(floor(bottom)));
                int x0=int(ceil(min({a.x,b.x,d.x})-eps))-1;
                int x1=int(floor(max({a.x,b.x,d.x})+eps));
                for(int y=y0;y<=y1;++y){
                    ++work.rows;
                    const auto& row=rows[y];
                    if(row.empty()||row.front().first>x1||row.back().first<x0)continue;
                    auto it=lower_bound(row.begin(),row.end(),pair{x0,-1});
                    for(;it!=row.end()&&it->first<=x1;++it){
                        ++work.pairs;
                        if(overlaps(a,b,d,it->first,y)){
                            ++work.overlaps;
                            cells[it->second].touches|=1u<<j;
                        }
                    }
                }
            }
        }
    }
};
// Repeat the locked full-scene lane control without lighting. Distinguish
// any competitor at any depth from a foreign first hit and a hidden bar.
void lanes(const Camera& c,int frame,int j,const vector<Pixel>& sites,vector<Cell>& cells,Bill& work){
    vector<Face> list;
    Stack stack;
    for(size_t i=0;i<sites.size();++i){
        auto [x,y]=sites[i];
        c.collect(x,y,list);
        for(int k=0;k<4;++k){
            stackAt(list,c.ray(x+barlight::dx[k],y+barlight::dy[k]),true,stack);
            ++work.lanes;
            work.laneTests+=long(list.size());
            check(!stack.empty(),"floor missing");
            bool foreign=false,hidden=false;
            for(auto hit:stack){
                hidden|=foreign&&hit.draw==3;
                foreign|=hit.draw!=1&&hit.draw!=3;
            }
            if(foreign)cells[i].laneSupport|=1u<<j;
            work.behind+=hidden;
            work.firstForeign+=stack.front().draw!=1&&stack.front().draw!=3;
            if(frame==51&&c.width==320&&x==160&&y==124&&j==0&&k==2){
                auto depth=[&](int id){
                    for(auto hit:stack)if(hit.draw==id)return hit.z;
                    return 0.;
                };
                check(stack.front().draw==6&&depth(4)>0&&depth(4)+1e-5<depth(3),"upright control");
            }
        }
    }
}
} // namespace audit
