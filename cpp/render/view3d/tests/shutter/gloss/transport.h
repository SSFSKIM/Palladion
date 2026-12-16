#pragma once
#include "variants.h"

// Model smooth varyings entering a pixel shader. Divide raw (not normalized)
// normal and eye vector by interpolated clip w: affine in framebuffer x,y.
struct Fields {
    V n,v;
    float x,y;
};
struct PairDir { V n,v; };
struct Quad {
    Fields p,a,b;
    PairDir at(double x,double y,bool solve) const {
        float u=float(x)-p.x,v=float(y)-p.y;
        float ax=a.x-p.x,ay=a.y-p.y,bx=b.x-p.x,by=b.y-p.y;
        if(solve){
            float det=ax*by-ay*bx;
            float i=(u*by-v*bx)/det,j=(v*ax-u*ay)/det;
            u=i;v=j;
        } else {
            u*=ax<0?-1:1;
            v*=by<0?-1:1;
        }
        auto map=[&](V f,V g,V h){
            auto blend=[&](float c,float l,float r){return c+u*(l-c)+v*(r-c);};
            float i=blend(f.x,g.x,h.x),j=blend(f.y,g.y,h.y),k=blend(f.z,g.z,h.z);
            float inv=1/sqrt(i*i+j*j+k*k);
            return V{i*inv,j*inv,k*inv};
        };
        return {map(p.n,a.n,b.n),map(p.v,a.v,b.v)};
    }
};
Fields fields(const Face& f,const Camera& cam,double x,double y){
    auto ray=cam.ray(x,y);
    double i=dot(ray,f.u),j=dot(ray,f.v),k=dot(ray,f.w),sum=i+j+k;
    double z=f.determinant/sum;
    assert(isfinite(z) && z!=0);
    float w=float(z);
    auto quant=[&](V p){return each(p,[&](double a){return double(float(a)/w);});};
    V raw=(f.n0*i+f.n1*j+f.n2*k)*((f.front?1.:-1.)/sum);
    float u=float(z*(2*x/cam.width-1))/w,v=float(z*(1-2*y/cam.height))/w;
    return {quant(raw),quant(ray*(-z)),(u*.5f+.5f)*cam.width,(.5f-v*.5f)*cam.height};
}
void checkTransport(const World& w){
    Camera cam(w,320,17);
    Inputs in;
    int n=0;
    double peakErr=0;
    for(int i=0;i<1200;i++){
        int x=i*139%320,y=i*67%180;
        in.collect(cam,x,y);
        for(auto& g:in.groups){
            auto& f=in.faces[g.face];
            Quad q{fields(f,cam,x+.375,y+.125),fields(f,cam,x+1.125,y+.625),
                   fields(f,cam,x+.625,y+1.875)};
            for(int k=0;k<4;k++) if(g.weight[k]){
                auto r=q.at(x+dx[k],y+dy[k],true);
                peakErr=max({peakErr,peak(r.n-g.n[k]),peak(r.v-in.look[k])});
                n++;
            }
        }
    }
    cout<<"quad test "<<n<<" peak direction component "<<peakErr<<endl;
    assert(n>1000 && peakErr<1e-3);
}

