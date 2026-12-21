#pragma once
// CPU policy discriminator after slab.h and stack.h. Ample launch;
// affine geometry and eligibility in double, not Slug or GPU depth
// arithmetic. Match the storage boundaries of tier1_card and tier1_list
// for unit display primaries over black. No shutter or colour transform.
namespace stack {
class Samples {
    struct Work {
        long pixels=0,blockTests=0,blockDepths=0,blocks=0;
        long depths=0,outside=0,occluded=0,eligible=0;
        long pointTests=0,pointMiss=0,footprints=0,layerStores=0,dropped=0;
        long layers=0,pairs=0,ties=0,greenFirst=0,differing=0;
        void print(const char* policy)const{
            slab::require(depths==outside+occluded+eligible&&depths==8*pixels&&
                          blockTests==4*pixels&&layers<=eligible-pointMiss,
                          "stack sample census");
            std::cout<<"stackSamples policy="<<policy<<" pixels="<<pixels
                     <<" blockTests="<<blockTests<<" blockDepths="<<blockDepths<<" blocks="<<blocks
                     <<" inkDepths="<<depths<<" outside="<<outside<<" occluded="<<occluded
                     <<" eligible="<<eligible<<" pointTests="<<pointTests<<" pointMiss="<<pointMiss
                     <<" fractions="<<footprints<<" layerStores="<<layerStores<<" dropped="<<dropped
                     <<" laneLayers="<<layers<<" orderTests="<<pairs<<" depthTies="<<ties
                     <<" greenFirst="<<greenFirst<<" laneHalfRG="<<4*pixels
                     <<" meanHalfRG="<<differing<<'\n';
        }
    };
    Work analytic,points;
    int front=0,pointFront=0;

    static float round16(float x){return float(_Float16(x));}
    static bool inside(double z){return z>=0&&z<=1;}

    // For these two primaries the stored nonzero channel equals the
    // stored alpha. Snap the COVERAGE, then multiply by paint opacity,
    // then round once. slab::stored is the unit-opacity specialization.
    static float store(double area,double opacity){
        if(opacity==1)return float(slab::stored(area));
        const double a=area<slab::threshold?0:area>1-slab::threshold?1:area;
        return round16(float(a)*float(opacity));
    }

