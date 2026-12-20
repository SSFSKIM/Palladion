#pragma once
// Missing the wrap bit loses the near-full case. A mixed-mask selector misses both.
void controls() {
    auto compare=[](std::vector<XY> path,double target) {
        Cells c;
        XY a=path.back();
        for (XY b:path) { c.split(a,b); a=b; }
        insist(std::abs(c.data.at({3,3}).area()-target)<1e-12,"local integral");
        insist(std::abs(clipped(path,3,3)-target)<1e-12,"clip oracle");
    };
    compare({{3.02,2.1},{3.11,2.1},{3.11,5.1},{3.02,5.1}},.09);
    compare({{3.02,2.1},{5.1,2.1},{5.1,5.1},{3.02,5.1}},.98);
    compare({{2.1,3.1},{5.1,3.1},{5.1,3.7},{2.1,3.7}},.6);
    compare({{3.1,3.1},{3.9,3.1},{3.1,3.9}},.32);
    // Two disjoint wall intervals from a single reentrant polygon.
    compare({{2.5,3.1},{4.1,3.1},{4.1,3.2},{2.8,3.2},
             {2.8,3.6},{4.1,3.6},{4.1,3.9},{2.5,3.9}},.4);
    bool refused=false;
    try { Cells c; c.split({2.5,2.5},{3.5,3.5}); }
    catch (const std::runtime_error&) { refused=true; }
    insist(refused,"did not decline corner tie");
}

void compareFrame(const Shape& mesh,const GridNormals& normals,int w,int f) {
    int pieces=0,sites=0,nedge=0,partial=0,unanimous=0,detTests=0,signs=0;
    double maxError=0,maxUnanimous=0,maxByte=0;
    for (int j=0;j<8;++j) {
        Eye eye(f,timeAt(R15,j),w/320);
        // Candidate: no full face/edge traversal; no coverage masks supplied.
        auto edges=discover(mesh,eye,normals,signs,detTests);
        Cells cells;
        using Key=std::array<double,4>;
        std::map<Key,int> exact;
        for (auto [a,b]:edges) {
            XY p=eye.project(eye.centre+mesh.vertices[a]);
            XY q=eye.project(eye.centre+mesh.vertices[b]);
            cells.split(p,q);
            ++exact[{p.x,p.y,q.x,q.y}];
        }
        nedge+=int(edges.size());
        pieces+=cells.pieces;
        sites+=int(cells.data.size());
        insist(edges.size()<=576 && cells.pieces<=(w==320 ? 1902 : 2771),"work bound");

        // Independent oracle: every directed edge and every pixel in the box.
        auto path=mesh.contour(eye);
        XY p=path.back();
        for (XY q:path) {
            insist(--exact[{p.x,p.y,q.x,q.y}]==0,"oriented edge missing");
            p=q;
        }
        insist(path.size()==edges.size(),"extra edge");
        raster(path,w,w*9/16,[&](int x,int y,Foot foot) {
            auto it=cells.data.find({x,y});
            bool touched=it!=cells.data.end();
            double a=touched ? it->second.area() : foot.four();
            insist(a>=-1e-9 && a<=1+1e-9,"invalid coverage");
            if (touched) cells.data.erase(it);
            if (foot.area>1e-9 && foot.area<1-1e-9) {
                ++partial;
                insist(touched,"missed a cut cell");
                if (foot.mask==0 || foot.mask==15) {
                    ++unanimous;
                    maxUnanimous=std::max(maxUnanimous,std::abs(foot.four()-foot.area));
                }
            }
            maxError=std::max(maxError,std::abs(a-foot.area));
            maxByte=std::max(maxByte,std::abs(std::round(a*255)/255-foot.area));
        });
        insist(cells.data.empty() && maxError<1e-9 && maxByte<=1./510+1e-9,"area disagreement");
    }
    insist(signs<=8*1152 && detTests<=8*192,"discovery budget");
    insist(unanimous>0,"no unanimous partials");
    std::cout<<"frame="<<f<<" width="<<w<<" signs="<<signs<<" determinants="<<detTests
             <<" edges="<<nedge<<" pieces="<<pieces<<" sites="<<sites<<" partial="<<partial
             <<" unanimous="<<unanimous<<" missedPeak="<<maxUnanimous
             <<" maxError="<<maxError<<" byteMax="<<maxByte<<'\n';
}
