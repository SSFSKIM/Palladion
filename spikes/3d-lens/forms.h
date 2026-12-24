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
  } else fail("no such form: " + kind);
  auto v = g.read(sum, 4);
  double lost = 0;
  for (std::size_t k = 0; k < v.size(); k += 4) { const float by = v[k + 3] > 0 ? 1 / v[k + 3] : 0; for (int a = 0; a < 3; ++a) v[k + a] *= by; lost += v[k + 3]; }
  std::cout << "{\"form\":\"" << name << "\",\"found\":" << lost / double(W) / H << "}\n";
  std::ofstream o(out + "." + name + ".f32", std::ios::binary);
  o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4));
}