    static Colour render(const Scene& v,bool point,Work& w,int& pick){
        ++w.pixels;
        std::array<double,4> block{};
        std::array<bool,4> solid{};
        for(int k=0;k<4;++k){
            ++w.blockTests;
            if(dot(v.normal,offsets[k])<=v.limit){
                ++w.blockDepths;
                block[k]=v.block.at(offsets[k]);
                solid[k]=inside(block[k]);
                w.blocks+=solid[k];
            }
        }
        double z[2][4];
        unsigned mask[2]{};
        float alpha[2]{};
        for(int i=0;i<2;++i){
            const auto& ink=v.ink[i];
            for(int k=0;k<4;++k){
                ++w.depths;
                const P p=offsets[k];
                z[i][k]=ink.depth.at(p);
                if(!inside(z[i][k])){++w.outside;continue;}
                // Block is draw 3, so equality goes to the block.
                if(solid[k]&&z[i][k]<=block[k]){++w.occluded;continue;}
                ++w.eligible;
                if(point){
                    ++w.pointTests;
                    const P u=ink.map(p-ink.centre);
                    if(abs(u.x)>ink.radius.x||abs(u.y)>ink.radius.y){++w.pointMiss;continue;}
                }
                mask[i]|=1u<<k;
            }
            if(!mask[i])continue;
            double area=1;
            if(!point){
                ++w.footprints;
                area=fraction(Pose{ink.map,ink.centre,{0,0}},{0,0},ink.radius);
            }
            ++w.layerStores;
            alpha[i]=store(area,ink.opacity);
            if(alpha[i]==0){mask[i]=0;++w.dropped;}
            w.layers+=std::popcount(mask[i]);
        }

        // Two different primaries: the front contribution is unchanged,
        // the rear one is multiplied by the front's transmission. A
        // surviving block is the black terminator, not a third ink.
        float red=0,green=0,r0=0,g0=0;
        bool differ=false;
        for(int k=0;k<4;++k){
            float r=(mask[0]&(1u<<k))?alpha[0]:0;
            float g=(mask[1]&(1u<<k))?alpha[1]:0;
            int id=r>0?1:g>0?2:solid[k]?3:0;
            if(r>0&&g>0){
                ++w.pairs;
                w.ties+=z[1][k]==z[0][k];
                if(z[1][k]>=z[0][k]){
                    ++w.greenFirst;
                    id=2;r*=1-g;
                }else g*=1-r;
            }
            r=round16(r);g=round16(g);
            if(!k){pick=id;r0=r;g0=g;}
            else differ|=r!=r0||g!=g0;
            red+=r;green+=g;
        }
        if(!differ)return {r0,g0};
        ++w.differing;
        return {round16(red*.25f),round16(green*.25f)};
    }

public:
    Colour solve(const Scene& v){return render(v,false,analytic,front);}
    Colour point(const Scene& v){return render(v,true,points,pointFront);}
    int pick()const{return front;}
    int pointPick()const{return pointFront;}
    void print()const{analytic.print("centre");points.print("point");}
};

// Exercise both the loss of correlation and the cases where the two
// arms must agree. No continuous-area solver participates here.
inline void sampleControls(){
    Samples s;
    Scene v{};
    v.block.z=.5;v.normal={1,0};v.limit=-1;
    const Ink full{slab::identity,{0,0},{1,1},{{0,0},.5},1};
    auto expect=[&](Colour analytic,int analyticID,Colour point,int pointID){
        const auto a=s.solve(v),b=s.point(v);
        slab::require(a.red==analytic.red&&a.green==analytic.green&&s.pick()==analyticID,
                      "stack analytic samples");
        slab::require(b.red==point.red&&b.green==point.green&&s.pointPick()==pointID,
                      "stack point samples");
    };
    auto both=[&](Colour c,int id){expect(c,id,c,id);};

    // Complementary half-pixels and coincident half-pixels give the
    // same two marginal areas. Only the point occupancy distinguishes
    // them here; the later green wins the analytic tie at lane zero.
    v.ink.fill(full);
    v.ink[0].centre.x=-.25;v.ink[1].centre.x=.25;
    v.ink[1].map=slab::mirror;
    for(auto& ink:v.ink)ink.radius.x=.25;
    expect({.25,.5},2,{.5,.5},1);
    v.ink[1].centre.x=-.25;
    expect({.25,.5},2,{0,.5},2);
    v.ink[1].opacity=0;
    v.limit=0; // the entire red half is hidden; the other lanes still receive its mean
    expect({.25,0},3,{},3);

    v.ink.fill(full);
    v.limit=-1;
    v.ink[0].opacity=.5;v.ink[1].opacity=.25;
    both({.375,.25},2);
    v.limit=0; // coplanar black block kills lanes 0 and 2
    both({.1875,.125},3);
    v.block.z=2; // outside the slab; do not saturate first
    v.ink.fill(full);
    v.ink[0].depth.slope.x=-.25;
    both({.5,.5},1);
    v.ink[0].depth.slope.x=4; // 0,2,-1,1: both endpoints inclusive
    v.ink[1].opacity=0;
    both({.5,0},1);

    v.ink[0]=full;
    v.ink[0].opacity=0x1p-15; // opacity is not coverage
    both({0x1p-15,0},1);
    v.ink[0].opacity=0x1p-25; // tie to zero on layer storage
    both({},0);
    v.ink[0]=full;
    v.ink[0].radius.x=0x1p-16; // full height, coverage below snap
    both({},0);
    // Area 2049/4096 rounds to .5 in half. Rounding it before
    // multiplication would erase one ulp from the stored layer.
    v.ink[0].radius.x=2049./8192;
    v.ink[0].opacity=.75;
    expect({1537./4096,0},1,{.375,0},1);
    v.ink.fill(full);
    v.ink[0].opacity=2047./2048;v.ink[1].opacity=.25;
    both({1535./2048,.25},2); // rounded under-colour in the lane
    v.block.z=.75;v.limit=-.25; // remove lane 2, then round the mean
    both({1151./2048,.1875},2);
    std::cout<<"stackSampleControls disjoint=1 coincident=1 mirror=1 slab=1 crossing=1"
             <<" blockTie=1 hidden=1 opacity=1 snap=1 layerHalf=1 laneHalf=1 meanHalf=1\n";
}
} // namespace stack
