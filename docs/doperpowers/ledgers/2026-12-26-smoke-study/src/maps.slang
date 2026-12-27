// Dense LFM study after Sun et al. 2025. A velocity component lives on the
// low face of its cell, a scalar at its centre; lengths in cells, dt = 1.
struct Grid {
    uint* count;
    float* sums;
    float* dots;
    float2* dye;
    float2* nextDye;
    float4* start;
    float4* impulse;
    float4* back;
    float4* forth;
    float4* tmp;
    float2* tmpDye;
    float2* errDye;
    float3 wind; float clock;
    float4 src, sv, sw, ball;
    float cool, lift, noise, nu;
    float sponge, ground, steps, limit;
};
struct Push {
    Grid* g;
    float* a; float* b; float* c; float* d;
    float4* v; float4* w; float4* m; float4* outV;
    int3 n; int slice;
    int mode, pass, length, spare;
    float dt, gain;
};
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.g)
static const int3 X = int3(1,0,0), Y = int3(0,1,0), Z = int3(0,0,1);
uint idx(int3 p, int3 n) { p = clamp(p, 0, n-1); return p.x + n.x * (p.y + n.y*p.z); }
uint at(int3 p) { return idx(p,P.n); }
bool inside(int3 p) { return all(p >= 0) && all(p < P.n); }
int3 pos(uint3 tid) { return int3(tid) + Z * P.slice; }
#define CELL int3 x = pos(tid); if (!inside(x)) return; uint i = at(x)
#define KERNEL [shader("compute")] [numthreads(8,8,4)]
// Matrix-free A = -div grad. Zero exterior pressure, reflecting floor.
// Only the low faces are stored; at the high edge the tentative flux is
// the wind. Its pressure correction leaves the domain.
float get(float* a, int3 x, int3 n) {
    if (G.ground > 0) x.z = max(x.z,0);
    return (all(x >= 0) && all(x < n)) ? a[idx(x,n)] : 0;
}
float near6(float* a,int3 x) {
    int3 n = P.n;
    return get(a,x-X,n)+get(a,x+X,n)+get(a,x-Y,n)+get(a,x+Y,n)+get(a,x-Z,n)+get(a,x+Z,n);
}
float3 speed(float4* a, int3 x) { return inside(x) ? a[at(x)].xyz : G.wind; }
KERNEL void rhs(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float3 v = P.v[i].xyz;
    float div = (speed(P.v,x+X).x-v.x)+(speed(P.v,x+Y).y-v.y)+(speed(P.v,x+Z).z-v.z);
    P.a[i] = -div - (P.mode ? 6*P.b[i]-near6(P.b,x) : 0);
}

