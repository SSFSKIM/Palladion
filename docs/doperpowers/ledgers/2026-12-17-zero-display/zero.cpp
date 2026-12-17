// Necessary work to omit display-linear history. No shading or renderer.
#include "scan.h"
#include "depth.h"
#include "charge.h"

namespace {
struct Form {
    double x,y,c;
    double at(double u,double v)const{return x*u+y*v+c;}
    Form operator-(Form b)const{return {x-b.x,y-b.y,c-b.c};}
};
double X(P p){return double(p.x)/unit;}
double Y(P p){return double(p.y)/unit;}
Form depth(P a,P b,P c){
    double d=double(edge(a,b,c))/(unit*unit);
    assert(d!=0);
    double tx=((b.iz-a.iz)*(Y(c)-Y(a))-(c.iz-a.iz)*(Y(b)-Y(a)))/d;
    double ty=((c.iz-a.iz)*(X(b)-X(a))-(b.iz-a.iz)*(X(c)-X(a)))/d;
    return {tx,ty,a.iz-tx*X(a)-ty*Y(a)};
}
M4 narrow(M4 a){for(double& u:a.m)u=float(u);return a;}
M4 projection(int w,int h){
    M4 p;
    double t=1/tan(double(float(40*kPi/180))/2),n=.1f,f=100;
    p.at(0,0)=t/(double(w)/h);p.at(1,1)=t;
    p.at(2,2)=n/(f-n);p.at(2,3)=n*f/(f-n);p.at(3,2)=-1;
    return p;
}
Mesh ground(){
    Mesh result;
    auto add=[&](Mesh mesh,bool translucent,array<float,4> base,array<float,3>,float){
        assert(!translucent && base[3]==1);result=move(mesh);
    };
    #include "floor.inc"
    assert(result.positions.size()==33*33*3 && result.indices.size()==2048*3);
    return result;
}
struct Band {
    int lo,hi; // pixel columns, multiples of 8
    int width()const{return max(0,hi-lo);}
    void clip(Form f,int y){
        if(!width())return;
        // Intersect the ENTIRE closed strip with this linear inequality.
        double b=f.at(0,f.y<0?y+8:y);
        if(f.x>0)lo=max(lo,int(ceil(clamp(-b/f.x/8,0.,double(hi/8))))*8);
        if(f.x<0)hi=min(hi,int(floor(clamp(-b/f.x/8,0.,double(hi/8))))*8);
        if(!f.x && b<=0)hi=lo;
        // A boundary equality or final division roundoff cannot admit a tile.
        if(width() && f.x*lo+b<=1e-10)lo+=8;
        if(width() && f.x*hi+b<=1e-10)hi-=8;
        if(width())assert(min(f.x*lo+b,f.x*hi+b)>0);
    }
};
struct Witness {
    vector<P> pts;
    array<Form,4> sides;
    Form nearEnough;
    CardPlane card;
    double maxEdgeError=0,maxZError=0;
    Witness(const Mesh& m,int w,int h,int frame,int step){
        const V3 origin=camera_eye(frame/60.);
        const double t=(frame+.5*step/8)/60.;
        auto pv=projection(w,h)*narrow(look_at(camera_eye(t)-origin,kTarget-origin,{0,0,1}));
        auto relative=translate(V3{0,0,0}-origin);
        auto floorM=narrow(pv*narrow(relative));
        for(int i=0;i<33*33;i++){
            float v[4]{};
            for(int k=0;k<4;k++){
                for(int j=0;j<3;j++)v[k]+=float(floorM.at(k,j))*float(m.positions[3*i+j]);
                v[k]+=float(floorM.at(k,3));
            }
            assert(v[3]>0 && v[2]>0 && v[2]<v[3]); // no near/far crossing here
            P p{llround(unit*w*(.5+.5*v[0]/v[3])),
                llround(unit*h*(.5-.5*v[1]/v[3])),v[2]/v[3]};
            assert(abs(p.x)<(1ll<<29) && abs(p.y)<(1ll<<29));
            pts.push_back(p);
        }
        // Projected winding is negative in y-down. Reject a hole, flip or
        // duplicate triangle: only the exact generated grid is admitted.
        for(size_t i=0;i<m.indices.size();i+=3)
            assert(edge(pts[m.indices[i]],pts[m.indices[i+1]],pts[m.indices[i+2]])<0);
        int off[]={0,32,1088,1056},inc[]={1,33,-1,-33};
        for(int i=0;i<4;i++){
            P a=pts[off[i]],b=pts[off[(i+1)%4]];
            double nx=Y(b)-Y(a),ny=X(a)-X(b),norm=hypot(nx,ny);
            auto& q=sides[i];q={nx/norm,ny/norm,(-nx*X(a)-ny*Y(a))/norm};
            assert(q.at(X(pts[544]),Y(pts[544]))>0);
            for(int j=0;j<=32;j++){
                auto p=pts[off[i]+j*inc[i]];
                maxEdgeError=max(maxEdgeError,abs(q.at(X(p),Y(p))));
            }
            q.c-=.5; // strictly inside despite measured boundary deviations
        }
        assert(maxEdgeError<.5);
        auto floorZ=depth(pts[0],pts[32],pts[1088]);
        for(auto p:pts)maxZError=max(maxZError,abs(floorZ.at(X(p),Y(p))-p.iz));

        // Treat the only display-referred draw as its infinite plane.
        M4 face=M4::identity();face.at(1,1)=face.at(2,2)=0;face.at(2,1)=1;face.at(1,2)=-1;
        auto model=narrow(relative*motion(Motion::BillboardOnSphere,{0,0,.45},t)*face);
        auto clip=pv*model;
        float values[16];for(int j=0;j<16;j++)values[j]=float(clip.m[j]);
        card=card_depth_plane(values,w,h);
        U a=bit_cast<U>(card[10]);
        double tx=0,ty=0,bound=abs(double(card[8]))+abs(double(card[9]));
        for(int j=0;j<4;j++){
            tx+=card[j];ty+=card[4+j];
            bound+=w*abs(double(card[j]))+h*abs(double(card[4+j]));
        }
        bound+=abs(double(card[12]))+abs(double(card[13]));
        assert(bound<1);
        Form cardZ{tx,ty,double(card[8])+card[9]-tx*((a&65535)+.5)-ty*((a>>16)+.5)};
        double delta=abs(tx-card[12])+abs(ty-card[13]);
        nearEnough=floorZ-cardZ;
        nearEnough.c-=maxZError+delta+0x1p-15; // margin for centre + sample float sums
    }
    void cut(Band& b,int y,bool excludeCard)const{
        for(auto f:sides)b.clip(f,y);
        if(excludeCard)b.clip(nearEnough,y);
    }
    // Independent top-left, snapped triangle coverage. Sum the disjoint
    // intervals over each sample ray row. Check both ends for depth.
    I verify(const Mesh& m,int w,int h,const vector<Band>& spans)const{
        vector<array<int,4>> seen(h);
        I checks=0;
        for(size_t i=0;i<m.indices.size();i+=3){
            Tri tri{pts[m.indices[i]],pts[m.indices[i+2]],pts[m.indices[i+1]]};
            auto z=depth(tri[0],tri[1],tri[2]);
            int first=h,last=-1;
            for(auto p:tri){
                first=min(first,int(down(p.y,unit)));
                last=max(last,int(down(p.y,unit)));
            }
            for(int y=max(first,0);y<=min(last,h-1);y++){
                auto band=spans[y/8];if(!band.width())continue;
                for(int k=0;k<4;k++){
                    auto span=scan(tri,y,k,w);
                    int l=max(span.l,band.lo),r=min(span.r,band.hi);
                    if(l>=r)continue;
                    seen[y][k]+=r-l;
                    for(int x:{l,r-1}){
                        float u=dx[k]/256.f,v=dy[k]/256.f;
                        float cz=clamp(card_centre_depth(card,x,y)+card[12]*(u-.5f)+card[13]*(v-.5f),0.f,1.f);
                        double fz=z.at(x+u,y+v);
                        assert(fz>cz && fz>0 && fz<1);++checks;
                    }
                }
            }
        }
        for(int y=0;y<h;y++)for(int n:seen[y])assert(n==spans[y/8].width());
        return checks;
    }
};
I pixels(const vector<Band>& v){
    I n=0;for(auto b:v)n+=8*b.width();return n;
}
void run(int w,int frame){
    int h=w*9/16,n=(h+7)/8;
    auto m=ground();
    vector<Band> floorOnly(n,{0,w}),safe=floorOnly,opening;
    // The progress bar needs the full run; do not infer an overlay hold
    // from static scene geometry. Never grant an incomplete final band.
    if(h%8)floorOnly.back()=safe.back()={0,0};
    int lo=w==320?168:2080,hi=w==320?176:2104;
    I bar=I(hi-lo)*w,all=I(w)*h,checks=0;
    double dev=0,res=0;
    vector<Witness> views;
    for(int s=0;s<8;s++){
        auto& v=views.emplace_back(m,w,h,frame,s);
        for(int y=0;y+8<=h;y+=8){
            v.cut(floorOnly[y/8],y,false);v.cut(safe[y/8],y,true);
        }
        if(!s)opening=safe;
        dev=max(dev,v.maxEdgeError);res=max(res,v.maxZError);
    }
    for(auto& v:views)checks+=v.verify(m,w,h,safe);
    auto single=safe,first=opening;
    for(int y=lo;y<hi;y+=8)single[y/8]=first[y/8]={0,0};
    I reduced=pixels(single);
    I full=64*all,mixed=32*(all+bar),trial=mixed-16*reduced;
    assert(pixels(opening)>=pixels(safe) && pixels(safe)<=pixels(floorOnly));
    assert(reduced<=all-bar);
    cout<<"width "<<w<<" frame "<<frame<<" pixels "<<all<<" floor "<<pixels(floorOnly)
        <<" opening "<<pixels(opening)<<" allPoses "<<pixels(safe)
        <<" trimBar "<<reduced<<" firstTrim "<<pixels(first)<<" rowBlocks "<<n<<" checks "<<checks<<endl;
    cout<<"maxBoundaryPx "<<dev<<" maxZResidual "<<res<<" storedFull "<<full
        <<" mixed "<<mixed<<" zero "<<trial<<" stateIO "<<14*trial
        <<" heldOverlay "<<32*all-16*pixels(safe)<<" blackNoDisplay "<<16*(all-bar)+64*bar
        <<" heldViewMovingBar "<<64*bar<<endl;
    // Isolated; one recycled local Y5; eight distinct local Y5s.
    for(I other:{I(0),16*all,128*all}){
        cout<<"other "<<other;
        for(auto b:{full,mixed,trial})cout<<" charge "<<framepool::chunkSize(other+b);
        cout<<endl;
    }
}
void controls(){
    // Thirteen half-opacity scene layers over a nonblack background:
    // W rounds to one in both cases, O survives in only one.
    float w=0,t=1;
    for(int i=0;i<13;i++){w+=t*.5f;t*=.5f;}
    assert(half_bits(w)==half_bits(1) && half_bits(t*.00390625f)!=0);
    Band v{0,16};v.clip({0,0,0},0);assert(!v.width()); // card wins ties
    Band e{0,16};e.clip({1,0,-3},0);assert(e.width()==8);
    e.clip({-1,0,9},0);assert(!e.width()); // later pose loses the opening tile
    cout<<"roundedW "<<half_bits(w)<<" backgroundO "<<half_bits(t*.00390625f)<<endl;
}
}
int main(){
    check();controls();
    for(int width:{320,3840})for(int frame:{17,51,83})run(width,frame);
    cout<<"OK"<<endl;
}
