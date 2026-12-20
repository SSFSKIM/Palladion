#pragma once
// Independent clipped area and direct intersection checks for the control, not timed work.
double clipped(std::vector<XY> p, int x, int y) {
    auto cut = [&](auto distance) {
        std::vector<XY> q;
        if (p.empty()) return;
        XY a = p.back();
        for (XY b : p) {
            double l = distance(a), r = distance(b);
            if ((l < 0) != (r < 0)) q.push_back(a + (b-a)*(l/(l-r)));
            if (r >= 0) q.push_back(b);
            a = b;
        }
        p = std::move(q);
    };
    cut([&](XY a) { return a.x - x; });
    cut([&](XY a) { return x+1 - a.x; });
    cut([&](XY a) { return a.y - y; });
    cut([&](XY a) { return y+1 - a.y; });
    double a = 0;
    for (size_t i=2; i<p.size(); ++i) a += det(p[i-1]-p[0], p[i]-p[0]);
    return std::abs(a)/2;
}

bool direct(const Shape& mesh, const Eye& eye, XY p) {
    V3 v = eye.ray(p);
    for (auto f : mesh.faces) {
        V3 a = mesh.vertices[f[0]] + eye.centre;
        V3 e = mesh.vertices[f[1]] - mesh.vertices[f[0]];
        V3 h = mesh.vertices[f[2]] - mesh.vertices[f[0]];
        V3 r = cross(v,h), s = cross(a*(-1),e);
        double d = dot(r,e);
        if (std::abs(d)<1e-18) continue;
        double u = -dot(r,a)/d, w = dot(v,s)/d, z = dot(h,s)/d;
        if (u>=0 && w>=0 && u+w<=1 && z>.1 && z<100) return true;
    }
    return false;
}

void check(const Shape& mesh) {
    // A diagonal defeats a whole-pixel centre test; a thin slab defeats all four lanes.
    auto pixel = [](std::vector<XY> boundary) {
        Foot out{};
        raster(boundary, 8, 8, [&](int x, int y, Foot f) {
            if (x==3 && y==3) out = f;
        });
        return out;
    };
    auto thin = pixel({{3.02,2},{3.11,2},{3.11,5},{3.02,5}});
    auto diag = pixel({{3,3},{4,3},{3,4}});
    insist(std::abs(thin.area-.09)<1e-12 && thin.mask==0, "lost zero-lane slab");
    insist(std::abs(diag.area-.5)<1e-12 && diag.mask==5, "diagonal convention");
    checkClocks();

    // Opening, terminal sample, alternative and a dense time. Check each lane
    // against the actual mesh, not another test on the contour.
    for (double u : {0., 7./8, 14./15, 383./384}) {
        Eye eye(17,u,6);
        auto path = mesh.contour(eye);
        std::array<Foot,12> row{};
        raster(path,1920,1080,[&](int x,int y,Foot f) {
            if (y==728 && x>=923 && x<=934) row[x-923]=f;
        });
        for (int x=923; x<=934; ++x) {
            Foot f = row[x-923];
            insist(std::abs(clipped(path,x,728)-f.area)<1e-9, "independent pixel clip");
            for (int s=0; s<4; ++s) {
                XY p = XY{double(x),728.}+positions[s];
                insist(direct(mesh,eye,p)==bool(f.mask & (1<<s)), "direct mesh lane");
            }
        }
        if (u==7./8) insist(row[9].mask==0, "stock last pose should miss");
        if (u==14./15) insist(row[9].mask==5, "two entering lanes expected");
    }
    std::cout << "controls passed: sliver, diagonal, clocks, mesh lane and area\n";
}
