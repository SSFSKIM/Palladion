// A field probe is independent of every other one. The inputs are four-word rows:
// the normal (zero on figures), the drawing axes, the open-room terms, then the sheets.
// The same functions run in the CPU's lazy field and in the places pass on the card.
#pragma once
#ifdef __cplusplus
using uint = uint32_t;
struct float3 {
  float x,y,z;
  float3 operator+(float3 b) const { return {x+b.x,y+b.y,z+b.z}; }
  float3 operator-(float3 b) const { return {x-b.x,y-b.y,z-b.z}; }
  float3 operator*(float3 b) const { return {x*b.x,y*b.y,z*b.z}; }
  float3 operator*(float b) const { return {x*b,y*b,z*b}; }
};
using float4 = WideRow;
using std::max;
using std::min;
using std::abs;
using std::floor;
#define WG_READ const float4*
#define WG_INV(x) reads::inverse(x)
#define WG_ROOT(x) reads::inverse_root(x)
#else
#define WG_READ float4*
float wgInverse(float v) {
  float y = asfloat(0x7ef311c7u - asuint(v));
  [ForceUnroll] for (int i=0;i<3;++i) y = y*(2.f-v*y);
  return y;
}
float wgRoot(float v) {
  float y = asfloat(0x5f3759dfu - (asuint(v)>>1u));
  [ForceUnroll] for (int i=0;i<3;++i) y = y*(1.5f-(.5f*v*y)*y);
  return y;
}
#define WG_INV(x) wgInverse(x)
#define WG_ROOT(x) wgRoot(x)
#endif

float3 wgXYZ(float4 v) { return float3(v.x,v.y,v.z); }
float wgDot(float3 a,float3 b) { return (a.x*b.x+a.y*b.y)+a.z*b.z; }
float wgRow(float4 a,float3 b) { return wgDot(wgXYZ(a),b)+a.w; }
float3 wgUnit(float3 a) { return a*WG_ROOT(wgDot(a,a)+1.e-25f); }
float wgSmooth(float x) { float a=min(1.f,x); return (a*a)*(3.f-2.f*a); }

// Integral along an edge of the spherical polygon. Rational approximation of
// acos(x)/(2 pi sqrt(1-x*x)) on the positive half, reflected for obtuse edges.
float3 wgEdge(float3 a,float3 b) {
  float q=wgDot(a,b), x=abs(q);
  float3 v=float3(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);
  float f=(.8543985f+(.4965155f+.0145206f*x)*x)*WG_INV(3.417594f+(4.1616724f+x)*x);
  return v*(q>=0.f ? f : .5f*WG_ROOT(wgDot(v,v)+1.e-25f)-f);
}

float3 wgThrough(WG_READ room, uint sheet, float3 p, float3 v, float side) {
  float3 one=float3(1.f,1.f,1.f);
  float along=wgDot(wgXYZ(room[sheet]),v);
  if (!(side*(side+along)<0.f && abs(side)>1.e-5f && abs(side+along)>1.e-5f)) return one;
  float3 hit=p+v*(abs(side)*WG_INV(abs(along)));
  float z=wgRow(room[sheet+3],hit);
  if (!(z>1.e-8f)) return one;
  float per=WG_INV(z);
  float x=wgRow(room[sheet+1],hit)*per, y=wgRow(room[sheet+2],hit)*per;
  float4 grid=room[sheet+4];
  if (!(x>0.f && y>0.f && x<grid.x-1.f && y<grid.y-1.f)) return one;
  const uint i=uint(x), j=uint(y), w=uint(grid.x), at=uint(grid.z)+j*w+i;
  float3 a=wgXYZ(room[at]), b=wgXYZ(room[at+1]), c=wgXYZ(room[at+w]), d=wgXYZ(room[at+w+1]);
  float3 low=a+(b-a)*(x-float(i)), high=c+(d-c)*(x-float(i));
  float spread=grid.w>0.f ? wgSmooth(abs(side)*grid.w) : 1.f;
  return one-(low+(high-low)*(y-float(j)))*spread;
}

