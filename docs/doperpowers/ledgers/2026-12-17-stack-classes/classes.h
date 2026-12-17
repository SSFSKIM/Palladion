#pragma once
#include <bit>
#include <cstdint>
#include <tuple>
#include "view.inc"
#include "half.inc"
using U=uint32_t;
using Key=uint64_t;
using I=int64_t;
using H=uint16_t;
using RGBA=array<H,4>;
using Lane=array<H,7>;
using Quad=array<Lane,4>;
using Triple=array<double,3>;
constexpr double halfBox=0.45;
double at(V a,int i){return i==0?a.x:i==1?a.y:a.z;}
double smooth(double t){
    auto sig=[](double v){return 1/(1+exp(-v));};
    double e=sig(-5);
    return (sig(10*clamp(t,0.,1.)-5)-e)/(1-2*e);
}
struct Shot {
    int width,height;
    double scale,move,theta;
    V back,right,up;
    Shot(int w,int f):width(w),height(w*9/16),scale(height/12.),
        move(4.25-1.75*smooth((f-90)/30.)),theta(.55+.7*smooth((f-120)/30.)){
        double p=58*rad;
        back={sin(p)*sin(theta),-sin(p)*cos(theta),cos(p)};
        right={cos(theta),sin(theta),0};up=cross(back,right);
        assert(back.x>0 && back.y<0 && back.z>0);
    }
    V offset(double x,double y)const{return (right*(x-width*.5)+up*(height*.5-y))/scale;}
};
struct Cube {
    int rank,id,material;
    V c;
};
vector<Cube> boxes(const Shot& s){
    vector<Cube> out(216);
    int shells=0;
    for(int x=0;x<6;x++)for(int y=0;y<6;y++)for(int z=0;z<6;z++){
        int rank=36*(5-x)+6*y+5-z;
        bool shell=x==5||!y||z==5;
        shells+=shell;
        out[rank]={rank,1+36*x+6*y+z,rank==0?2:int(shell),{rank?x-2.5:s.move,y-2.5,z-2.5}};
    }
    assert(shells==91);return out;
}
struct Sun {
    V dir;
    double power;
    Sun(int frame,bool edit){
        double t=smooth((frame-60)/30.);
        double angle=acos(sqrt(.84*.75));
        double u=sin((1-t)*angle)/sin(angle),v=sin(t*angle)/sin(angle);
        double x=.4*u,y=.5*v,w=sqrt(.84)*u+sqrt(.75)*v;
        dir=unit({2*y*w,-2*x*w,1-2*(x*x+y*y)});
        power=1+(edit?6.25:3)*smooth((frame-30)/30.);
    }
};
// Same formula across the freshly shaded faces and classes. Orthographic
// eye direction is constant; assume exact axis normals throughout a face.
RGBA shade(int mat,int axis,V eye,Sun sun){
    constexpr V normals[]={{1,0,0},{0,-1,0},{0,0,1}};
    V n=normals[axis],base=mat?V{1,.38,.045}:V{.04,.35,.85};
    double alpha=mat==2?.84:mat?.27:.53;
    V env={.7,.84,1};
    double nv=max(1e-4,dot(n,eye)),nl=dot(n,sun.dir);
    V h=unit(eye+sun.dir);
    double nh=clamp(dot(n,h),0.,1.),vh=clamp(dot(eye,h),0.,1.);
    double a2=.44*.44*.44*.44,d=1+(a2-1)*nh*nh;
    double D=a2/(numbers::pi*d*d),F=.04+.96*pow(1-vh,5);
    double vis=.5/max(1e-7,nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
    RGBA v{};
    for(int i=0;i<3;i++){
        double c=at(base,i);
        double rgb=.25*at(env,i)*(.96*c+.04);
        if(nl>0)rgb+=((1-F)*c/numbers::pi+F*D*vis)*sun.power*nl;
        v[i]=half_bits(float(alpha*rgb/1.2));
    }
    v[3]=half_bits(float(alpha));return v;
}
float unpack(H x){return x<1024?x*0x1p-24f:bit_cast<float>((U(x)<<13)+(112u<<23));}
struct State {
    float t=1;
    float c[4]{};
    void add(const RGBA& v){
        for(int k=0;k<4;k++)c[k]+=t*unpack(v[k]);
        t*=1-unpack(v[3]);
    }
    Lane end()const{
        static const auto bg=each({.018,.028,.055},[](double x){
            return double(unpack(half_bits(float(x<=.04045?x/12.92:pow((x+.055)/1.055,2.4)))));
        });
        return {half_bits(t*bg.x),half_bits(t*bg.y),half_bits(t*bg.z),half_bits(c[0]),
                half_bits(c[1]),half_bits(c[2]),half_bits(c[3])};
    }
};
U display(const Quad& q){
    static const View agx;
    float a[7]{};
    for(auto& sample:q)for(int k=0;k<7;k++)a[k]+=.25f*unpack(sample[k]);
    V b{a[0],a[1],a[2]};
    if(a[6]>0)b=b+agx(V{a[3],a[4],a[5]}/a[6])*a[6];
    U out=0;
    for(int i=0;i<3;i++){
        double x=clamp(at(b,i),0.,1.);
        out|=U(lround(255*(x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055)))<<(8*i);
    }
    return out;
}
// A collision requires exact equality. Zero key is a real value.
struct Dict {
    vector<U> slots;
    vector<Key> keys;
    I probes=0;
    explicit Dict(U n=131072):slots(n,0){}
    U insert(Key key){
        Key z=key*0x9e3779b97f4a7c15ULL;
        z=(z^(z>>30))*0xbf58476d1ce4e5b9ULL;
        z=(z^(z>>27))*0x94d049bb133111ebULL;
        U i=U(z^(z>>32))%slots.size();
        for(U j=0;j<min(U(slots.size()),128u);j++){
            auto& v=slots[(i+j)%slots.size()];++probes;
            if(!v){
                if(keys.size()==65535)break;
                keys.push_back(key);v=keys.size();return v-1;
            }
            if(keys[v-1]==key)return v-1;
        }
        throw length_error("class capacity");
    }
};
struct Ticket {H x,laneSet,draw,pad;};
struct Book {
    Dict lane,pixel;
    vector<Ticket> runs;
    vector<U> ends{0};
    I folds=0;
    I bytes()const{return 8LL*(lane.keys.size()+pixel.keys.size()+runs.size())+4LL*ends.size();}
    void emit(int x,const array<Key,4>& key,int draw){
        Key k=0;
        for(int i=0;i<4;i++)k|=Key(lane.insert(key[i]))<<(16*i);
        auto id=pixel.insert(k);
        if(runs.size()>ends.back() && runs.back().laneSet==id && runs.back().draw==draw)
            runs.back().x=H(x);
        else runs.push_back({H(x),H(id),H(draw),0});
    }
    void finish(){for(auto k:lane.keys)for(;k;k>>=4)++folds;}
};
struct Painted {
    vector<Quad> samples;
    vector<U> codes;
    array<RGBA,10> colors{};
    Painted(const Book& book,const Shot& view,Sun sun){
        for(int i=1;i<=9;i++)colors[i]=shade((i-1)/3,(i-1)%3,view.back,sun);
        vector<Lane> values;
        for(Key k:book.lane.keys){
            State a;
            for(;k;k>>=4)a.add(colors[k&15]);
            values.push_back(a.end());
        }
        for(Key k:book.pixel.keys){
            Quad q{};
            for(int s=0;s<4;s++){q[s]=values.at(k&65535);k>>=16;}
            samples.push_back(q);codes.push_back(display(q));
        }
    }
};
