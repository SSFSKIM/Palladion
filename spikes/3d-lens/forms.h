// The forms: which kernels, in which order.
inline void Study::form(const std::string& kind, const std::string& name, std::map<std::string, std::string>& set) {
  const auto number = [&](const char* k, float other) { return set.count(k) ? std::stof(set[k]) : other; };
  Push p = push();
  p.a[0] = sum.slot, p.b[0] = near.slot, p.b[1] = far.slot, p.b[2] = discs.slot;
  if (kind == "rays") {  // rays through the lens in the middle of the shutter; light=view: looked up where the view shows the point
    clear(sum);
    const U n = U(number("n", 64)); p.a[3] = U(number("view", 1)); p.f[0] = number("tol", 1);
    for (U k = 0; k < n; k += 16) { p.a[1] = std::min(16u, n - k), p.a[2] = k; g.once([&](VkCommandBuffer c) { run(c, "forms.slang", "csRays", p, gx(), gy()); }); }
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
    g.once([&](VkCommandBuffer c) {
      for (U l = 1; l < mips; ++l) { Push m = p; m.c[0] = l; run(c, "forms.slang", "csLess", m, ((W >> l) + 7) / 8 + 1, ((H >> l) + 7) / 8 + 1); }
      Push t = p;
      t.c[0] = pool[6].slot, t.c[1] = pool[7].slot, t.f[0] = number("reach", 130);
      run(c, "forms.slang", "csTiles", t, W / 128 + 1, H / 128 + 1), run(c, "forms.slang", "csReach", t, W / 128 + 1, H / 128 + 1);
      Push s = p;
      s.c[0] = pool[5].slot, s.c[1] = pool[7].slot, s.c[2] = mips, s.f[0] = number("bias", 0), s.f[1] = number("from", 2), s.f[2] = number("to", 5);
      run(c, "forms.slang", "csSeek", s, gx(), gy());
    });
    if (set.count("steps")) save(sum, name + ".steps");
    p.c[0] = pool[5].slot;
    g.once([&](VkCommandBuffer c) { run(c, "forms.slang", "csTogether", p, gx(), gy()); });
  } else fail("no such form: " + kind);
  auto v = g.read(sum, 4);
  double lost = 0;
  for (std::size_t k = 0; k < v.size(); k += 4) { const float by = v[k + 3] > 0 ? 1 / v[k + 3] : 0; for (int a = 0; a < 3; ++a) v[k + a] *= by; lost += v[k + 3]; }
  std::cout << "{\"form\":\"" << name << "\",\"found\":" << lost / double(W) / H << "}\n";
  std::ofstream o(out + "." + name + ".f32", std::ios::binary);
  o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4));
}