enum Profile { Plain,Assumed,Corrected,Filtered,Cheap,Minimum,Honest,Total };
struct Traffic {
    int groups=0,single=0,full=0,opaque=0,extraD=0,closeD=0;
    double minDet=10;
};
struct Results {
    Film q[Total];
    void record(const Inputs& in,const Camera& cam,int x,int y,bool stress,Traffic& c){
        int ax=(x%2?-1:1),ay=(y%2?-1:1);
        for(auto& g:in.groups){
            auto& f=in.faces[g.face];
            Material m=material(f,stress);
            auto center=fields(f,cam,x+.5,y+.5);
            Quad plain{center,fields(f,cam,x+.5+ax,y+.5),fields(f,cam,x+.5,y+.5+ay)};
            // Choose different legal in-pixel interpolation locations in
            // the three fragments. This is a stress, not a driver model.
            int lane=(x&1)+2*(y&1);
            auto at=[&](int i,int j,int k){return fields(f,cam,i+dx[k],j+dy[k]);};
            Quad varied{at(x,y,lane),at(x+ax,y,lane^1),at(x,y+ay,lane^2)};
            auto& v=varied;
            double det=(v.a.x-v.p.x)*(v.b.y-v.p.y)-(v.b.x-v.p.x)*(v.a.y-v.p.y);
            c.minDet=min(c.minDet,abs(det));
            assert(abs(det)>.1);
            double u=0,t=0,W=0;
            int mask=0,n=0;
            V direct{};
            bool opaqueDiff=false;
            for(int k=0;k<4;k++){
                bool covered=g.weight[k]>0;
                if(covered){
                    direct=direct+shade(m,g.n[k],in.look[k]).total()*g.weight[k];
                    W+=g.weight[k];
                } else if(m.opacity==1){
                    // Opaque fragments may see raw coverage before depth.
                    V normal;
                    double z=f.plane(cam.ray(x+dx[k],y+dy[k]),normal);
                    if(z>=.1 && z<=100){covered=true;opaqueDiff=true;}
                }
                if(covered){mask|=1<<k;n++;u+=dx[k];t+=dy[k];}
            }
            c.groups++;c.single+=n==1;c.full+=n==4;c.opaque+=opaqueDiff;
            u/=n;t/=n;
            auto light=[&](PairDir r){return shade(m,r.n,r.v);};
            auto d=varied.at(x+u,y+t,true);
            auto l=light(d);
            V base=l.total();
            V filtered=base;
            bool glossy=m.rough<.2;
            if(glossy && n>1) {
                // Only average the GGX distribution term; one Fresnel,
                // visibility and environment evaluation per group.
                double D=sq(denom(m,d.n,d.v)),correction=0;
                for(int k=0;k<4;k++) if(mask&(1<<k)){
                    auto a=varied.at(x+dx[k],y+dy[k],true);
                    correction+=D/sq(denom(m,a.n,a.v));
                    c.extraD++;
                }
                filtered=l.other+l.spec*(correction/n);
            }
            auto put=[&](Profile method,V a){q[method].add({a,W},.125);};
            put(Plain,light(plain.at(x+u,y+t,false)).total()*W);
            put(Assumed,light(varied.at(x+u,y+t,false)).total()*W);
            put(Corrected,base*W);
            put(Filtered,filtered*W);
            bool close=glossy && n>1 && denom(m,d.n,d.v)<64*sq(sq(m.rough));
            if(close) c.closeD+=n;
            put(Cheap,(close?filtered:base)*W);
            put(Minimum,light(plain.at(x+.5,y+.5,false)).total()*W);
            put(Honest,direct);
        }
    }
};
void transport(const World& w,int width,int frame,int stride) {
    vector<Camera> cams;
    for(int j=0;j<8;j++) cams.emplace_back(w,width,frame+.5*j/8);
    Inputs in;
    Traffic c[2];
    Errors error[2][Honest];
    assert(stride>0 && width%stride==0 && cams.front().height%stride==0);
    for(int v=0;v<cams.front().height;v+=stride) for(int u=0;u<width;u+=stride){
        uint32_t r=(v*width+u+19u)*0x9e3779b1u;
        r^=r>>16; r*=0x85ebca6bu; r^=r>>13;
        int x=u+int(r%stride),y=v+int(r/stride%stride);
        Results a[2];
        for(auto& cam:cams){
            in.collect(cam,x,y);
            for(int k=0;k<2;k++) a[k].record(in,cam,x,y,k,c[k]);
        }
        for(int k=0;k<2;k++) {
            Film b=a[k].q[Honest];
            for(int j=0;j<Honest;j++){
                auto p=a[k].q[j];
                error[k][j].add(p.code()-b.code(),p.L-b.L,x,y,-1);
            }
        }
    }
    for(int k=0;k<2;k++){
        auto m=c[k];
        cout<<"width="<<width<<" stride="<<stride<<" frame="<<frame<<" stress="<<k
            <<" groups="<<m.groups<<" single="<<m.single<<" full="<<m.full<<" opaque="<<m.opaque
            <<" extraD="<<m.extraD<<" closeD="<<m.closeD<<" minDet="<<m.minDet<<endl;
        int j=0;
        for(auto label:{"plain","assumed","corrected","filtered","close","center"}) error[k][j++].report(label);
    }
    cout<<flush;
}