// Unsmoothed aggregation. 8 fine cells -> 1 coarse; the 4 links on a
// coarse face and Sun's factor 2 combine to half the restricted sum.
// One weighted Jacobi step each way. Fuse the down and up strokes by
// expanding the stencil analytically: all internal links cancel going
// down and only 3 of the 6 neighbours differ on prolongation.
static const float D = .135;
KERNEL void down(uint3 tid:SV_DispatchThreadID) {
    int3 x = int3(tid), n=P.n, h=(n+1)/2;
    if (any(x>=h)) return;
    int3 p=x*2;
    float mid=0, outer=0;
    [unroll] for (int k=0;k<4;k++) {
        int u=k&1, v=k>>1;
        int3 q=p+int3(0,u,v);
        mid+=get(P.a,q,n)+get(P.a,q+X,n);
        outer+=get(P.a,q-X,n)+get(P.a,q+2*X,n);
        q=p+int3(u,0,v); outer+=get(P.a,q-Y,n)+get(P.a,q+2*Y,n);
        q=p+int3(u,v,0); outer+=get(P.a,q-Z,n)+get(P.a,q+2*Z,n);
    }
    P.b[idx(x,h)] = .5*((1-3*D)*mid+D*outer);
}
KERNEL void base(uint3 tid:SV_DispatchThreadID) {
    CELL; P.c[i] = P.mode ? P.b[i]+D*(P.a[i]+near6(P.b,x)-6*P.b[i]) : D*P.a[i];
}
// Fixed binary reduction tree (no subgroup width assumptions).
groupshared float scratch[256];
float tree(float val,uint l) {
    scratch[l]=val;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for(uint k=128;k>=1;k>>=1) {
        if (l<k) scratch[l] += scratch[l+k];
        GroupMemoryBarrierWithGroupSync();
    }
    return scratch[0];
}
void partial(float f,uint3 gid,uint l) {
    float sum=tree(f,l);
    if (l==0) G.sums[idx(int3(gid),(P.n+int3(7,7,3))/int3(8,8,4))]=sum;
}
KERNEL void up(uint3 tid:SV_DispatchThreadID,uint3 gid:SV_GroupID,uint l:SV_GroupIndex) {
    int3 x=int3(tid), q=x/2, h=(P.n+1)/2, e=(x&1)*2-1;
    float rz=0;
    if (inside(x)) {
        uint i=at(x); float r=P.a[i];
        float z=D*((2-6*D)*r+D*near6(P.a,x))+(1-3*D)*get(P.b,q,h)
            +D*(get(P.b,q+e.x*X,h)+get(P.b,q+e.y*Y,h)+get(P.b,q+e.z*Z,h));
        P.c[i]=z; rz=r*z;
    }
    if (P.mode) partial(rz,gid,l);
}
KERNEL void matvec(uint3 tid:SV_DispatchThreadID,uint3 gid:SV_GroupID,uint l:SV_GroupIndex) {
    int3 x=int3(tid); float dotp=0;
    if (inside(x)) {
        uint i=at(x); float p=P.a[i], t=6*p-near6(P.a,x);
        P.b[i]=t; dotp=p*t;
    }
    partial(dotp,gid,l);
}
[shader("compute")] [numthreads(256,1,1)]
void reduceDot(uint l:SV_GroupIndex) {
    float f=0;
    for (uint k=0;k<256;k++) {
        uint i=l+256*k;
        if(i>=uint(P.length)) break;
        f+=G.sums[i];
    }
    float s=tree(f,l);
    if (l==0) {
        if (!P.mode) {
            G.dots[1]=P.pass && G.dots[0]>1e-25 ? s/G.dots[0] : 0;
            G.dots[0]=s;
        } else G.dots[2]=s>1e-25 ? G.dots[0]/s : 0;
    }
}
KERNEL void direction(uint3 tid:SV_DispatchThreadID) {
    CELL; P.b[i]=P.a[i]+(P.pass ? G.dots[1]*P.b[i] : 0);
}
KERNEL void axpy(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float a=G.dots[2];
    P.a[i]=(P.mode ? P.a[i] : 0)+a*P.b[i];
    if (!P.spare) P.c[i]-=a*P.d[i];
}
KERNEL void project(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float3 u=P.v[i].xyz-P.a[i]+float3(get(P.a,x-X,P.n),get(P.a,x-Y,P.n),get(P.a,x-Z,P.n));
    if (G.ground && x.z==0) u.z=0;
    if (!(dot(u,u)<1e5)) { uint old; InterlockedAdd(G.count[3],1,old); u=0; }
    float fast=length(u);
    if (fast>G.limit) { uint old; InterlockedAdd(G.count[4],1,old); u*=G.limit/fast; }
    if (P.mode) { uint old; InterlockedMax(G.count[0],uint(1e6*fast),old); }
    P.outV[i]=float4(u,0);
}

// Scene inputs use the same source noise and clock as smoke.py.
uint hash(uint x) { x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu; return x ^ x >> 16; }
float value(int3 c, uint k) { return hash(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u ^ k * 2654435761u) / 2147483648. - 1; }
float smooth3(float3 x, uint k) {
    const int3 c = int3(floor(x)); float3 f = x - floor(x); f = f * f * (3 - 2 * f); float s = 0;
    for (int i = 0; i < 8; i++) { const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1); s += value(c + o, k) * (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y) * (o.z ? f.z : 1 - f.z); }
    return s;
}
float inSource(float3 x) {
    const float3 d = x - G.src.xyz; const float R = G.src.w;
    if (G.sw.z > .5) return abs(d.z) <= G.sw.w ? saturate(R + .5 - length(d.xy)) : 0;
    return saturate(R + .5 - length(d));
}


