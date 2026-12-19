#pragma once
// Only the distinct-speed, distinct-pupil, non-collinear archived tracks.
// Strip order: pixel, rear, front. See contacts.md for the jump signs.
struct Charge {
    int lines = 0, endTests = 0, triples = 0, active = 0;
    int arcs = 0, pieces = 0, args = 0, worstArgs = 0, worstArcs = 0, worstPieces = 0;
};

using Real = long double;
struct PairLine {
    int third, sides;
    Real jump, t0, slope, lo, hi;
};

pair<Real, Real> integrate(View view, int x, Charge& w) {
    array<Strip, 3> strip{{{double(x), 1, 0, 0}, view.b, view.a}};
    auto edge = [&](int i, int mask) -> Real {
        return strip[i].x + ((mask >> i) & 1) * strip[i].width;
    };

    // All inputs are small dyadic fractions. Triple index = one side bit per strip.
    // Solve  (v_i−v_0)t + (b_i−b_0)u = x_0−x_i,  i=1,2.
    Real det = strip[1].v * strip[2].lens - strip[2].v * strip[1].lens;
    require(det != 0, "collinear motion requires ordered solver");
    array<Real, 8> triple{};
    for (int mask = 0; mask < 8; ++mask) {
        ++w.triples;
        Real d1 = edge(0, mask) - edge(1, mask), d2 = edge(0, mask) - edge(2, mask);
        triple[mask] = (strip[1].v * d2 - strip[2].v * d1) / det;
    }

    vector<PairLine> lines;
    array<vector<Real>, 2> endpoints;
    for (auto& cuts : endpoints) cuts = {-1, 1};
    for (int k = 0; k < 3; ++k) {
        int i = (k + 1) % 3, j = (k + 2) % 3;
        Real dv = strip[i].v - strip[j].v, db = strip[i].lens - strip[j].lens;
        require(dv != 0 && db != 0, "parallel track outside control");
        for (int l : {0, 1}) for (int r : {0, 1}) {
            ++w.lines;
            int sides = (l << i) | (r << j);
            Real dx = edge(j, sides) - edge(i, sides);
            Real a = dx / db, b = (dx - dv) / db;
            w.endTests += 2;
            if (-1 < a && a < 1) endpoints[0].push_back(a);
            if (-1 < b && b < 1) endpoints[1].push_back(b);
            Real lo = max(-1.L, min(a, b)), hi = min(1.L, max(a, b));
            if (hi <= lo) continue;
            ++w.active;
            Real jump = (k == 2 ? -1 : 1) * (l == r ? 1 : -1) * abs(dv);
            lines.push_back({k, sides, jump, dx / dv, -db / dv, lo, hi});
        }
    }

    // Share the archived disk primitive, not its time partitions or curvature fit.
    // Include ±1 in the argument count. This map is accounting, not GPU storage.
    map<Real, Poly> cached;
    auto disk = [&](Real u) {
        auto [it, fresh] = cached.try_emplace(u);
        if (fresh) it->second = moments(u);
        return it->second;
    };
    int arcs = 0, pieces = 0;
    Real boundary = 0;
    for (int t : {0, 1}) {
        auto& cuts = endpoints[t];
        sort(cuts.begin(), cuts.end());
        for (size_t n = 1; n < cuts.size(); ++n) {
            if (cuts[n] == cuts[n-1]) continue;
            Poly a = disk(cuts[n-1]), b = disk(cuts[n]);
            Real mass = b[0] - a[0];
            require(mass > 0, "unresolved disk arc");
            Real u = (b[1] - a[1]) / mass;
            boundary += mass * visible(view, x, t, double(u)) / 2;
            ++arcs;
        }
    }

    Real answer = boundary, ungated = boundary;
    for (const auto& c : lines) {
        auto hinge = [&](Real lo, Real hi) {
            Poly a = disk(lo), b = disk(hi);
            Real t = c.t0, s = c.slope;
            return c.jump / 2 * (t*(1-t)*(b[0]-a[0]) + s*(1-2*t)*(b[1]-a[1])
                                 - s*s*(b[2]-a[2]));
        };
        // Deliberate negative control. Endpoints of this arc are already cached.
        ungated -= hinge(c.lo, c.hi);
        // The third strip contains the contact between its two triple roots.
        Real a = triple[c.sides], b = triple[c.sides | (1 << c.third)];
        if (a > b) swap(a, b);
        auto subtract = [&](Real lo, Real hi) {
            if (hi <= lo) return;
            answer -= hinge(lo, hi);
            ++pieces;
        };
        if (c.third == 2) {
            subtract(c.lo, min(a, c.hi));
            subtract(max(b, c.lo), c.hi);
        } else {
            subtract(max(a, c.lo), min(b, c.hi));
        }
    }
    w.arcs += arcs;
    w.pieces += pieces;
    w.args += int(cached.size());
    w.worstArgs = max(w.worstArgs, int(cached.size()));
    w.worstArcs = max(w.worstArcs, arcs);
    w.worstPieces = max(w.worstPieces, pieces);
    require(arcs <= 26 && pieces <= 16 && cached.size() <= 34, "event bound failed");
    return {answer, ungated};
}
