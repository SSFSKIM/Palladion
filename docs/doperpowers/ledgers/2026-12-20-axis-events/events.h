#pragma once
// Analytic contact on the uncut halo only. Unlike a ribbon flux,
// a contact has no sign cancellation and requires no spatial subdivision.
namespace events {
using Real=long double;
constexpr Real pi_=std::numbers::pi_v<Real>;
struct Poly {
    Real c,b,a; // c + b q + a q^2
    Real at(Real q)const{return (a*q+b)*q+c;}
    Poly operator+(Poly r)const{return {c+r.c,b+r.b,a+r.a};}
    Poly operator-(Poly r)const{return {c-r.c,b-r.b,a-r.a};}
    Poly operator*(Real k)const{return {c*k,b*k,a*k};}
    void roots(Real limit,vector<Real>& knots)const{
        auto add=[&](Real q){if(q>0&&q<limit)knots.push_back(q);};
        if(a==0){
            if(b!=0)add(-c/b);
            return;
        }
        Real d=b*b-4*a*c;
        if(d<0)return;
        Real t=-.5L*(b+copysign(sqrt(d),b));
        if(t==0){add(-b/(2*a));return;}
        add(t/a);add(c/t);
    }
};
struct H {
    Poly x,y,w;
    // Homogeneous raster point, q=tan((theta-theta_open)/2).
    // A constant K plus C cos(delta)+S sin(delta) has numerator
    // K+C + 2S q + (K-C)q² with positive denominator 1+q².
    static H make(int i,int width,int f){
        Real theta=(35+1.5L*f)*pi_/180;
        Real x=(i&1)?float(.02):-float(.02),y=(i&2)?3:0,v=3.2L-((i&4)?float(.04):0);
        Real r=x*cos(theta)+y*sin(theta),t=y*cos(theta)-x*sin(theta);
        Real focal=(width*9.L/32)/tan(.5L*float(40*pi_/180));
        Poly radial{r,2*t,-r},transverse{t,-2*r,-t};
        auto constant=[](Real k){return Poly{k,0,k};};
        Poly w=constant(56.25L+2*v)-radial*7.5L;
        Poly offset=constant(7.5L*v-15)+radial*2;
        return {w*(width*.5L)+transverse*(focal*sqrt(60.25L)),
                w*(width*9.L/32)+offset*focal,w};
    }
};
// The incidence determinant has factor 1+q²: after subtracting
// corner*w, its only second-harmonic candidates are multiples of
// R_i T_j - R_j T_i, invariant under rotation. Divide it out by
// retaining the constant, linear and leading coefficients.
inline Poly line(Poly x,Poly y,Poly u,Poly v){
    return {x.c*v.c-y.c*u.c,x.c*v.b+x.b*v.c-y.c*u.b-y.b*u.c,x.a*v.a-y.a*u.a};
}
struct Search {
    Real last=tan(pi_/480),j7=tan(pi_/480*14/15);
    array<H,8> h;
    vector<Real> knots;
    long edges=0,roots=0,intervals=0;
    Search(int width,int f){
        knots.reserve(27);
        for(int i=0;i<8;++i)h[i]=H::make(i,width,f);
    }
    // Strict intersection of the finite segment with the open square
    // on a positive time interval. Its separating axes are x, y and
    // the segment normal. A root on its own contributes no dwell.
    int contact(Pixel p){
        int mask=0;
        // Top perimeter; base and vertical edges except the side/end
        // seam. That seam separates two identical dark terms.
        constexpr int pairs[][2]={{4,5},{5,7},{7,6},{6,4},{0,4},{2,0},{7,3},{3,2}};
        for(auto [i,j]:pairs){
            ++edges;
            const H& a=h[i];const H& b=h[j];
            auto [x,y]=p;
            array<Poly,12> s{};
            for(int k=0;k<2;++k){
                s[2*k]=a.x-a.w*(x+k);s[2*k+1]=b.x-b.w*(x+k);
                s[4+2*k]=a.y-a.w*(y+k);s[5+2*k]=b.y-b.w*(y+k);
            }
            for(int k=0;k<4;++k){
                int l=2*(k&1),r=4+2*(k>>1);
                s[8+k]=line(s[l],s[r],s[l+1],s[r+1]);
            }
            knots.clear();
            for(auto v:s)v.roots(last,knots);
            roots+=long(knots.size());
            knots.insert(knots.end(),{0,j7,last});
            sort(knots.begin(),knots.end());
            for(size_t k=1;k<knots.size();++k){
                Real q=midpoint(knots[k-1],knots[k]);
                if(!(q>knots[k-1]&&q<knots[k]))continue;
                ++intervals;
                auto value=[&](int n){return s[n].at(q);};
                if(max(value(0),value(1))<=0||min(value(2),value(3))>=0||
                   max(value(4),value(5))<=0||min(value(6),value(7))>=0)continue;
                Real lo=value(8),hi=lo;
                for(int n=9;n<12;++n){lo=min(lo,value(n));hi=max(hi,value(n));}
                if(lo<0&&hi>0)mask|=q<j7?1:2;
            }
        }
        return mask;
    }
};

// No sampled boundary on these pixels: one point determines the
// entire square at that instant. This is geometry, not a light query.
inline axis::Areas uncut(const axis::detail::Faces& faces,Pixel p){
    using axis::detail::inside;
    axis::detail::Point c{p.first+.5,p.second+.5};
    return axis::detail::regions(inside(faces[0],c),inside(faces[1],c),inside(faces[2],c));
}
} // namespace events
