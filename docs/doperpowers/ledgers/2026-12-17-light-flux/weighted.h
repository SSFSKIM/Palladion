// Stream moments for a fixed view/BRDF instead of reconstructing a narrow
// lobe from global polynomials. Multiply only by the tuple's transmittance.
struct Angular {
    struct Weight {double diffuse=0,spec=0;};
    vector<Weight> w;
    V p;
    skew::Fit fit;
    long count=0;
    Angular(const Site& s):p(s.p),fit(s) {}
    static V position(double u,double v){return corner+V{u*2*sizeL,v*2*sizeL,-H};}
    Weight edge(V a,V b){
        ++count;
        auto r=fit.edge(fit.displacement(a),fit.displacement(b));
        double m=sq(H)*(r.mass+(fit.B-2.5*fit.c)*r.first+r.warp);
        V x=(a-p)/H+V{0,0,1},y=(b-p)/H+V{0,0,1};
        double l=sqrt(length2(cross(x,y))),d=dot(x,y);
        double L=l<1e-18?1/d:atan2(l,d)/l;
        return {.5*cross(a-p,b-p).z*L,m};
    }
    void add(int bin,V a,V b,V c,V d) {
        if(int(w.size())<=bin)w.resize(bin+1);
        for(auto term:{edge(a,b),edge(b,c),edge(c,d),edge(d,a)}) {
            w[bin].diffuse+=term.diffuse;
            w[bin].spec+=term.spec;
        }
    }
    V evaluate(const Histogram& h,const array<double,layers>& opacity,double exposure)const{
        V out;
        assert(w.size()==h.bins.size());
        for(size_t i=0;i<w.size();i++){
            double t=exposure;
            for(int j=0;j<layers;j++)for(int k=0;k<h.bins[i].key[j];k++)t*=1-opacity[j];
            out=out+(fit.proxy.diff*w[i].diffuse+fit.proxy.spec*w[i].spec)*t;
        }
        return out;
    }
};
