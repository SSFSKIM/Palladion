// The forms: which kernels, in which order.
// Places on the lens for n = 1, 2, 4, 8, 16 a pixel, from 16 n on: n for each of 4 x 4 pixels, one run of an even sequence. The k-th places of all 16
// lie near each other, so that threads side by side read side by side.
inline std::vector<std::array<float, 2>> places_of() {
  const double kPi = 3.14159265358979323846; std::vector<std::array<float, 2>> o(512, {0, 0});
  for (U n = 1; n <= 16; n *= 2) for (U turn = 0; turn < 16; ++turn) {
    std::vector<std::array<float, 2>> mine;
    for (U k = 0; k < n; ++k) {
      const double i = turn * n + k; double x = 2 * std::fmod(.5 + i * .7548776662466927, 1.) - 1, y = 2 * std::fmod(.5 + i * .5698402909980532, 1.) - 1;
      const bool wide = std::abs(x) > std::abs(y); const double r = wide ? x : y, a = r == 0 ? 0 : wide ? kPi / 4 * (y / x) : kPi / 2 - kPi / 4 * (x / y); mine.push_back({float(r * std::cos(a)), float(r * std::sin(a))});
    }
    for (U k = 0; k < n; ++k) {                                    // each takes, of those left, the one nearest to the first pixel's
      auto& at = o[16 * n + turn * n + k]; std::size_t best = 0; double least = 1e9;
      if (turn) for (std::size_t j = 0; j < mine.size(); ++j) { const auto& t = o[16 * n + k]; const double d = std::hypot(mine[j][0] - t[0], mine[j][1] - t[1]); if (d < least) least = d, best = j; }
      at = mine[best], mine.erase(mine.begin() + long(best));
    }
  }
  return o;
}
inline void Study::form(const std::string& kind, const std::string& name, std::map<std::string, std::string>& set) {
  const auto number = [&](const char* k, float other) { return set.count(k) ? std::stof(set[k]) : other; };
  Push p = push();
  p.a[0] = sum.slot, p.b[0] = near.slot, p.b[1] = far.slot, p.b[2] = discs.slot;
  if (kind == "rays" || kind == "both") {  // rays through the lens in the middle of the shutter; light=view: looked up where the view shows the point
    clear(sum);
    const U n = U(number("n", 64)); p.a[3] = U(number(kind == "both" ? "mirror" : "view", kind == "both" ? 0 : 1)); p.f[0] = number("tol", 1), p.f[1] = number("on", .95f), p.f[2] = number("agree", .05f), p.c[0] = mirror.slot, p.c[1] = shift.slot, p.c[2] = own.slot, p.c[3] = U(number("mirror", 0));
    for (U k = 0; k < n; k += 16) { p.a[1] = std::min(16u, n - k), p.a[2] = k; g.once([&](VkCommandBuffer c) { run(c, "forms.slang", kind == "both" ? "csBoth" : "csRays", p, gx(), gy()); }); }
  } else if (kind == "march") {  // the two parts of the view, searched in small steps along each line through the lens: what the form can reach
    clear(sum);
    const U n = U(number("n", 256)); p.f[0] = number("step", .5f), p.f[1] = number("thick", 1), p.f[2] = number("back", 1);
    for (U k = 0; k < n; k += 4) { p.a[1] = 4, p.a[2] = k; g.once([&](VkCommandBuffer c) { run(c, "forms.slang", "csMarch", p, gx(), gy()); }); }
  } else if (kind == "ranges") {  // cuts=c1/c2/c3 px of disc, the nearest first
    clear(sum);
    std::stringstream in(set.count("cuts") ? set["cuts"] : "12/-3/-30");
    U k = 0;
    for (std::string x; std::getline(in, x, '/') && k < 4;) p.f[k++] = std::stof(x);
    p.a[1] = U(number("n", 512)), p.a[3] = k + 1, p.g[1] = number("band", 0);
    g.once([&](VkCommandBuffer c) { run(c, "forms.slang", "csRanges", p, gx(), gy()); });
  } else if (kind == "seek") {
    const VkFormat f16 = VK_FORMAT_R16G16B16A16_SFLOAT, f32 = VK_FORMAT_R32G32B32A32_SFLOAT;
    const U mips = 6;
    if (!pool[0].i) {
      pool[0] = g.image(W, H, f16, mips), pool[1] = g.image(W, H, f16, mips), pool[2] = g.image(W, H, f32, mips);
      for (U k = 3; k < 6; ++k) pool[k] = g.image(W, H, f16);
      pool[6] = g.image((W + 15) / 16, (H + 15) / 16, f32), pool[7] = g.image((W + 15) / 16, (H + 15) / 16, f32);
    }
    clear(sum);
    Push q = p;
    q.b[0] = near.slot, q.b[1] = far.slot, q.b[2] = discs.slot, q.c[0] = pool[0].slot, q.c[1] = pool[1].slot, q.c[2] = pool[2].slot;
    g.once([&](VkCommandBuffer c) { run(c, "forms.slang", "csCopy", q, gx(), gy()); });
    p.b[0] = pool[0].slot, p.b[1] = pool[1].slot, p.b[2] = pool[2].slot, p.b[3] = sum.slot;
    p.a[0] = pool[3].slot, p.a[1] = U(number("n", 24)), p.a[2] = U(number("share", 4)), p.a[3] = pool[4].slot;
    const auto frame = [&](VkCommandBuffer c, const auto& mark) {
      for (U l = 1; l < mips; ++l) { Push m = p; m.c[0] = l; run(c, "forms.slang", "csLess", m, ((W >> l) + 7) / 8 + 1, ((H >> l) + 7) / 8 + 1); }
      mark(c, "copies");
      Push t = p;
      t.c[0] = pool[6].slot, t.c[1] = pool[7].slot, t.f[0] = number("reach", 130);
      run(c, "forms.slang", "csTiles", t, W / 128 + 1, H / 128 + 1), run(c, "forms.slang", "csReach", t, W / 128 + 1, H / 128 + 1);
      mark(c, "tiles");
      Push s = p;
      s.c[0] = pool[5].slot, s.c[1] = pool[7].slot, s.c[2] = mips, s.f[0] = number("bias", 0), s.f[1] = number("from", 2), s.f[2] = number("to", 5);
      run(c, "forms.slang", "csSeek", s, gx(), gy());
      mark(c, "seek");
      if (!set.count("steps")) { s.c[0] = pool[5].slot; run(c, "forms.slang", "csTogether", s, gx(), gy()); mark(c, "together"); }
    };
    if (const U times = U(number("time", 0))) timed(name, times, frame);
    g.once([&](VkCommandBuffer c) { frame(c, [](VkCommandBuffer, const char*) {}); });
    if (set.count("debug")) for (const Image& i : {pool[6]}) { const auto v = g.read(i, 4); std::cout << i.slot << " " << i.w << "x" << i.h << ":"; for (std::size_t k = 0; k < 8; ++k) std::cout << " " << v[k + 4 * (i.h / 2 * i.w + i.w / 2)]; std::cout << "\n"; }
  } else if (kind == "walk") {
    const VkFormat f16 = VK_FORMAT_R16G16B16A16_SFLOAT, f32 = VK_FORMAT_R32G32B32A32_SFLOAT;
    if (!pool[10].i) {
      for (U k = 10; k < 13; ++k) pool[k] = g.image(W, H, f16, 6);                              // near, far, discs
      pool[13] = g.image(W / 2, H / 2, f16, 7), pool[14] = g.image(W, H, f16, 6);                 // bounds, mirrored
      for (U k = 15; k < 19; ++k) pool[k] = g.image(W, H, f16);
      pool[20] = g.image(W, H, f16), pool[21] = g.image(W, H, f16);
      pool[19] = g.image((W + 15) / 16, (H + 15) / 16, f32);
    }
    clear(sum);
    const char* file = "walk.slang";
    p.b[0] = pool[10].slot, p.b[1] = pool[11].slot, p.b[2] = pool[12].slot, p.b[3] = pool[13].slot, p.c[0] = pool[14].slot, p.c[1] = shift.slot, p.c[2] = own.slot, p.c[3] = pool[19].slot;
    { Push t = p; t.a[0] = near.slot, t.a[1] = far.slot, t.a[2] = discs.slot, t.f[1] = number("from", 2), t.f[2] = number("to", 5), t.g[0] = number("tight", 0); g.once([&](VkCommandBuffer c) { run(c, file, "csTake", t, gx(), gy()); });
      Push q = p; q.b[0] = q.b[1] = q.b[2] = mirror.slot, q.c[0] = q.c[1] = q.c[2] = pool[14].slot; g.once([&](VkCommandBuffer c) { run(c, "forms.slang", "csCopy", q, gx(), gy()); }); }
    const auto frame = [&](VkCommandBuffer c, const auto& mark) {
      for (U l = 1; l < 8; ++l) { Push m = p; m.a[0] = l; run(c, file, "csLess", m, ((W >> l) + 7) / 8 + 1, ((H >> l) + 7) / 8 + 1); }
      mark(c, "copies");
      Push s = p;
      s.a[0] = pool[19].slot, s.f[0] = number("reach", 130);
      run(c, file, "csFirst", s, W / 128 + 1, H / 128 + 1);
      mark(c, "tiles");
      for (U k = 0; k < 4; ++k) s.a[k] = pool[15 + k].slot;
      s.c[3] |= pool[21].slot << 16;
      s.f[0] = number("bias", 0), s.f[1] = number("from", 2), s.f[2] = number("to", 5), s.f[3] = number("slack", .25f);
      s.g[0] = number("n", 8), s.g[1] = number("wander", 1), s.g[2] = number("mirror", 0), s.g[3] = number("half", 5), s.step = U(number("share", 4)) | pool[20].slot << 8;
      if (set.count("steps")) s.seed = sum.slot;
      run(c, file, "csWalk", s, gx(), gy());
      mark(c, "walk");
      if (set.count("steps")) return;
      s.seed = sum.slot;
      run(c, file, "csTogether", s, gx(), gy());
      mark(c, "together");
    };
    if (const U times = U(number("time", 0))) timed(name, times, frame);
    g.once([&](VkCommandBuffer c) { frame(c, [](VkCommandBuffer, const char*) {}); });
  } else if (kind == "tiles") {  // the walk by tiles: n=8, half (as walk), every=8 and more=20: from which softness every 2nd, 4th pixel does, start=3: the cells' level a place begins at
    const VkFormat f16 = VK_FORMAT_R16G16B16A16_SFLOAT, f32 = VK_FORMAT_R32G32B32A32_SFLOAT; const U tw = (W + 15) / 16, th = (H + 15) / 16;
    const U pw = (W + 63) / 64 * 64, ph = (H + 63) / 64 * 64;
    if (!pool[27].i) for (U k = 27; k < 32; ++k) pool[k] = k == 30 ? g.image(pw / 2, ph / 2, f16, 6) : g.image(pw, ph, f16, 6);           // near, far, discs, bounds, mirrored
    if (!pool[22].i) {
      for (U k = 15; k < 21; ++k) if (!pool[k].i || k == 19) pool[k] = g.image(k == 19 ? tw : W, k == 19 ? th : H, k == 19 ? f32 : f16);
      if (!pool[21].i) pool[21] = g.image(W, H, f16);
      pool[22] = g.image(tw, th, f32), pool[23] = g.image((W + 1) / 2, (H + 1) / 2, f16), pool[24] = g.image((W + 1) / 2, (H + 1) / 2, f16), pool[25] = g.image((W + 3) / 4, (H + 3) / 4, f16), pool[26] = g.image((W + 3) / 4, (H + 3) / 4, f16);
      lists = g.buffer(128 + 20 * tw * th), asked = g.upload(places_of()), glints = g.buffer(16 + 8192 * 80 + tw * th * 128 + ((W + 127) / 128) * ((H + 127) / 128) * 4096);
      pool[36] = g.image(pw, ph, f16), pool[37] = g.image(pw, ph, VK_FORMAT_R32_SFLOAT);
      pool[32] = g.image((W + 63) / 64 * 8, (H + 63) / 64 * 8, f32), pool[33] = g.image(W, H, f16), pool[34] = g.image((W + 63) / 64 * 64, (H + 63) / 64 * 64, f16), pool[35] = g.image((W + 63) / 64 * 64, (H + 63) / 64 * 64, f16);
    }
    clear(sum);
    const char* file = "tiles.slang"; const std::string more = set.count("def") ? " -D" + set["def"] : "";
    p.b[0] = pool[27].slot, p.b[1] = pool[28].slot, p.b[2] = pool[29].slot, p.b[3] = pool[30].slot, p.c[0] = pool[31].slot, p.c[1] = pool[36].slot, p.c[2] = pool[37].slot, p.c[3] = pool[22].slot, p.list = lists.a, p.places = asked.a, p.glints = glints.a; const float glint = number("glint", 4);  // light above so many times the mean around it goes apart; 0: none does
    { Push t = p; t.a[0] = near.slot, t.a[1] = far.slot, t.a[2] = discs.slot, t.a[3] = mirror.slot, t.b[3] = pool[36].slot, t.c[1] = shift.slot, t.c[3] = own.slot, t.f[1] = number("from", 1.7f), t.f[2] = number("to", 2.7f), t.g[0] = 1; g.once([&](VkCommandBuffer c) { run(c, file, "csTake", t, pw / 8, ph / 8); }); }
    const auto copy = [&](VkCommandBuffer c, const Image& from, const Image& to) { VkImageCopy r{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {pw, ph, 1}}; g.barrier(c), vkCmdCopyImage(c, from.i, VK_IMAGE_LAYOUT_GENERAL, to.i, VK_IMAGE_LAYOUT_GENERAL, 1, &r), g.barrier(c); };
    g.once([&](VkCommandBuffer c) { copy(c, pool[27], pool[34]), copy(c, pool[31], pool[35]); });            // the view as it is before its bright things are taken out
    const auto frame = [&](VkCommandBuffer c, const auto& mark) {
      copy(c, pool[34], pool[27]), copy(c, pool[35], pool[31]), mark(c, "(study)");
      { Push z = p; z.a[0] = 0; run(c, file, "csCount", z, 1, 1); }
      if (glint > 0) {
        Push z = p; z.a[0] = pool[32].slot, z.f[0] = glint, z.f[1] = number("gfrom", 2.5f), z.f[2] = number("gto", 5), z.f[3] = number("gleast", .01f);
        run(c, file, "csMean", z, pw / 8, ph / 8), run(c, file, "csGlint", z, pw / 8, ph / 8);
        mark(c, "glints");
      }
      for (U l = 1; l < 7; ++l) { Push m = p; m.a[0] = l; run(c, file, "csLess", m, ((pw >> l) + 7) / 8, ((ph >> l) + 7) / 8); }
      mark(c, "copies");
      Push s = p; s.a[3] = tw * th;
      s.a[0] = pool[22].slot, s.f[3] = number("wide", 1), run(c, file, "csHold", s, tw, th);
      s.a[1] = pool[19].slot, s.f[0] = number("reach", 130), s.f[1] = number("every", 8), s.f[2] = number("more", 20), run(c, file, "csReach", s, tw / 8 + 1, th / 8 + 1);
      std::swap(s.a[0], s.a[1]), run(c, file, "csClass", s, tw / 8 + 1, th / 8 + 1);
      if (glint > 0) { Push z = s; z.a[0] = 1, run(c, file, "csSow", z, tw / 64 + 1, th / 64 + 1), z.a[0] = 0, run(c, file, "csSow", z, tw / 8 + 1, th / 8 + 1); }
      run(c, file, "csCount", s, 1, 1);
      mark(c, "tiles");
      s.a[0] = pool[15].slot, s.a[1] = pool[16].slot, s.a[2] = pool[17].slot, s.step = pool[18].slot | pool[20].slot << 8 | pool[21].slot << 16;
      s.f[0] = number("bias", 0), s.f[1] = number("from", 1.7f), s.f[2] = number("to", 2.7f), s.f[3] = number("slack", .25f), s.g[0] = number("n", 8), s.g[1] = number("mirror", 2), s.g[2] = number("half", 5), s.g[3] = number("start", 3);
      if (set.count("steps")) s.seed = sum.slot;
      run(c, file, "csSharp", s, 0, 0, "", false);
      run(c, file, "csAsk", s, 1, 0, "-DSTEP=0" + more);
      mark(c, "each");
      Push h = s; h.a[0] = pool[23].slot, h.a[1] = pool[24].slot, run(c, file, "csAsk", h, 2, 0, "-DSTEP=1" + more);
      mark(c, "half");
      h.a[0] = pool[25].slot, h.a[1] = pool[26].slot, run(c, file, "csAsk", h, 3, 0, "-DSTEP=2" + more);
      mark(c, "quarter");
      if (glint > 0) { Push z = s; z.a[0] = pool[33].slot, z.g[0] = number("gspread", .08f), run(c, file, "csLit", z, 4, 0); mark(c, "lit"); }
      s.a[3] = glint > 0 ? pool[33].slot : 0;
      if (set.count("steps")) return;
      for (U k = 0; k < 4; ++k) s.b[k] = pool[23 + k].slot;
      s.seed = sum.slot, run(c, file, "csTogether", s, gx(), gy());
      mark(c, "together");
    };
    if (const U times = U(number("time", 0))) timed(name, times, frame);
    g.once([&](VkCommandBuffer c) { frame(c, [](VkCommandBuffer, const char*) {}); });
    { Buffer to = g.buffer(96, true); g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, 80}, q{0, 80, 16}; vkCmdCopyBuffer(c, lists.b, to.b, 1, &r), vkCmdCopyBuffer(c, glints.b, to.b, 1, &q); }); const U* n = static_cast<const U*>(to.p); std::cout << "{\"tiles\":[" << n[3] << "," << n[7] << "," << n[11] << "," << n[15] << "],\"glints\":" << n[20] << ",\"in tiles\":" << n[19] << ",\"of\":" << tw * th << "}\n"; g.free(to); }
  } else fail("no such form: " + kind);
  auto v = g.read(sum, 4);
  double lost = 0;
  for (std::size_t k = 0; k < v.size(); k += 4) { const float by = v[k + 3] > 0 ? 1 / v[k + 3] : 0; for (int a = 0; a < 3; ++a) v[k + a] *= by; lost += v[k + 3]; }
  std::cout << "{\"form\":\"" << name << "\",\"found\":" << lost / double(W) / H << "}\n";
  std::ofstream o(out + "." + name + ".f32", std::ios::binary);
  o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4));
}