// Of a surface cell: centre and area, premultiplied light and inverse width,
// four corners. The sign of the vector area faces from the receiver to the cell.
float3 wgIntegral(WG_READ room, uint c, float3 p, float3 v, float side, float area) {
  const float r2=wgDot(v,v);
  if (r2>=12.f*area) return v*((side*area)*WG_INV((3.14159265f*r2)*r2));
  float3 a=wgUnit(wgXYZ(room[c+2])-p), b=wgUnit(wgXYZ(room[c+3])-p);
  float3 d=wgUnit(wgXYZ(room[c+4])-p), e=wgUnit(wgXYZ(room[c+5])-p);
  const float3 sum=(wgEdge(a,b)+wgEdge(b,d))+(wgEdge(d,e)+wgEdge(e,a));
  return wgDot(sum,v)<0.f ? sum*(-1.f) : sum;
}

// The missing sky is the sky seen along the ray from the receiver, not
// along the ray from the origin to the blocker.
float3 wgSky(WG_READ room, float3 dir) {
  float3 light=float3(0.f,0.f,0.f);
  uint at=uint(room[0].y)+1;
  // All row offsets are exact float integers. Even a bad count cannot
  // overflow the cursor or walk it back to a row already visited.
  const uint end=min(uint(room[0].z),1u<<24);
  while (at<end) {
    const uint stop=at+1u+2u*min(uint(room[at].x),(end-at-1u)/2u);
    ++at;
    float weight=0.f;
    float3 sum=float3(0.f,0.f,0.f);
    for (;at<stop;at+=2) {
      float d=max(1.e-6f,1.f-wgDot(dir,wgXYZ(room[at])));
      float w=WG_INV(d*d);
      weight+=w;
      sum=sum+wgXYZ(room[at+1])*w;
    }
    light=light+sum*WG_INV(weight);
  }
  return light;
}

// The wall's first row can cover nearly half of a floor point's sky.
// Its centre alternates between zenith and horizon as we pass each joint.
// Divide the *angle*, not the wall, and integrate the sky removed by that
// cell in proportion to its projected area. For small angles use the mean ray.
float3 wgArc(float3 a,float3 b,uint k) {
  if (k==0) return a;
  if (k==4) return b;
  float3 middle=wgUnit(a+b);
  return k==2 ? middle : wgUnit((k==1 ? a : b)+middle);
}
float3 wgCoveredSky(WG_READ room,uint c,float3 p,float3 n,float3 v) {
  float3 a=wgUnit(wgXYZ(room[c+2])-p), b=wgUnit(wgXYZ(room[c+3])-p);
  float3 d=wgUnit(wgXYZ(room[c+4])-p), e=wgUnit(wgXYZ(room[c+5])-p);
  float3 sum=float3(0.f,0.f,0.f);
  float weight=0.f;
  float3 top=a, bottom=e;
#ifndef __cplusplus
  [loop]
#endif
  for (uint x=1;x<=4;++x) {
    float3 right=wgArc(a,b,x), end=wgArc(e,d,x);
    float3 left=top, next=right;
#ifndef __cplusplus
    [loop]
#endif
    for (uint y=1;y<=4;++y) {
      float3 low=wgArc(top,bottom,y), last=wgArc(right,end,y);
      float3 ray=(wgEdge(left,next)+wgEdge(next,last))+(wgEdge(last,low)+wgEdge(low,left));
      if (wgDot(ray,v)<0.f) ray=ray*(-1.f);
      float w=max(0.f,wgDot(ray,n));
      sum=sum+wgSky(room,wgUnit(ray))*w;
      weight+=w;
      left=low;
      next=last;
    }
    top=right;
    bottom=end;
  }
  return sum*WG_INV(max(weight,1.e-8f));
}

// Leave weak light alone. Above half the remaining range use a shoulder
// with matching value and slope that approaches the drawing from below.
float wgShoulder(float e,float colour,float albedo,float shade,float gain) {
  if (!(e>0.f)) return 1.f;
  float room=max(0.f,colour*WG_INV(e)-shade);
  float lit=(e*gain)*albedo;
  if (lit<=.5f*room) return 1.f;
  float t=room*WG_INV(lit);
  return t*(1.f-.25f*t);
}

