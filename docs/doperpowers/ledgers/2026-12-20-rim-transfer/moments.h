#pragma once
namespace transfer {
using curved::insist;
inline Moment operator+(Moment a,Moment b){return {a.a+b.a,a.x+b.x,a.y+b.y};}
inline double gap(Moment a,Moment b){
    return max({abs(a.a-b.a),abs(a.x-b.x),abs(a.y-b.y)});
}
inline Moment integral(const Ring& p){
    Moment sum;
    for(size_t i=2;i<p.size();++i){
        double m=.5*det(p[i-1]-p[0],p[i]-p[0]);
        P g=(p[0]+p[i-1]+p[i])*(1./3);
        sum=sum+Moment{m,m*g.x,m*g.y};
    }
    return sum;
}
struct Mask {
    Moment sphere,wet,joint;
    bool partial()const{return wet.a>1e-10&&wet.a<1-1e-10;}
    int phase()const{return partial()?1:wet.a>.5?2:0;}
};
struct ClipBill {
    long partial=0,fanTests=0,fanClips=0,strips=0;
    void print()const{
        cout<<"intersection partial="<<partial<<" strips="<<strips
            <<" fanTests="<<fanTests<<" clipped="<<fanClips<<'\n';
    }
};

// Clip each convex wet strip against one positively oriented
// contour fan triangle. The full sparse contour need not be convex.
inline Moment overlap(const Ring& strip,P o,P a,P b){
    Ring p=strip,q;
    auto wall=[&](P s,P t){
        if(p.empty())return;
        q.clear();
        P l=p.back();double u=det(t-s,l-s);
        for(P r:p){
            double v=det(t-s,r-s);
            if((u<0&&v>0)||(u>0&&v<0))q.push_back(l+(r-l)*(u/(u-v)));
            if(v>=0)q.push_back(r);
            u=v;l=r;
        }
        p.swap(q);
    };
    wall(o,a);wall(a,b);wall(b,o);
    return transfer::integral(p);
}
inline void controls(){
    // Identical marginal masses but overlapping, disjoint and
    // crossing masks; the latter also checks both first moments.
    Ring half{{0,0},{.5,0},{.5,1},{0,1}};
    auto rect=[&](double x,double y,double w,double h){
        P a{x,y},b{x+w,y},c{x+w,y+h},d{x,y+h};
        return overlap(half,a,b,c)+overlap(half,a,c,d);
    };
    insist(gap(rect(0,0,.5,1),{.5,.125,.25})<1e-12&&
           gap(rect(.5,0,.5,1),{})<1e-12&&
           gap(rect(0,0,1,.5),{.25,.0625,.0625})<1e-12,"joint moment control");
}
inline Mask makeMask(const curved::Track& r,int j,Pixel p,P origin,const rim::PoseCuts& pose,
                     const vector<Ring>& strips,ClipBill& bill){
    Mask m;
    double a=r.area[j];
    m.sphere={a,a*r.centroid[j][0],a*r.centroid[j][1]};
    for(const auto& s:strips)m.wet=m.wet+transfer::integral(s);
    if(!m.partial()){
        if(m.wet.a>.5)m.joint=m.sphere;
    }else{
        ++bill.partial;
        if(a==1)m.joint=m.wet;
        else if(a>0){
            P offset{double(p.first),double(p.second)},o=origin-offset;
            bill.strips+=long(strips.size());
            for(const auto& [u,v]:pose.lines){
                P l=u-offset,h=v-offset;
                ++bill.fanTests;
                insist(det(l-o,h-o)>0,"non-star sphere fan");
                if(max({o.x,l.x,h.x})<0||min({o.x,l.x,h.x})>1||
                   max({o.y,l.y,h.y})<0||min({o.y,l.y,h.y})>1)continue;
                for(const auto& s:strips){
                    ++bill.fanClips;
                    m.joint=m.joint+overlap(s,o,l,h);
                }
            }
        }
    }
    insist(m.wet.a>=-1e-9&&m.wet.a<=1+1e-9&&m.joint.a>=max(0.,m.wet.a+a-1)-1e-9
           &&m.joint.a<=min(m.wet.a,a)+1e-9,"joint measure outside bounds");
    return m;
}
} // namespace transfer
