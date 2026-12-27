F rnd() { static uint32_t s = 7; s = s * 1664525u + 1013904223u; return F(s >> 8) / F(1 << 24); }
Q about(V a, F t) { return spin(unit(a) * t); }
template <class N> void make(const string& s, World& w, Look& l, F& secs, N num) {
  const int cells = num("cells", 0);
  auto floor = [&](F mu = .5f) { w.shapes.push_back(box({4, 4, .1f}, .005f, 9, 0)); w.shapes.back().points.clear(); int i = w.add(w.shapes.size() - 1, {0, 0, -.1f}, 0, {.72f, .73f, .74f}); w.bodies[i].mu = mu; return i; };
  const V wood[3] = {{.78f, .58f, .36f}, {.86f, .68f, .45f}, {.68f, .47f, .28f}}, brick[3] = {{.68f, .33f, .24f}, {.74f, .4f, .28f}, {.6f, .29f, .22f}};
  if (s == "tower") {  // blocks of wood, ten seconds, then a ball
    floor(); w.shapes.push_back(box({.05f, .05f, .03f}, num("r", .001), num("space", .02), cells)); const int n = num("n", 20);
    for (int i = 0; i < n; i++) { int b = w.add(1, {F(num("lean", 0)) * i, 0, .03f + .06f * i}, i == n - 1 ? F(num("top", 600)) : 600, wood[i % 3]); w.bodies[b].mu = .5f; }
    if (num("ball", 1)) { w.shapes.push_back(ball(.06f, .06f, .02f, 0)); int b = w.add(2, {-1.2f, .01f, .75f}, 2000, {.3f, .35f, .45f}); w.bodies[b].v = {6, 0, 1.0f}; w.bodies[b].there = false, w.bodies[b].from = num("when", 2); }
    l.eye = {1.4f, -2.4f, 1.1f}, l.at = {.1f, 0, .5f}, l.wide = 40, l.ground = 2; secs = 4;
  } else if (s == "slope") {
    const F a = num("deg", 15) * M_PI / 180; int f = floor(num("mu", .5)); w.g = V{sin(a), 0, -cos(a)} * 9.81f; w.shapes.push_back(box({.05f, .05f, .03f}, .001f, .02f, cells)); int b = w.add(1, {0, 0, .03f}, 600, wood[0]); w.bodies[b].mu = num("mu", .5); (void)f; secs = 2;
  } else if (s == "drop") {  // one box from its corner
    floor(); w.shapes.push_back(box({.1f, .05f, .032f}, .002f, .02f, cells)); w.add(1, {0, 0, .5f}, 1800, brick[0], about({1, .7f, .2f}, .8f)); l.eye = {.6f, -1.2f, .6f}, l.at = {0, 0, .15f}, l.ground = 1; secs = 2;
  } else if (s == "coin") {  // spun on its edge
    floor(); w.shapes.push_back(disc(.02f, .0012f, num("r", .0005), .003f, cells)); int b = w.add(1, {0, 0, .0201f}, 8000, {.8f, .65f, .3f}, about({1, 0, 0}, M_PI / 2 + .06)); w.bodies[b].w = {0, 0, 40}; w.bodies[b].mu = .4f; l.eye = {.1f, -.2f, .12f}, l.at = {0, 0, .01f}, l.ground = .12f; secs = 6;
  } else if (s == "wall") {
    floor(); w.shapes.push_back(box({.1025f, .05f, .0325f}, .002f, num("space", .025), cells)); w.shapes.push_back(box({.05f, .05f, .0325f}, .002f, num("space", .025), cells)); const int rows = num("rows", 24), n = num("n", 12);
    for (int j = 0; j < rows; j++) for (int i = 0; i < n; i++) { F x = (i - n / 2.f + (j % 2 ? .5f : 0)) * .207f; int b = w.add(1, {x, 0, .0325f + .065f * j}, 1800, brick[(i * 7 + j * 5) % 3]); w.bodies[b].mu = .65f; if (j % 2 && i == 0) { b = w.add(2, {x - .155f, 0, .0325f + .065f * j}, 1800, brick[1]); w.bodies[b].mu = .65f; } if (j % 2 == 0 && i == n - 1) { b = w.add(2, {x + .155f, 0, .0325f + .065f * j}, 1800, brick[2]); w.bodies[b].mu = .65f; } }
    w.shapes.push_back(ball(.16f, .16f, .05f, 0)); int b = w.add(3, {.1f, -2.5f, .8f}, 7000, {.25f, .26f, .3f}); w.bodies[b].v = {0, F(num("speed", 9)), 1.f}; w.bodies[b].there = false, w.bodies[b].from = num("when", .5);
    l.eye = {2.2f, -4.0f, 1.9f}, l.at = {0, .3f, .55f}, l.wide = 42, l.ground = 3.2f; secs = 3;
  } else if (s == "spill") {  // coins, rings and nuts onto a table
    floor(); const F k = num("size", 1); w.shapes.push_back(disc(.012f * k, .0012f * k, .0005f * k, .004f * k, cells, 32)); w.shapes.push_back(ring(.016f * k, .010f * k, .0015f * k, .0006f * k, .004f * k, cells)); w.shapes.push_back(turned({{.005f * k, -.004f * k}, {.010f * k, -.004f * k}, {.010f * k, .004f * k}, {.005f * k, .004f * k}}, .0008f * k, .0035f * k, cells, 24));
    const int n = num("n", 600); for (int i = 0; i < n; i++) { const int k9 = i % 36, lay = i / 36; const int m = i % 3; V c[3] = {{.8f, .62f, .28f}, {.75f, .75f, .78f}, {.7f, .45f, .3f}}; int b = w.add(1 + m, V{((k9 % 6) - 2.5f) * .036f * k + rnd() * .002f, ((k9 / 6) - 2.5f) * .036f * k + rnd() * .002f, (.05f + lay * .036f) * k}, 8000, c[m], about({rnd() - .5f, rnd() - .5f, rnd() - .5f}, rnd() * 6)); w.bodies[b].mu = .35f; }
    l.eye = V{.35f, -.7f, .45f} * k, l.at = V{0, 0, .05f} * k, l.ground = .5f * k; secs = 2.5f;
  } else if (s == "cup") {  // beads fall into a cup, rings onto a peg
    floor(); w.shapes.push_back(turned({{0, 0}, {.05f, 0}, {.06f, .12f}, {.055f, .12f}, {.0455f, .005f}, {0, .005f}}, .002f, .008f, cells, 48)); int c = w.add(1, {0, 0, .06f}, 2400, {.9f, .9f, .92f}); { V mid{0, 0, 0}; (void)mid; w.bodies[c].x.z = -w.shapes[1].lo.z; } w.bodies[c].mu = .4f;
    w.shapes.push_back(ball(.009f, .009f, .005f, 0)); for (int i = 0; i < int(num("n", 160)); i++) { int b = w.add(2, {(i % 3 - 1) * .021f + rnd() * .002f, (i / 3 % 3 - 1) * .021f + rnd() * .002f, .2f + (i / 9) * .022f}, 2500, {rnd() * .8f + .1f, .3f, .6f}); w.bodies[b].mu = .3f, w.bodies[b].e = num("e", .5), w.bodies[b].roll = .0001f; }
    w.shapes.push_back(turned({{0, 0}, {.05f, 0}, {.05f, .01f}, {.01f, .01f}, {.01f, .2f}, {0, .2f}}, .002f, .008f, cells, 32)); int p = w.add(3, {.25f, 0, 0}, 0, {.5f, .4f, .3f}); w.bodies[p].x.z = -w.shapes[3].lo.z;
    w.shapes.push_back(ring(.04f, .018f, .008f, .002f, .008f, cells)); for (int i = 0; i < 6; i++) { int b = w.add(4, {.25f + (i % 2 ? .006f : -.005f), .003f, .3f + .06f * i}, 700, wood[i % 3]); w.bodies[b].w = {1.f * (i % 3 - 1), .5f, 0}; }
    l.eye = {.3f, -.9f, .5f}, l.at = {.1f, 0, .1f}, l.ground = .5f; secs = 2.5f;
  } else { printf("no scene %s\n", s.c_str()); exit(1); }
}
