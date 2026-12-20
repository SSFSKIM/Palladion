#pragma once
// 0ee3dc48f partition.h, with separating-wall and opaque early outs.
// No change to clipping or depth subdivision on surviving cells.
namespace mixed::oracle {
using P=curved::XY;
using Ring=vector<P>;
struct Line {
    double a=0,b=0,c=0;
    double at(P p)const{return a*p.x+b*p.y+c;}
    Line operator*(double k)const{return {a*k,b*k,c*k};}
    Line operator+(Line v)const{return {a+v.a,b+v.b,c+v.c};}
};
inline Line side(P a,P b){
    return {a.y-b.y,b.x-a.x,a.x*b.y-a.y*b.x};
}
inline double area(const Ring& p){
    double sum=0;
    for(size_t i=2;i<p.size();++i)sum+=det(p[i-1]-p[0],p[i]-p[0]);
    return .5*sum;
}
inline P center(const Ring& p){
    P q{0,0};
    for(auto v:p)q=q+v;
    return q*(1./p.size());
}
struct Triangle {
    array<Line,3> weights;
    Line inverse{};
    array<V,3> normals{};
    int id=0;
    Triangle(P a,P b,P c){
        double s=det(b-a,c-a);
        insist(abs(s)>1e-20,"degenerate projected triangle");
        weights={side(b,c)*(1/s),side(c,a)*(1/s),side(a,b)*(1/s)};
    }
    V normal(P p)const{
        V n{};
        for(int k=0;k<3;++k)n=n+normals[k]*weights[k].at(p);
        return normalize(n);
    }
};
struct Cell {
    Ring shape;
    vector<int> ids;
};
struct Cost {
    long boxes=0,faces=0,triangles=0,tests=0,fragments=0,depthTests=0,reversals=0;
    long apart=0,hidden=0;
    long total=0,maxFaces=0,maxCells=0,maxLayers=0;
    long fan=0,high=0,low=0,slivers=0;
    double removed=0,loss=0;
    void print()const{
        cout<<"orderedOracle boxes="<<boxes<<" faces="<<faces<<" triangles="<<triangles
            <<" tests="<<tests<<" outside="<<apart<<" occluded="<<hidden<<" fragments="<<fragments<<" depthTests="<<depthTests
            <<" orderSplits="<<reversals<<" cells="<<total<<" maxFaces="<<maxFaces
            <<" maxCells="<<maxCells<<" maxLayers="<<maxLayers<<" fans="<<fan
            <<" highShades="<<high<<" lowShades="<<low<<" slivers="<<slivers
            <<" discardedTotal="<<removed<<" maxAreaLoss="<<loss<<'\n';
    }
};

// Bisect an ordered convex ring. Do not manufacture a shared boundary
// twice when only one side has interior.
inline void cut(const Ring& p,Line l,Ring& yes,Ring& no){
    P a=p.back();double u=l.at(a);
    for(P b:p){
        double v=l.at(b);
        if((u<0&&v>0)||(u>0&&v<0)){
            P q=a+(b-a)*(u/(u-v));
            yes.push_back(q);no.push_back(q);
        }
        if(v>=0)yes.push_back(b);
        if(v<=0)no.push_back(b);
        a=b;u=v;
    }
}
constexpr double tiny=1e-13;
// A cell has a constant set of containing triangles. Split only
// actual overlaps: a remote triangle's infinite lines do no work.
inline void overlay(vector<Cell>& cells,int id,const vector<Triangle>& faces,Cost& w){
    const auto& t=faces[id];
    size_t n=cells.size();
    for(size_t k=0;k<n;++k){
        ++w.tests;
        const Ring& ring=cells[k].shape;
        auto outsideAll=[&](Line l){
            return all_of(ring.begin(),ring.end(),[&](P v){return l.at(v)< -1e-10;});
        };
        if(any_of(t.weights.begin(),t.weights.end(),outsideAll)){++w.apart;continue;}
        // Reciprocal depths are affine, even evaluated off triangle.
        // Earlier members cover this entire cell. Draws 1..5 are
        // opaque here; 0 is reserved for synthetic depth controls.
        bool hidden=false;
        for(int i:cells[k].ids){
            const auto& h=faces[i];
            if(h.id>=1&&h.id<=5&&outsideAll(t.inverse+h.inverse*(-1))){
                hidden=true;break;
            }
        }
        if(hidden){++w.hidden;continue;}
        Ring part=ring;
        array<Ring,3> outside;
        for(int i=0;i<3&&part.size()>=3;++i){
            Ring next;
            cut(part,t.weights[i],next,outside[i]);
            part=std::move(next);
        }
        double m=area(part);
        if(m<=tiny){
            if(m>0){++w.slivers;w.removed+=m;}
            continue;
        }
        for(auto& q:outside){
            double a=area(q);
            if(a>tiny){cells.push_back(Cell{std::move(q),cells[k].ids});++w.fragments;}
            else if(a>0){++w.slivers;w.removed+=a;}
        }
        cells[k].shape=std::move(part);
        cells[k].ids.push_back(id);
    }
    insist(cells.size()<65536,"partition budget");
}

// Reciprocal depth is affine. Cut only where the order of two
// overlapping faces actually changes, then sort front to back.
template<class Emit>
void resolve(const vector<Triangle>& faces,Cost& w,Emit emit){
    vector<Cell> cells;
    cells.push_back(Cell{Ring{{0,0},{1,0},{1,1},{0,1}}, {}});
    w.maxFaces=max(w.maxFaces,long(faces.size()));
    for(int i=0;i<int(faces.size());++i)overlay(cells,i,faces,w);
    long count=0;
    double mass=0;
    for(auto& c:cells){
        vector<Ring> parts;
        parts.push_back(std::move(c.shape));
        auto inv=[&](int i){return faces[i].inverse;};
        w.maxLayers=max(w.maxLayers,long(c.ids.size()));
        for(size_t i=1;i<c.ids.size();++i)for(size_t j=0;j<i;++j){
            Line l=inv(c.ids[i])+inv(c.ids[j])*(-1);
            size_t n=parts.size();
            for(size_t k=0;k<n;++k){
                ++w.depthTests;
                double lo=1e100,hi=-1e100;
                for(auto v:parts[k]){lo=min(lo,l.at(v));hi=max(hi,l.at(v));}
                if(lo>=0||hi<=0)continue;
                Ring a,b;
                cut(parts[k],l,a,b);
                double x=area(a),y=area(b),small=min(x,y);
                if(small<=tiny){
                    if(small>0){
                        ++w.slivers;w.removed+=small;
                        parts[k]=x>y?std::move(a):std::move(b);
                    }
                    continue;
                }
                parts[k]=std::move(a);parts.push_back(std::move(b));
                ++w.reversals;
            }
            insist(parts.size()<4096,"depth split budget");
        }
        for(const auto& q:parts){
            P p=center(q);
            sort(c.ids.begin(),c.ids.end(),[&](int i,int j){
                double a=inv(i).at(p),b=inv(j).at(p);
                return a==b?faces[i].id>faces[j].id:a>b;
            });
            double m=area(q);
            mass+=m;
            ++count;
            emit(q,c.ids,m);
        }
    }
    w.total+=count;
    w.maxCells=max(w.maxCells,count);
    w.loss=max(w.loss,abs(mass-1));
    insist(abs(mass-1)<1e-8,"lost projected area");
}
inline array<double,6> fixtures(){
    Cost work;
    array<double,6> m{};
    Triangle a({-1,-1},{4,-1},{-1,4}),b=a;
    a.inverse={-1,0,2};b.inverse={0,0,1.7};
    resolve({a,b},work,[&](const Ring&,const vector<int>& ids,double v){
        insist(ids.size()==2,"depth fixture");
        m.at(ids.front())+=v;
    });
    Triangle l({0,0},{1,0},{0,1}),h({-1,.5},{3,.5},{-1,4.5});
    resolve({l,h},work,[&](const Ring&,const vector<int>& ids,double v){
        int mask=0;
        for(int i:ids)mask|=1<<i;
        m.at(2+mask)+=v;
    });
    return m;
}
} // namespace mixed::oracle