#ifdef __cplusplus
void wgSample(WG_READ room, WG_READ field, float4* output, uint site, uint terms, bool simple, uint stripe) {
#else
void wgSample(WG_READ room, WG_READ field, out float4 output[10], uint site, uint terms, bool simple, uint stripe) {
#endif
  const float3 p=wgXYZ(field[13+site]), n=wgXYZ(field[0]);
  float3 sums[10], picture[10];
  float3 zero=float3(0.f,0.f,0.f), energy=zero, colour=zero;
#ifndef __cplusplus
  [ForceUnroll]
#endif
  for (uint k=0;k<10;++k) {sums[k]=stripe==0u ? wgXYZ(field[3+k]) : zero; picture[k]=zero;}
  const uint end=1u+6u*min(uint(room[0].x),(1u<<24)/6u), omit=uint(field[1].w);
  for (uint s=1;s<end;s+=6) {
    const float side=wgRow(room[s],p);
    float4 run=room[s+5];
    // How many rows a probe visits and at how many cells it looks at 16 angles: what the dispatch was sized by, and no more.
    const float4 rest=room[uint(run.w)];
    uint left=uint(rest.x), looks=uint(rest.z);
    if (field[omit+(s-1u)/6u].x!=0.f || (abs(side)<1.e-5f && run.z!=2.f) || (side<0.f && run.z==0.f)) continue;
    if (simple && terms==1u) { float4 piece=room[uint(run.w)+1u+stripe]; run.x=piece.x; run.y=piece.y; left=uint(piece.z); }
    uint cursor=uint(run.x);
    // Six rows consumed per iteration, even when a skip is refused.
    const uint finish=min(uint(run.y),1u<<24);
    while (cursor<finish && left>0u) {
      uint c=cursor;
      --left;
      cursor+=6;
      float4 cell=room[c];
      float3 delta=wgXYZ(cell)-p;
      if (room[c+2].w>0.f) {
        if (wgDot(delta,delta)<room[c+3].w) continue;
        cursor=max(cursor,uint(room[c+2].w));
      }
      if (terms==1 && wgDot(n,delta)<=0.f) continue;
      float3 v;
      if (!simple && run.z==2.f) {
        const float inv=WG_ROOT(max(wgDot(delta,delta),rest.y));
        v=delta*((cell.w*.31830988618f)*((inv*inv)*inv));
      } else {
        v=wgIntegral(room,c,p,delta,abs(side),cell.w);
        if (run.z==1.f) v=v*wgSmooth(abs(side)*room[s+4].w);
      }
      float4 lit=room[c+1];
      float3 value=wgXYZ(lit);
      if (!simple && (room[0].z>room[0].y+1.f || (run.z==2.f && room[0].w>0.f))) {
        float3 sky;
        if (run.z!=2.f && looks>0u && !(wgDot(n,v)<.012f)) {
          --looks;
          sky=wgCoveredSky(room,c,p,n,v);
        } else {
          sky=wgSky(room,wgUnit(run.z==2.f ? delta : v));
        }
        if (!simple && run.z==2.f) {
          float loss=wgSmooth(abs(side)*room[s+4].w)*abs(side)*WG_ROOT(max(wgDot(delta,delta),rest.y));
          sky=(sky+wgXYZ(room[uint(room[0].y)]))*loss;
        }
        value=value-sky*float3(lit.w,run.z==2.f ? lit.w : room[c+4].w,room[c+5].w);
      }
      float3 direct=!simple && run.z==2.f ? wgXYZ(lit) : zero;
      for (uint o=1;o<end;o+=6) {
        if (o!=s && field[omit+(o-1u)/6u].x==0.f) {
          float3 pass=wgThrough(room,o,p,delta,wgRow(room[o],p));
          value=value*pass;
          direct=direct*pass;
        }
      }
      if (!simple && run.z==2.f) {
        float w=terms==1 ? max(0.f,wgDot(n,v)) : wgDot(v,v)*WG_ROOT(wgDot(v,v)+1.e-25f);
        float3 received=direct*w;
        energy=energy+received;
        colour=colour+received*(wgXYZ(lit)*room[c+4].w);
      }
      if (terms==1) {
        sums[0]=sums[0]+value*max(0.f,wgDot(n,v));
      } else {
        v=float3(wgDot(v,wgXYZ(field[1])),wgDot(v,wgXYZ(field[2])),v.z);
        float l2=wgDot(v,v), inv=WG_ROOT(l2+1.e-25f);
        value=value*(l2*inv);
        v=v*inv;
        sums[0]=sums[0]+value*(3.f/32.f);
        float3 l=value*.5f, q=value*(15.f/32.f);
        sums[1]=sums[1]+l*v.x;
        sums[2]=sums[2]+l*v.y;
        sums[3]=sums[3]+l*v.z;
        sums[4]=sums[4]+q*(v.x*v.x);
        sums[5]=sums[5]+q*(v.y*v.y);
        sums[6]=sums[6]+q*(v.z*v.z);
        sums[7]=sums[7]+q*((2.f*v.x)*v.y);
        sums[8]=sums[8]+q*((2.f*v.y)*v.z);
        sums[9]=sums[9]+q*((2.f*v.x)*v.z);
        if (!simple && run.z==2.f) {
          direct=direct*(l2*inv);
          picture[0]=picture[0]+direct*(3.f/32.f);
          l=direct*.5f;
          q=direct*(15.f/32.f);
          picture[1]=picture[1]+l*v.x;
          picture[2]=picture[2]+l*v.y;
          picture[3]=picture[3]+l*v.z;
          picture[4]=picture[4]+q*(v.x*v.x);
          picture[5]=picture[5]+q*(v.y*v.y);
          picture[6]=picture[6]+q*(v.z*v.z);
          picture[7]=picture[7]+q*((2.f*v.x)*v.y);
          picture[8]=picture[8]+q*((2.f*v.y)*v.z);
          picture[9]=picture[9]+q*((2.f*v.x)*v.z);
        }
      }
    }
  }
  if (!simple && field[9].w!=0.f) {
    // For a unit normal the quadratic response to one ray is
    // 3/32 + x/2 + 15*x*x/32, x in [-1,1]. Its peak is 17/16,
    // not one. Price that peak only in the shoulder, not in the light.
    const float peak=field[2].w*(terms==1u ? 1.f : 17.f/16.f);
    float3 change=float3(wgShoulder(energy.x,colour.x,field[3].w,field[6].w,peak),
                         wgShoulder(energy.y,colour.y,field[4].w,field[7].w,peak),
                         wgShoulder(energy.z,colour.z,field[5].w,field[8].w,peak))-float3(1.f,1.f,1.f);
    if (terms==1) picture[0]=energy;
#ifndef __cplusplus
    [ForceUnroll]
#endif
    for (uint k=0;k<10;++k) if (k<terms) sums[k]=sums[k]+change*picture[k];
  }
#ifndef __cplusplus
  [ForceUnroll]
#endif
  for (uint k=0;k<10;++k) if (k<terms) output[k]=float4(sums[k].x*field[2].w,sums[k].y*field[2].w,sums[k].z*field[2].w,0.f);
}

// A fine node on a coarser neighbour's edge must read the chord between
// the two common samples. Do it once here, not once for every film sample.
#ifdef __cplusplus
void wgSlice(WG_READ room, WG_READ field, float4* result, uint site, uint terms, bool simple, uint stripe) {
#else
void wgSlice(WG_READ room, WG_READ field, out float4 result[10], uint site, uint terms, bool simple, uint stripe) {
#endif
  float tag=field[13+site].w;
  uint link=uint(max(0.f,-tag));
#ifndef __cplusplus
  [loop]
#endif
  for (uint pass=0;pass<(link==0u ? 1u : 2u);++pass) {
    uint at=link==0u ? site : uint(pass==0u ? field[link].x : field[link].y);
    float4 side[10];
    wgSample(room,field,side,at,terms,simple,stripe);
#ifndef __cplusplus
    [ForceUnroll]
#endif
    for (uint k=0;k<10;++k) if (k<terms) {
      if (pass==0u) result[k]=side[k];
      else {
        float3 a=wgXYZ(result[k]), b=wgXYZ(side[k]);
        float3 c=a+(b-a)*field[link].z;
        result[k]=float4(c.x,c.y,c.z,0.f);
      }
    }
  }
  result[0].w=max(0.f,tag);
}

void wgProbe(WG_READ room, WG_READ field, float4* output, uint site, uint terms, bool simple) {
  float4 result[10];
  wgSlice(room,field,result,site,terms,simple,0u);
  if (simple && terms==1u) {
    float3 sum=wgXYZ(result[0]);
#ifndef __cplusplus
    [loop]
#endif
    for(uint j=1;j<8;++j) {
      float4 part[10];
      wgSlice(room,field,part,site,1u,true,j);
      sum=sum+wgXYZ(part[0]);
    }
    result[0]=float4(sum.x,sum.y,sum.z,result[0].w);
  }
#ifndef __cplusplus
  [ForceUnroll]
#endif
  for (uint k=0;k<10;++k) if (k<terms) output[k]=result[k];
}
void wgProbe(WG_READ room, WG_READ field, float4* output, uint site) {
  wgProbe(room,field,output,site,uint(field[0].w),room[0].z==room[0].y+1.f && field[9].w==0.f);
}
#undef WG_READ
#undef WG_INV
#undef WG_ROOT
