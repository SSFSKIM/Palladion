#pragma once
#include <limits>
// CLIP2: integrate the peaked reciprocal square analytically over the
// *screen* polygon. No angular change of integration measure.
namespace edge {
enum Rank {Flat,Stripe,Surface};
V deriv(V z,V dz){
    V v=normalize(z);
    return (dz-v*dot(v,dz))/sqrt(dot2(z));
}
struct Model{
    P g;
    V c,u,v;
    double a2;
    Light light;
    Model(const Pose& s,P p):g(p){
        V raw=s.raw(g),n=normalize(raw),w=s.view(g),h=normalize(s.lamp+w);
        assert(dot(n,h)>0);
        light=shade(s.mat,n,w,s.lamp);
        a2=sq(max(.002,sq(s.mat.rough)));
        double scale=sqrt(1-a2);
        c=cross(n,h)*scale;
        auto slope=[&](P d){
            // Unnormalised normal is affine. A unit difference extracts
            // its derivative without another lighting evaluation.
            V dn=deriv(raw,s.raw(g+d)-raw);
            V dw=s.kind==Constant?V{}:deriv({-g.x,g.y,focal},{-d.x,d.y,0});
            V dh=deriv(s.lamp+w,dw);
            return (cross(dn,h)+cross(n,dh))*scale;
        };
        u=slope({1,0});v=slope({0,1});
    }
    double q(P d)const{return a2+dot2(c+u*d.x+v*d.y);}
};
struct Statistics{
    long edges=0,flat=0,line=0,failed=0;
};
template<class R> R mass(const Model& m,const Poly& p,double area,Rank rank,Statistics& counts){
    // Single precision control rounds the input coefficients and local
    // polygon displacements. Geometry, centre shade and accumulation
    // outside this routine are unchanged.
    auto fallback=[&](){++counts.failed;return R(area);};
    auto dotR=[](V a,V b){return R(a.x)*R(b.x)+R(a.y)*R(b.y)+R(a.z)*R(b.z);};
    if(rank==Flat){++counts.flat;return R(area);}
    R xx=dotR(m.u,m.u),xy=dotR(m.u,m.v),yy=dotR(m.v,m.v);
    R x=dotR(m.u,m.c),y=dotR(m.v,m.c),z=R(m.a2)+dotR(m.c,m.c);
    R mx,my;
    if(rank==Stripe){
        // Rank-one by construction. A^+ b = b/trace(A) on its range.
        ++counts.line;
        mx=-x/(xx+yy);my=-y/(xx+yy);
    }else{
        R determinant=xx*yy-xy*xy;
        if(!(determinant>R(1e-8)*(xx+yy)*(xx+yy)))return fallback();
        mx=(xy*y-yy*x)/determinant;
        my=(xy*x-xx*y)/determinant;
    }
    auto eval=[&](R dx,R dy){
        return z+dx*(R(2)*x+dx*xx+dy*xy)+dy*(R(2)*y+dx*xy+dy*yy);
    };
    R k=eval(mx,my);
    if(!(k>0))return fallback();
    R acc=0;
    for(size_t i=0;i<p.size();i++){
        P start=p[i]-m.g,end=p[(i+1)%p.size()]-m.g;
        R a=R(start.x),b=R(start.y),h=R(end.x)-a,j=R(end.y)-b;
        if(h==0&&j==0)continue;
        R A=h*(xx*h+xy*j)+j*(xy*h+yy*j);
        R B=h*(x+xx*a+xy*b)+j*(y+xy*a+yy*b);
        R C=eval(a,b),t=A*C-B*B;
        if(!(C>0))return fallback();
        R f;
        if(abs(A)+2*abs(B)<=8*numeric_limits<R>::epsilon()*C){
            // Includes edges parallel to the constant direction of
            // a rank-one field; avoid a rounded negative discriminant.
            f=1/C;
        }else if(t>0){
            R root=sqrt(t);
            f=atan2(root,C+B)/root;
            ++counts.edges;
        }else return fallback();
        acc+=((a-mx)*j-(b-my)*h)*f;
    }
    R result=acc*z*z/(2*k);
    if(!(result>0&&result<=R(area)*(z/R(m.a2))*(z/R(m.a2))*R(1.001)))return fallback();
    return result;
}
struct Reference {
    double proxy=0,exact=0;
    V full{};
};
Reference integrate(const Pose& s,const Poly& p,const Model& m,const vector<Node>& rule){
    Reference r;
    fan(p,[&](P a,P b,P c,double area){
        for(auto u:rule)for(auto v:rule){
            P z=a+(b-a)*u.t+(c-a)*((1-u.t)*v.t);
            double w=area*2*(1-u.t)*u.w*v.w;
            V n=normalize(s.raw(z)),h=normalize(s.lamp+s.view(z));
            assert(dot(n,h)>0);
            double actual=m.a2+(1-m.a2)*dot2(cross(n,h));
            r.proxy+=w*sq(m.q({})/m.q(z-m.g));
            r.exact+=w*sq(m.q({})/actual);
            r.full=r.full+s.at(z)*w;
        }
    });
    return r;
}
enum Output {Centre,Boundary,Single,Proxy,Actual,Short,NoLine,Control,Truth,N};
struct Audit{
    Statistics all,fp,selected;
    Work work;
    long pieces=0,lit=0,chosen=0,partialEdges=0;
    double massChange=0,loss32=0,refine=0;
    Error err[N],analytic,linearize,precision;
    void frame(Kind kind,bool stripe,int f){
        vector<Pose> poses;
        for(int j=0;j<T;j++){
            Pose s(kind,f,j);
            if(stripe){
                s.na=s.nc=normalize({-.235,0,1});s.nb=normalize({.34,0,1});
                s.lamp=eye;s.mat.rough=.15;s.gain=.2;
            }
            poses.push_back(s);
        }
        Rank rank=stripe?Stripe:kind==Constant?Flat:Surface;
        for(int y=-10;y<12;y++)for(int x=-9;x<10;x++){
            V result[N]{};
            bool edge=false;
            for(auto& s:poses){
                Poly p{s.a,s.b,s.c};
                p=clip(p,[&](P z){return z.x-x;},work.clipTests);
                p=clip(p,[&](P z){return x+1-z.x;},work.clipTests);
                p=clip(p,[&](P z){return z.y-y;},work.clipTests);
                p=clip(p,[&](P z){return y+1-z.y;},work.clipTests);
                Region r(p);
                if(r.area<1e-13||r.area>=1-1e-12){
                    V l=r.area<1e-13?wall:s.at({x+.5,y+.5});
                    for(auto& t:result)t=t+l;
                    continue;
                }
                ++pieces;edge=true;
                Poly litPart=clip(p,[&](P z){return dot(s.raw(z),s.lamp);},work.horizonTests);
                Region l(litPart);
                V bg=wall*(1-r.area)+s.env()*(r.area-l.area);
                for(auto& t:result)t=t+bg;
                if(!l.area)continue;
                ++lit;partialEdges+=litPart.size();
                Model m(s,l.centre);
                auto lo=integrate(s,litPart,m,low),hi=integrate(s,litPart,m,high);
                double a=mass<double>(m,litPart,l.area,rank,all);
                double b=mass<float>(m,litPart,l.area,rank,fp);
                bool use=choose(s,litPart,l.centre,work);
                chosen+=use;
                double local=use?mass<double>(m,litPart,l.area,rank,selected):l.area;
                auto approx=[&](double weight){
                    return (m.light.other*l.area+m.light.spec*weight)*s.gain;
                };
                massChange=max(massChange,abs(a-hi.proxy));
                loss32=max(loss32,abs(a-b));
                refine=max(refine,abs(lo.proxy-hi.proxy));
                for(auto [i,w]:{pair{Centre,l.area},pair{Boundary,a},pair{Single,b},
                    pair{Proxy,hi.proxy},pair{Actual,hi.exact},pair{Short,local},pair{NoLine,stripe?l.area:a}})
                    result[i]=result[i]+approx(w);
                result[Control]=result[Control]+lo.full;
                result[Truth]=result[Truth]+hi.full;
            }
            if(!edge)continue;
            V truth=display(result[Truth]);
            for(int i=0;i<N;i++)err[i].add(f,x,y,display(result[i]),truth);
            analytic.add(f,x,y,display(result[Boundary]),display(result[Proxy]));
            linearize.add(f,x,y,display(result[Boundary]),display(result[Actual]));
            precision.add(f,x,y,display(result[Boundary]),display(result[Single]));
        }
    }
    void run(Kind kind,bool stripe=false){
        for(int f=first;f<=last;f++)frame(kind,stripe,f);
        cout<<"case "<<(stripe?"stripe":names[kind])<<" partial "<<pieces<<" lit "<<lit
            <<" edges "<<partialEdges<<" atan "<<all.edges<<" flat "<<all.flat<<" line "<<all.line
            <<" declines "<<all.failed<<" fp32declines "<<fp.failed<<" gated "<<chosen
            <<" gateAtan "<<selected.edges<<" gateDeclines "<<selected.failed<<endl;
        cout<<"massVsProxy "<<massChange<<" massRefine "<<refine<<" massFloat "<<loss32<<endl;
        err[Centre].print("litCentroid");err[Boundary].print("boundary");
        err[Short].print("gated");err[Single].print("floatKernel");
        if(stripe)err[NoLine].print("declineRankOne");
        err[Actual].print("exactDenominator");
        err[Control].print("fullRefine");
        analytic.print("edgeVsProxy");linearize.print("proxyVsExactDenominator");
        precision.print("floatVsDouble");
        assert(pieces==2082&&err[Truth].n==335&&analytic.top<1e-4&&err[Control].top<1e-4);
    }
};
}
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="boundary")return 2;
    cout<<setprecision(9);
    for(Kind k:{Constant,ViewOnly,Broad,Gloss,Horizon})edge::Audit{}.run(k);
    edge::Audit{}.run(Constant,true);
}
