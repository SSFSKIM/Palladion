// Kinds of clouds, from a few words: width, height, seed; as balls with what each has of lumps, tearing and thinness.
static float near(float a, float b, Rng& r) { return a + (b - a) * r.u(); }
static V on_ball(Rng& r, float least) { const float z = near(least, 1, r), a = 2 * PI * r.u(), q = std::sqrt(std::max(0.f, 1 - z * z)); return {q * std::cos(a), q * std::sin(a), z}; }
// A turret: a stack of balls that rises from `at` to `top`, leaning, with bulges on it.
static void turret(Scene& s, Rng& r, V at, float rad, float top, V lean, int bulges, float least = .3f) {
  float z = at.z + .25f * rad, now = rad; V side{};
  while (true) {
    const float k = sat((z - at.z) / std::max(top - at.z, 1.f)); now = rad * (.85f + .3f * std::sin(2.6f * k)) * near(.85f, 1.1f, r);
    const bool last = z + now >= top * .97f; if (last) z = std::max(at.z + .1f * now, top - now);
    const V c = V{at.x, at.y, z} + side + lean * (z - at.z);
    s.balls.push_back({c, now, 1, 1, 0, 1});
    for (int i = 0; i < bulges; ++i) { const V d = on_ball(r, -.15f); const float b = now * near(least, .55f, r); const V p = c + d * (now * .85f); if (p.z - .6f * b > at.z) s.balls.push_back({p, b, 1, 1, 0, 1}); }
    if (last) break;
    side += V{near(-1, 1, r), near(-1, 1, r), 0} * (.22f * now), z += now * near(.55f, .8f, r);
  }
}
static void fair(Scene& s, float W, float H, U seed) {
  Rng r(seed * 7919 + 3); s.seed = seed; s.floor = 0;
  const float turn_ = PI * r.u(), wide = near(.55f, .9f, r); const V x{std::cos(turn_), std::sin(turn_), 0}, y{-x.y, x.x, 0};
  const int n = 6 + int(4 * r.u()); const V lean{near(-.15f, .25f, r), near(-.1f, .1f, r), 0};
  for (int i = 0; i < n; ++i) {
    const float a = 2 * PI * (i + r.u()) / n, q = i == 0 ? .1f : std::sqrt(near(.05f, 1, r)); const float rad = W * near(.13f, .2f, r) * (1.1f - .35f * q);
    const V at = (x * std::cos(a) + y * (std::sin(a) * wide)) * (q * (.5f * W - rad));
    const float top = i == 0 ? H : H * near(.45f, .95f, r) * (1 - .45f * q * q);
    turret(s, r, at, std::min(rad, .55f * top + .1f * rad), top, lean, 5);
  }
  for (int i = 0; i < 5; ++i) { // torn bits beside it
    const float a = 2 * PI * r.u(), rad = W * near(.03f, .07f, r); const V at = (x * std::cos(a) + y * (std::sin(a) * wide)) * (.5f * W * near(.95f, 1.15f, r)) + V{0, 0, near(.1f, .4f, r) * H};
    s.balls.push_back({at, rad, .6f, 1, 1, .1f}); }
  s.lumps = .16f * W, s.billow = s.lumps / 5; s.sigma = 48 / s.billow;
}
// A foot wider than what stands on it: low, flat, ragged at its rim.
static void foot(Scene& s, Rng& r, V x, V y, float wide, float W, float high) {
  for (int i = 0; i < 16; ++i) {
    const float a = 2 * PI * (i + .8f * r.u()) / 16, q = near(.26f, .46f, r), rad = W * near(.09f, .15f, r) * (1.25f - q);
    s.balls.push_back({(x * std::cos(a) + y * (std::sin(a) * wide)) * (q * W) + V{0, 0, near(.2f, .6f, r) * high}, rad, near(.4f, .7f, r), 1, near(0, .55f, r), 1});
  }
}
static void towering(Scene& s, float W, float H, U seed, V lean = {}, float slim = 1) {
  Rng r(seed * 6133 + 11); s.seed = seed; s.floor = 0;
  const float turn_ = 2 * PI * r.u(), wide = near(.6f, .9f, r); const V x{std::cos(turn_), std::sin(turn_), 0}, y{-x.y, x.x, 0};
  lean += V{near(-.12f, .12f, r), near(-.08f, .08f, r), 0};
  const int n = 13;
  for (int i = 0; i < n; ++i) {  // a mountain of turrets, the tallest about its middle
    const float a = 2.39996f * i + .7f * r.u(), q = std::sqrt(i / float(n)) * near(.85f, 1.1f, r);
    const float rad = W * mix(.19f, .10f, q) * near(.85f, 1.2f, r), top = H * (i == 0 ? 1 : near(.5f, .95f, r) * (1 - .72f * std::pow(q, 1.2f)));
    turret(s, r, (x * std::cos(a) + y * (std::sin(a) * wide)) * (q * slim * (.5f * W - .8f * rad)), std::min(rad, .7f * top), top, lean, 8, .2f);
  }
  foot(s, r, x, y, wide, W, .05f * H);
  s.lumps = .10f * W, s.billow = s.lumps / 5; s.sigma = 36 / s.billow;
}
static void storm(Scene& s, float W, float H, U seed) {
  const float a = opt("WIND", 90) * PI / 180; s.wind = {std::sin(a), std::cos(a), 0}; const V side{s.wind.y, -s.wind.x, 0};
  towering(s, W, H * .97f, seed, s.wind * .12f, .85f); Rng r(seed * 911 + 5);
  const V head = s.wind * (.12f * H);  // where the tower goes through
  // it still pushes up there: a dome above the sheet
  for (int i = 0; i < 5; ++i) { const float rad = W * near(.09f, .15f, r); s.balls.push_back({head + V{near(-.1f, .1f, r) * W, near(-.1f, .1f, r) * W, H * near(.98f, 1.05f, r) - .6f * rad}, rad, 1, 1, 0, 1}); }
  const float length_ = W * near(1.3f, 1.9f, r), fan = near(.3f, .5f, r);
  // against the wind and to the sides it has a thick, lumpy rim
  for (int i = 0; i < 34; ++i) {
    const float t = PI * (.5f + 1.1f * (i + r.u()) / 34 - .05f), q = W * near(.24f, .42f, r) * (1 + .15f * std::sin(3 * t + seed)), rad = W * near(.05f, .1f, r);
    s.balls.push_back({head + s.wind * (std::cos(t) * q * .8f) + side * (std::sin(t) * q * 1.15f) + V{0, 0, H * near(.9f, .945f, r)}, rad, near(.4f, .65f, r), .9f, 0, .9f});
    s.balls.push_back({head + s.wind * (std::cos(t) * q * .8f) - side * (std::sin(t) * q * 1.15f) + V{0, 0, H * near(.9f, .945f, r)}, rad, near(.4f, .65f, r), .9f, 0, .9f});
  }
  // down the wind it is one sheet, thinner and smoother as it goes, that ends in threads
  const int N = 150;
  for (int i = 0; i < N; ++i) {
    const float k = i / float(N - 1), b = 2 * std::fmod(i * .618034f + .1f * r.u(), 1.f) - 1;            // down the wind, and across
    const float rad = W * mix(.15f, .10f, k) * near(.85f, 1.2f, r), high = H * mix(.05f, .010f, std::sqrt(k)) * near(.8f, 1.15f, r);
    const float broad = W * (.34f + fan * k) - .7f * rad, tip = 1 - .45f * std::abs(b) * std::abs(b);
    V at = head + s.wind * (length_ * k * tip - .1f * W) + side * (b * broad); at.z = H * .955f - high * (1 + .1f * r.u()) + .02f * H * k;
    s.balls.push_back({at, rad, high / rad, mix(.6f, .25f, sat(3 * k)), mix(0.f, .9f, sat(1.4f * k + .5f * (std::abs(b) - .6f))), mix(.8f, .06f, std::sqrt(k)), sat(4 * k)});
  }
  // under it hang bags
  for (int i = 0; i < 46; ++i) {
    const float k = near(.05f, .55f, r), b = near(-.8f, .8f, r), rad = W * near(.025f, .05f, r) * (1 - .5f * k);
    V at = head + s.wind * (length_ * k) + side * (b * W * (.3f + fan * k)); at.z = H * (.955f - mix(.095f, .03f, std::sqrt(k)));
    s.balls.push_back({at, rad, .9f, .4f, .1f, mix(.6f, .15f, k)});
  }
}
static void day(Scene& s, float az, float el) { s.sun_dir = toward(az, el), s.sun = V{1, .95f, .88f} * 6.f; s.zenith = {.09f, .20f, .50f}, s.horizon = {.42f, .55f, .74f}, s.ground = {.24f, .26f, .26f}; s.exposure = .62f; }
static void kinds() {
  const auto seed = [] { return U(opt("SEED", 1)); };
  scenes["fair"] = [=](Scene& s) { fair(s, 1200, 520, seed()); day(s, opt("AZ", 115), opt("EL", 45)); s.eye = {0, -2600, -700}, s.look = {0, 0, 230}, s.fov = 21; };
  scenes["tower"] = [=](Scene& s) { towering(s, 4200, 4200, seed()); day(s, opt("AZ", 115), opt("EL", 40)); s.eye = {0, -14000, -1200}, s.look = {0, 0, 1900}, s.fov = 21; };
  scenes["cb"] = [=](Scene& s) { storm(s, 11000, 11000, seed()); s.sigma = 28 / s.billow; day(s, opt("AZ", 115), opt("EL", 40)); s.eye = {0, -60000, -800}, s.look = {4500, 0, 5300}, s.fov = 16; };
}
