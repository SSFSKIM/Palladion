#pragma once
#include "events.h"
#include <iomanip>

// Whole-frame candidate census. Deliberately charge every tile against
// every layer retained there. No lighting or per-pixel quality prediction.
struct Census {
    long long poses=0,faces=0,boxTests=0,hullTests=0,references=0;
    long long scans=0,slabClips=0,spans=0,maxLength=0,inverses=0;
    bool shortAxis=false;
    long long tiles=0,active=0,partial=0,dense=0,pixels=0,support=0,laneVisits=0;
    double residual=0;
    vector<int> fan;
    void summary(string name,int scale,int tile,bool reduced) {
        sort(fan.begin(),fan.end());
        auto pct=[&](int n){return fan.at((fan.size()-1)*n/100);};
        cout<<fixed<<setprecision(5)<<name<<" "<<scale<<" "<<tile<<" "<<reduced
            <<" "<<poses<<" "<<faces<<" "<<boxTests<<" "<<hullTests<<" "<<references
            <<" "<<tiles<<" "<<active<<" "<<partial<<" "<<dense
            <<" "<<support*100./pixels<<" "<<double(laneVisits)/support
            <<" "<<pct(50)<<" "<<pct(99)<<" "<<fan.back()<<" "<<residual
            <<" "<<shortAxis<<" "<<scans<<" "<<slabClips<<" "<<inverses
            <<" "<<spans<<" "<<maxLength<<endl;
    }
};
struct Bin {int layers=0;bool moving=false,edge=false;};
void census(Census& result,Scene a,double length,int scale,int tile,bool reduced) {
    const int width=1920*scale,height=1080*scale;
    int rows=(height+tile-1)/tile,cols=(width+tile-1)/tile;
    vector<Bin> cells(rows*cols);
    bool blades=a.k+.5*length<drop;
    auto sample=[&](double t){
        Scene sc{a.washer,a.k+t*length};
        auto geometry=mesh(sc,blades,reduced);
        vector<Projection> samples;
        for(auto& f:geometry) samples.emplace_back(f,sc.camera());
        return samples;
    };
    auto start=sample(0),mid=sample(.5),end=sample(1);
    // Validation, not used for bin construction.
    auto q1=sample(.25),q3=sample(.75);
    result.poses+=3;
    result.faces+=3*start.size();
    for(size_t id=0;id<start.size();id++){
        Motion face{{start[id],mid[id],end[id]},{}};
        auto& p=face.p;
        V controls[9];
        Box bounds;
        for(int i=0;i<3;i++){
            controls[3*i]=p[0].p[i];
            controls[3*i+1]=p[1].p[i]*2-(p[0].p[i]+p[2].p[i])*.5;
            controls[3*i+2]=p[2].p[i];
            for(int j:{0,1}){
                V d=interp(p[0].p[i],p[1].p[i],p[2].p[i],j?.75:.25)
                    -(j?q3:q1)[id].p[i];
                result.residual=max(result.residual,scale*hypot(d.x,d.y));
            }
        }
        for(auto u:controls) bounds.add(u*scale);
        int left=max(0,int(floor(bounds.x0/tile))),right=min(cols-1,int(floor(bounds.x1/tile)));
        int top=max(0,int(floor(bounds.y0/tile))),bottom=min(rows-1,int(floor(bounds.y1/tile)));
        struct Slab {V axis; double lower=1e100,upper=-1e100;};
        Slab slabs[3];
        for(int j=0;j<3;j++){
            V e=p[1].p[j]-p[1].p[(j+1)%3];
            auto& s=slabs[j];
            s.axis={e.y,-e.x,0};
            for(auto v:controls){
                double d=dot(v,s.axis)*scale;
                s.lower=min(s.lower,d);s.upper=max(s.upper,d);
            }
        }
        bool moving=a.washer || p[0].id==3;
        // Alternative producer: invert the same slab inequalities on a
        // row. Optionally transpose to minimize independent line solves.
        bool flip=result.shortAxis && bottom-top>right-left;
        int first=flip?left:top,last=flip?right:bottom;
        int begin=flip?top:left,endCol=flip?bottom:right;
        if(last<first || endCol<begin) continue;
        double inv[3];
        for(int j=0;j<3;j++){
            double q=(flip?slabs[j].axis.y:slabs[j].axis.x)*tile;
            inv[j]=q!=0?1/q:0;
            result.inverses+=q!=0;
        }
        vector<pair<int,int>> intervals;
        for(int i=first;i<=last;i++){
            result.scans++;
            double lo=begin,hi=endCol;
            for(int j=0;j<3;j++){
                result.slabClips++;
                auto &s=slabs[j];
                double d=(flip?s.axis.x:s.axis.y)*((i+.5)*tile);
                double r=(abs(s.axis.x)+abs(s.axis.y))*.5*tile+1e-8;
                if(!inv[j]){
                    if(d+r<s.lower || d-r>s.upper) hi=lo-1;
                } else {
                    double a0=(s.lower-d-r)*inv[j]-.5;
                    double a1=(s.upper-d+r)*inv[j]-.5;
                    lo=max(lo,min(a0,a1));
                    hi=min(hi,max(a0,a1));
                }
                if(lo>hi) break;
            }
            // Convert only after clipping to the finite viewport.
            int l=0,h=-1;
            if(lo<=hi){
                l=int(ceil(lo)); h=int(floor(hi));
                if(l<=h){
                    result.spans++;
                    result.maxLength=max(result.maxLength,1LL+h-l);
                }
            }
            intervals.push_back({l,h});
        }
        // Standing pointwise oracle: compare actual membership for every
        // triangle/tile pair, not aggregate counts or endpoint tolerances.
        for(int y=top;y<=bottom;y++) for(int x=left;x<=right;x++){
            result.boxTests++;
            bool miss=false;
            for(auto& s:slabs) {
                result.hullTests++;
                double d=dot(V{(x+.5)*tile,(y+.5)*tile,0},s.axis);
                double r=(abs(s.axis.x)+abs(s.axis.y))*.5*tile+1e-8;
                if(d+r<s.lower || d-r>s.upper){miss=true;break;}
            }
            auto [l,h]=intervals[(flip?x:y)-first];
            int t=flip?y:x;
            if((t>=l && t<=h)==miss) throw runtime_error("swept bin membership mismatch");
            if(miss) continue;
            result.references++;
            auto& bin=cells[y*cols+x];
            ++bin.layers;
            bin.moving|=moving;
            if(!moving || bin.edge) continue;
            // Spatial diagnostic only. Omission even on full coverage
            // would require a separate shading and order proof.
            bool pos=true,neg=true;
            for(int dx:{0,1}) for(int dy:{0,1}) {
                Track track(face,double((x+dx)*tile)/scale,double((y+dy)*tile)/scale);
                V h=track.e[1]*2-(track.e[0]+track.e[2])*.5;
                for(V e:{track.e[0],h,track.e[2]}){
                    pos &= min({e.x,e.y,e.z})>0;
                    neg &= max({e.x,e.y,e.z})<0;
                }
            }
            bin.edge=!(pos||neg);
        }
    }
    result.tiles+=cells.size();
    result.pixels+=width*height;
    for(int y=0;y<rows;y++) for(int x=0;x<cols;x++){
        auto& b=cells[y*cols+x];
        if(!b.moving) continue;
        int area=min(tile,width-x*tile)*min(tile,height-y*tile);
        result.active++;
        result.partial+=b.edge;
        result.dense+=b.layers>32;
        result.support+=area;
        result.laneVisits+=area*b.layers;
        result.fan.push_back(b.layers);
    }
}
void survey() {
    cout<<"shot scale tile reduced poses triangles boxTests axisTests refs tiles active partial above32 %pixels"
          " proposalsPerPixel p50 p99 peak quarterResidualPx shortAxis scans slabClips inverses spans maxSpan"<<endl;
    for(bool shorter:{false,true}) for(bool washer:{false,true}) for(int scale:{1,2})
    for(int tile:{8,16}) for(bool reduced:{false,true}) {
        Census r;
        r.shortAxis=shorter;
        if(washer) {
            for(int k:{36,52,108,139,180,205,252,324,327}){
                if(k==327){
                    census(r,{true,327},drop-327,scale,tile,reduced);
                    census(r,{true,drop},328-drop,scale,tile,reduced);
                } else census(r,{true,double(k)},1,scale,tile,reduced);
            }
        } else for(int k=45;k<=63;k++) census(r,{false,double(k)},1,scale,tile,reduced);
        r.summary(washer?"washer":"disc",scale,tile,reduced);
    }
}
