#pragma once
// Private signed-fan candidate. Include after interface.h. Inputs are
// decoded edges and charged visibility pieces only, never field cells.
namespace room::boundary {
namespace integral_detail {
#if defined(__SIZEOF_FLOAT128__)
using Wide=__float128; // basic arithmetic only; no quadmath calls
#else
using Wide=long double;
static_assert(std::numeric_limits<Wide>::digits>=100,"need wide cancellation retry");
#endif
template<class R> inline R mag(R x){return x<0?-x:x;}
template<class R> struct V {
    R x,y;
    V operator+(V p)const{return {x+p.x,y+p.y};}
    V operator-(V p)const{return {x-p.x,y-p.y};}
    V operator*(R k)const{return {x*k,y*k};}
};
template<class R> inline R det(V<R> a,V<R> b){return a.x*b.y-a.y*b.x;}

// Twice the mass and six times the raw first moments. Defer division
// until after cancellation, including when a face is disconnected.
template<class R> struct Sum {
    R m=0,x=0,y=0;
    void triangle(V<R> a,V<R> b,V<R> c,R twice){
        m+=twice;x+=twice*(a.x+b.x+c.x);y+=twice*(a.y+b.y+c.y);
    }
    template<class S> void add(const Sum<S>& f){
        m+=R(f.m);x+=R(f.x);y+=R(f.y);
    }
};

inline bool square(const motion_detail::Ring& q){
    if(q.size()!=4)return false;
    unsigned corners=0;
    for(auto p:q){
        if((p.x!=0&&p.x!=1)||(p.y!=0&&p.y!=1))return false;
        corners|=1u<<(int(p.x)+2*int(p.y));
    }
    return corners==15;
}
} // namespace integral_detail

struct Integrator {
    long sites=0,edges=0,pieces=0,vertices=0,owners=0,squares=0;
    long pairs=0,radial=0,planes=0,tests=0,crossings=0,triangles=0;
    long retried=0,widePairs=0,negative=0,firstRepairs=0;
    size_t scratch=0;
    double peakRepair=0,maxCancellation=0,minPositive=1;

    // Clip the owner by the three inward half-planes of one fan.
    // CCW geometry is independent of sign: after orienting the clip
    // triangle, restore the original sign in its scalar coefficient.
    template<class R>
    integral_detail::Sum<R> integrate(const Edges& input,const Piece& piece,bool full,bool& retry){
        namespace d=integral_detail;
        using V=d::V<R>;
        d::Sum<R> sum;
        std::vector<V> q,next;
        R scale=0;
        for(const auto& edge:input){
            ++pairs;
            V a{edge.a.x,edge.a.y},b{edge.b.x,edge.b.y},o{};
            R area=d::det(a,b),weight=edge.weight;
            if(weight==0)continue;
            if(area==0){
                ++radial;
                // A rounded zero is not proof of radial alignment.
                if(a.x*b.y!=0&&a.x!=b.x)retry=true;
                continue;
            }
            if(area<0){std::swap(a,b);area=-area;weight=-weight;}
            scale+=d::mag(weight);
            if(full){sum.triangle(o,a,b,weight*area);++triangles;continue;}
            q.clear();
            for(auto p:piece.polygon)q.push_back({p.x,p.y});
            auto cut=[&](V start,V end){
                ++planes;
                V v=end-start,prev=q.back();
                R old=d::det(v,prev-start);
                next.clear();
                for(V p:q){
                    ++tests;
                    R now=d::det(v,p-start);
                    if((old<0&&now>0)||(old>0&&now<0)){
                        // Prefer the shorter interpolation from an endpoint.
                        next.push_back(d::mag(old)<d::mag(now)
                            ?prev+(p-prev)*(old/(old-now))
                            :p+(prev-p)*(now/(now-old)));
                        ++crossings;
                    }
                    if(now>=0)next.push_back(p);
                    prev=p;old=now;
                }
                next.swap(q);
                return q.size()>=3;
            };
            if(!cut(o,a)||!cut(a,b)||!cut(b,o))continue;
            for(size_t j=2;j<q.size();++j){
                R twice=d::det(q[j-1]-q[0],q[j]-q[0]);
                // Signed polygon integration, not a sum of absolute
                // subtriangles. Preserve even a negative roundoff term.
                sum.triangle(q[0],q[j-1],q[j],weight*twice);
                ++triangles;
            }
        }
        scratch=std::max(scratch,(q.capacity()+next.capacity())*sizeof(V));
        if(sum.m<=R(1e-6)*scale||sum.x<0||sum.y<0||sum.x>3*sum.m||sum.y>3*sum.m)
            retry=true;
        if(sum.m>0)maxCancellation=std::max(maxCancellation,double(scale/sum.m));
        return sum;
    }

    Mass solve(const Edges& input,const Pieces& visible){
        namespace d=integral_detail;
        using W=d::Wide;
        ++sites;edges+=long(input.size());pieces+=long(visible.size());
        std::map<int,d::Sum<W>> byFace;
        for(const auto& piece:visible){
            check(piece.polygon.size()>=3&&piece.face>=-1,"invalid fan owner");
            vertices+=long(piece.polygon.size());
            bool full=d::square(piece.polygon),retry=false;
            squares+=full;
            auto fast=integrate<long double>(input,piece,full,retry);
            if(retry){
                ++retried;widePairs+=long(input.size());
                byFace[piece.face].add(integrate<W>(input,piece,full,retry));
            }else byFace[piece.face].add(fast);
        }

        Mass out{};
        W correction=0;
        for(auto& [id,v]:byFace){
            // An exact transmitted field is nonnegative and entirely
            // inside [0,1]^2. Account for every impossible signed residue.
            // Do not reject any positive mass, however small.
            W mass=v.m/2;
            if(mass<=0){
                negative+=mass<0;
                correction+=-mass+(d::mag(v.x)+d::mag(v.y))/6;
                continue;
            }
            auto first=[&](W six){
                W x=six/6;
                W y=std::clamp(x,W(0),mass);
                if(x!=y){++firstRepairs;correction+=d::mag(x-y);}
                return double(y);
            };
            auto& entry=out.weighted[id];
            entry.mass=double(mass);entry.first={first(v.x),first(v.y)};
            check(entry.mass>0&&std::isfinite(entry.mass+entry.first.x+entry.first.y),
                  "invalid positive signed owner");
            out.z+=entry.mass;
            minPositive=std::min(minPositive,entry.mass);
            ++owners;
        }
        check(out.z>0&&std::isfinite(out.z),"no positive signed transmission");
        double relative=double(correction/W(out.z));
        peakRepair=std::max(peakRepair,relative);
        check(relative<1e-12,"nonphysical signed transmission residue");
        return out;
    }

    void print()const{
        std::cout<<"fanIntegral sites="<<sites<<" edges="<<edges<<" pieces="<<pieces
                 <<" vertices="<<vertices<<" squares="<<squares<<" pairs="<<pairs
                 <<" radial="<<radial<<" planes="<<planes<<" sideTests="<<tests
                 <<" intersections="<<crossings<<" triangles="<<triangles
                 <<" retriedPieces="<<retried<<" widePairs="<<widePairs
                 <<" owners="<<owners<<" scratchBytes="<<scratch<<" minMass="<<minPositive
                 <<" maxScaleRatio="<<maxCancellation<<" negative="<<negative
                 <<" firstRepairs="<<firstRepairs<<" peakRelativeRepair="<<peakRepair<<'\n';
    }
};
} // namespace room::boundary