float3 constrainV(int3 x,float3 v) {
    float held=inSource(float3(x))*G.sv.w;
    if (held>0) {
        float3 p=float3(x)/max(G.src.w,1)*2.5-float3(0,0,G.clock*1.7);
        v=lerp(v,G.sv.xyz+length(G.sv.xyz)*G.noise*float3(smooth3(p,1),smooth3(p,2),smooth3(p,3)),held);
    }
    int3 far=min(x,P.n-1-x);
    if (G.ground>0) far.z=P.n.z-1-x.z;
    float edge=1-saturate(float(min(min(far.x,far.y),far.z))/G.sponge);
    v=lerp(v,G.wind,.35*edge*edge);
    if (G.ground && x.z==0) v.z=0;
    if (G.ball.w>0 && length(float3(x)-G.ball.xyz)<G.ball.w) v=0;
    return v;
}
float2 sourceAt(float3 x) {
    float held=inSource(x)*G.sv.w;
    if(held<=0) return 0;
    return held*G.sw.xy*(1+.35*smooth3(x/max(G.src.w,1)*4-float3(0,0,G.clock*2),7));
}
float2 stuff(int3 x) { return inside(x)?G.dye[at(x)]:0; }
float3 centre(float4* a,int3 x) {
    return .5*(speed(a,x)+float3(speed(a,x+X).x,speed(a,x+Y).y,speed(a,x+Z).z));
}
float3 mixV(float4* a,float3 p) {
    p=clamp(p,0,float3(P.n)-1.001);
    int3 x=int3(p); float3 f=p-float3(x);
    return lerp(lerp(lerp(a[at(x)].xyz,a[at(x+X)].xyz,f.x),lerp(a[at(x+Y)].xyz,a[at(x+X+Y)].xyz,f.x),f.y),
                lerp(lerp(a[at(x+Z)].xyz,a[at(x+X+Z)].xyz,f.x),lerp(a[at(x+Y+Z)].xyz,a[at(x+X+Y+Z)].xyz,f.x),f.y),f.z);
}
float2 mixDye(float2* a,float3 p,out float2 lo,out float2 hi) {
    p=clamp(p,-1,float3(P.n));
    int3 x=int3(floor(p)); float3 f=p-float3(x); float2 val=0; lo=1e8; hi=-1e8;
    [unroll] for(int j=0;j<8;j++) {
        int3 c=int3(j&1,j>>1&1,j>>2);
        float2 d=inside(x+c)?a[at(x+c)]:0;
        lo=min(lo,d); hi=max(hi,d);
        val+=d*(c.x?f.x:1-f.x)*(c.y?f.y:1-f.y)*(c.z?f.z:1-f.z);
    }
    return val;
}
float3 acceleration(float4* a,int3 x) {
    float3 r=float3(0,0,.5*G.lift*(stuff(x).y+stuff(x-Z).y));
    if (G.nu>1.e-5) r+=G.nu*(speed(a,x-X)+speed(a,x+X)+speed(a,x-Y)+speed(a,x+Y)+speed(a,x-Z)+speed(a,x+Z)-6*speed(a,x));
    return r;
}
KERNEL void seed(uint3 tid:SV_DispatchThreadID) {
    CELL;
    G.start[i]=float4(G.wind,0); G.dye[i]=0;
}
KERNEL void kick(uint3 tid:SV_DispatchThreadID) {
    CELL;
    G.impulse[i]=float4(G.start[i].xyz+.5*G.steps*acceleration(G.start,x),0);
}
// Auxiliary velocities are expendable. RK2 on the most recent velocity,
// advect the one an extra step back for i>=2; project each midpoint.
KERNEL void predictor(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float3 p=float3(x);
    float3 d=-P.dt*mixV(P.w,p-.5*P.dt*centre(P.w,x));
    float3 v=mixV(P.v,p+d)+P.dt*acceleration(P.w,x);
    P.outV[i]=float4(constrainV(x,v),0);
}
KERNEL void centres(uint3 tid:SV_DispatchThreadID) {
    CELL; P.outV[i]=float4(centre(P.v,x),0);
}
// March both maps through the stored midpoint fields; never interpolate
// a map from the previous step. Track emission seen *along* the path,
// lest the scalar pass skip a thin source between reinitialisations.
KERNEL void trace(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float4 b=0, f=0;
    if(P.pass) { b=G.back[i]; f=G.forth[i]; }
    float3 xb=float3(x)+b.xyz, xf=float3(x)+f.xyz;
    b.xyz-=mixV(P.v,xb-.5*mixV(P.v,xb));
    f.xyz+=mixV(P.w,xf+.5*mixV(P.w,xf));
    if (G.sv.w>0) {
        b.w=max(b.w,sourceAt(xb).x);
        b.w=max(b.w,sourceAt(.5*(xb+float3(x)+b.xyz)).x);
    }
    G.back[i]=b; G.forth[i]=f;
}
// Trilinear transfer at the three faces, each following its own path.
KERNEL void faces(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float3 y=float3(x)+.5*P.m[i].xyz;
    float3 d=float3(mixV(P.v,y+.5*P.m[at(x-X)].xyz).x,
                    mixV(P.v,y+.5*P.m[at(x-Y)].xyz).y,
                    mixV(P.v,y+.5*P.m[at(x-Z)].xyz).z);
    G.tmp[i]=float4(d,0);
}
float strain(float3 b,float3 a,float3 v,float3 u) {
    float s=.5*dot(b-a,v+u);
    // The last pull may subtract a discrete gradient before projection.
    // It cancels much of the gradient a uniform translation would make.
    if (P.mode==2) s-=.5*(dot(b,v)-dot(a,u));
    return s;
}
// Covector pullback on a MAC grid: the discrete derivative of the map
// across a face times the mean transported vector at its ends. Then
// forward round trip and bounded compensation, and a final pullback.
KERNEL void covector(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float3 w=G.wind, v=centre(G.tmp,x)-w, d=P.m[i].xyz;
    float3 t=G.tmp[i].xyz;
    float3 z=float3(strain(d,P.m[at(x-X)].xyz,v,centre(G.tmp,x-X)-w),
                    strain(d,P.m[at(x-Y)].xyz,v,centre(G.tmp,x-Y)-w),
                    strain(d,P.m[at(x-Z)].xyz,v,centre(G.tmp,x-Z)-w));
    float3 a=t+z;
    if (P.mode==1) {
        float3 u=G.impulse[i].xyz;
        float3 err=.5*P.gain*(u-a);
        a=u+err*min(1.,(.025+.25*length(u-w))/max(1e-8,length(err)));
    }
    if (P.mode==2) {
        float3 full=t+z;
        float3 shortV=P.w[i].xyz;
        float impulse=length(z), diff=length(full-shortV);
        float r=.12+.55*max(length(shortV-w), length(t-w));
        // A fold in the map makes a huge, unphysical impulse. Revert
        // locally to the short transport rather than exciting a spike.
        float keep=min(1.,r/max(max(impulse,diff),1e-8));
        a=lerp(shortV,full,keep);
        a.z+=.25*G.steps*G.lift*(G.nextDye[i].y+G.nextDye[at(x-Z)].y);
        if (G.nu>1.e-5) a+=.5*G.steps*G.nu*(speed(P.w,x-X)+speed(P.w,x+X)+speed(P.w,x-Y)+speed(P.w,x+Y)+speed(P.w,x-Z)+speed(P.w,x+Z)-6*shortV);
        a=constrainV(x,a);
    }
    P.outV[i]=float4(a,0);
}
KERNEL void dyePass(uint3 tid:SV_DispatchThreadID) {
    CELL;
    float2 lo,hi;
    float3 p=float3(x)+(P.mode==1?G.forth[i].xyz:G.back[i].xyz);
    if (!P.mode) G.tmpDye[i]=mixDye(G.dye,p,lo,hi);
    else if (P.mode==1) G.errDye[i]=.5*(G.dye[i]-mixDye(G.tmpDye,p,lo,hi));
    else {
        float2 a=mixDye(G.errDye,p,lo,hi);
        float2 base=mixDye(G.dye,p,lo,hi);
        float2 s=clamp(base+a,lo,hi)*float2(1,G.cool);
        float2 added=max(s,G.back[i].w*G.sw.xy);
        if (G.ball.w>0 && length(float3(x)-G.ball.xyz)<G.ball.w) added=0;
        if(added.x>s.x) {
            uint old;
            InterlockedAdd(G.count[1],uint((added.x-s.x)*32768+.5),old);
        }
        G.nextDye[i]=added;
    }
}
// Optional cell-centred trilinear multigrid. Prolongation and its
// transpose place the weights 1/4,3/4,3/4,1/4 on the underlying fine
// cells; smooth with weighted Jacobi as for injection.
KERNEL void residual(uint3 tid:SV_DispatchThreadID) {
    CELL; P.b[i]=(1-6*D)*P.a[i]+D*near6(P.a,x);
}
KERNEL void restrict3(uint3 tid:SV_DispatchThreadID) {
    int3 x=int3(tid), h=P.n/2; if(any(x>=h)) return;
    float f=0;
    [unroll] for (int z=-1;z<=2;z++) {
        float g=0;
        [unroll] for (int y=-1;y<=2;y++) {
            int3 p=2*x+int3(0,y,z);
            float s=get(P.a,p-X,P.n)+3*(get(P.a,p,P.n)+get(P.a,p+X,P.n))+get(P.a,p+2*X,P.n);
            g+=(y==0||y==1?3:1)*s;
        }
        f+=(z==0||z==1?3:1)*g;
    }
    // At a reflecting ground the ghost at -1 is the zeroth cell;
    // transpose prolongation adds that quarter-weight to the first row.
    P.b[idx(x,h)]=f/128;
}
KERNEL void prolong3(uint3 tid:SV_DispatchThreadID) {
    CELL;
    int3 q=x/2, h=P.n/2, e=(x&1)*2-1;
    float sum=0;
    [unroll] for (int k=0;k<8;k++) {
        int3 o=int3(k&1,k>>1&1,k>>2);
        sum+=get(P.a,q+o*e,h)*((o.x?1:3)*(o.y?1:3)*(o.z?1:3));
    }
    P.b[i]=D*P.c[i]+sum/64;
}
KERNEL void postSmooth(uint3 tid:SV_DispatchThreadID,uint3 gid:SV_GroupID,uint l:SV_GroupIndex) {
    int3 x=int3(tid); float rz=0;
    if(inside(x)) {
        uint i=at(x); float z=(1-6*D)*P.b[i]+D*(P.a[i]+near6(P.b,x));
        P.c[i]=z; rz=P.a[i]*z;
    }
    if(P.mode) partial(rz,gid,l);
}
