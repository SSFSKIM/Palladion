#pragma once
// Private CPU lane-zero requests after compact.h. Japanese Classroom
// by NovaZeeke via Benedikt Bitterli (CC BY 3.0); retain staged licence.
#include <bit>
#include <numeric>

namespace room::scatter {
inline void pickControls(){
    namespace d=scatter_pick_detail;
    Camera c(0);
    c.eye={};c.focal=1;c.right={1,0,0};c.up={0,-1,0};c.forward={0,0,1};
    const Pixel p{960,540},sky{953,535};
    d::Bill bill;
    auto solve=[&](const std::vector<Triangle>& tris,const std::vector<Pixel>& sites){
        // Two leaves: higher ordinals first, unlike the tie rule.
        std::vector<int> ids(tris.size());
        std::iota(ids.rbegin(),ids.rend(),0);
        std::vector<Node> tree(3);
        const int n=int(ids.size());
        tree[0].end=n;tree[0].right=2;
        tree[1].end=n/2;tree[2].begin=n/2;tree[2].end=n;
        for(auto& node:tree)for(int i=node.begin;i<node.end;++i){
            const auto& t=tris[ids[i]];
            node.box.add(t.a);node.box.add(t.b);node.box.add(t.c);
        }
        return d::solve({tris,ids,tree},c,sites,bill);
    };
    auto plane=[](double z)->Triangle{
        return {{0,0,z},{4,0,z},{0,4,z},0};
    };
    auto edge=[](double x)->Triangle{
        return {{x,0,1},{x+.5,0,1},{x,.25,1},0};
    };
    const auto left=edge(.375);
    auto back=left;
    std::swap(back.b,back.c);
    check(solve({left,back},{}).empty(),"nonempty scatter response");
    std::vector<Pixel> sites;
    for(int j=0;j<47;++j)sites.push_back(j%3 ? p : sky);
    const auto hits=solve({left,back},sites);
    check(hits.size()==sites.size(),"lost scatter request");
    for(size_t j=0;j<hits.size();++j){
        const bool miss=sites[j]==sky;
        check(hits[j].face==(miss?-1:0)&&revision::same(hits[j].depth,miss?0.:1.),
              "scatter order, closed edge, reverse tie or sky");
    }
    check(bill.sign.ties>0&&bill.sign.edgeHits>0,"unexercised scatter tie");
    const auto gap=solve({edge(.375+0x1p-32),plane(2)},{p});
    check(gap[0].face==1&&gap[0].depth==2,"scatter gap");
    // No aperture-area cutoff. A degenerate triangle cannot win.
    constexpr double x=.375,y=.125,h=0x1p-24;
    Triangle tiny{{x-h,y-h,1},{x+h,y-h,1},{x,y+h,1},0};
    Triangle flat{{0,0,.5},{1,1,.5},{2,2,.5},0};
    const auto small=solve({flat,tiny,plane(2)},{p});
    check(small[0].face==1&&small[0].depth==1,"scatter tiny or flat");
    auto remote=[](double z)->Triangle{
        return {{0,0,z},{4096,0,z},{0,4096,z},0};
    };
    check(solve({plane(nearZ),plane(.5*nearZ)},{p})[0].depth==nearZ&&
          solve({remote(farZ),remote(2*farZ)},{p})[0].depth==farZ&&
          solve({plane(.5*nearZ),remote(2*farZ)},{p})[0].face<0,"scatter clip planes");
    // All rays enter both leaf boxes but strictly miss the triangles.
    const auto outside=solve({plane(1),plane(1)},{{963,543},{962,543},{963,542}});
    check(bill.sign.rejected>0&&std::all_of(outside.begin(),outside.end(),
          [](Hit h){return h.face<0&&revision::same(h.depth,0.);}),"scatter sign cull");

    // Exact axis, negative direction, mixed-sign packet, closed depth
    // cap and a single-ULP tighter cap. Compare to scalar leaf entry.
    for(double dx:{-1.,0.,1.})for(double z:{1.,std::nextafter(1.,0.)}){
        const V ray{dx,0,1};
        Box box;
        box.add({dx,0,1.+1e-9});
        box.add({dx,0,2.});
        Box dirs;dirs.add(ray);
        const bool scalar=picks::detail::entered(box,{},ray,Hit{7,z});
        check(d::possible(box,{},dirs,z,bill)==scalar,"scatter singleton slab");
        dirs.add({-dx,.5,1});
        check(!scalar||d::possible(box,{},dirs,z,bill),"scatter interval rejected ray");
    }
    std::cout<<"scatterPickControls empty=1 order=1 duplicate=1 sky=1 edge=1 tie=1 gap=1"
               " tiny=1 clip=1 sign=1 axis=1 depthCap=1\n";
}
} // namespace room::scatter
