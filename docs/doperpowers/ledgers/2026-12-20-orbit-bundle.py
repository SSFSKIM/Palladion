"""Assemble a separate native comparison TU; no source-tree writes or shader edits."""
import hashlib
from pathlib import Path
import sys


def pinned(path, blob):
    data = path.read_bytes()
    header = f"blob {len(data)}\0".encode()
    if hashlib.sha1(header + data).hexdigest() != blob:
        raise ValueError(f"{path}: expected git blob {blob}")
    return data.decode()


def once(s, a, b):
    if s.count(a) != 1:
        raise ValueError(f"expected one {a!r}")
    return s.replace(a, b)


def between(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]


def adapter(h):
    # Reuse attachment, pin, bump, key and interval code, not the 4K proof.
    s = h[h.index("#include") : h.index("// Strip cards")]
    s += between(h, "// Zero-based draw.", "// A half-space")
    s += h[h.index("inline std::string id"):]
    s = once(s, "2592, 1408, 416, 448", "1296, 632, 176, 296")
    s = once(s, "256 * row, 256 * row", "192 * row, 320 * row")
    s = once(s, "U y = 256", "U y = 192")
    s = once(s, "5, 403520", "5, 469056")
    s = once(s, "260, 206912", "324, 223296")
    s = s.replace('".orbit.', '".orbit.label.')
    s = once(s, "c.width == 3840 && c.height == 2160 && c.pipelines.size() >= 2",
             "c.width == 1920 && c.height == 1080 && c.pipelines.size() >= 3")
    s = once(s, "    if (build && i >= 2 && i <= 4) continue; // no glyph inputs on this fixture\n", "")
    s = once(s, "  e->end();", """  if (build) {
    require(!v.glyphs.empty());
    p.glyphs = addr(2);
    p.curves = addr(3);
    p.words = addr(4);
    p.draw = 0;
    e->draw(c.pipelines[2], &p, sizeof p, U(v.glyphs.size() * 6));
    if (counters) {
      ++counters->view_draws;
      counters->view_triangles += v.glyphs.size() * 2;
    }
  }
  e->end();""")
    # Full and clipped guards now run once on actual FrameData before instantiate.
    return once(s, between(s, "    copy.exec.sizes =", "    copy.exec.record ="), "")


def pair(label):
    s = label[:label.index("TEST(OrbitLabel,")]
    s += """void make_edit(const std::shared_ptr<const scene::FrameDescription>& seed,
               std::shared_ptr<const scene::FrameDescription>& edit) {
"""
    s += between(label, "  ASSERT_TRUE(seed &&", "  for (const auto& source :")
    s = once(s, "  const auto edit = b.finish();", "  edit = b.finish();")
    # Also keep the original CPU-only prepared-support test in this binary.
    return s + "}\n" + label[label.index("TEST(OrbitLabel,"):]


def graph(p):
    # Keep the real graph execution, retries, dual readback and splice. No
    # unrelated 320px or 4K tests are registered on this target.
    s = p[:p.index("enum class Shot")]
    s += between(p, "struct Args {", "// The producer still renders all eight")
    s += between(p, "void exact(", "// Never accept a partial measurement:")
    s += between(p, "void splice(", "TEST(ViewOrbitCpu,")
    s = once(s, '#include "orbit4.h"', "")
    s = once(s, "width = 320, height = 180", "width = 1920, height = 1080")
    s = once(s, "std::optional<orbit::Arm> revision;", """std::optional<orbit::Arm> revision;
  bool lowered = false;""")
    s = once(s, "  ASSERT_TRUE(resolved) << why;", r"""  ASSERT_TRUE(resolved) << why;
  std::cout << "label graph_preset=" << resolved->key.hex() << '\n';""")
    s = once(s, "  if (cycle.revision) orbit::certify(*data.view, orbit::Arm::Strips);", """
  ASSERT_TRUE(data.view && data.view->source == source);
  const auto& prepared = data.view->view3d;
  ASSERT_EQ(prepared.meshes.size(), orbit::triangles.size());
  ASSERT_EQ(prepared.opaque, (std::vector<U>{0,1,2,3,4}));
  ASSERT_EQ(prepared.translucent, (std::vector<U>{5,6,7,8,9,10,11,12}));
  for (U i = 0; i < prepared.meshes.size(); ++i)
    ASSERT_EQ(data.view->mesh(i).index_count, orbit::triangles[i] * 3);
  if (cycle.revision) {
    ASSERT_EQ(cycle.position, 51u);
    ASSERT_TRUE(cycle.lowered || *cycle.revision == orbit::Arm::Full);
    ASSERT_NO_FATAL_FAILURE(orbit_label::check(prepared, cycle.lowered));
    ASSERT_FALSE(::testing::Test::HasFailure());
  }
""")
    # The original split expectation is for 320 or 4K. At 1080p require
    # consistent cuts for every exposure step without guessing a tuning value.
    s = once(s, between(s, "    const bool expect_split =", "  }\n  if (fold == Fold::Swept)"),
             """    ASSERT_TRUE(split == 0 || split == u.judged.size());
""")
    s = once(s, "  a.frame->release();", """  a.frame->release();
  const auto geometry = orbit::bill(cycle.revision.value_or(orbit::Arm::Full));
  ASSERT_EQ(result.views, result.attempts * steps);
  ASSERT_EQ(result.work.view_draws, A(result.views) * (geometry.draws + 1));
  ASSERT_EQ(result.work.view_triangles, A(result.views) * (geometry.faces + 2 * prepared.glyphs.size()));""")
    return s


def generate(tests, out):
    here = Path(__file__).parent
    p = pinned(tests / "pixels.cpp", "b5554d2cb882091af90580f2881f1303c7f14453")
    h = pinned(tests / "orbit4.h", "c14fba1433df0632a58c2d7d584377f26e48c190")
    label = pinned(here / "2026-12-20-orbit-label.cpp", "45e4c3c37d0e0f1194477f8e50f5c57b63739075")
    driver = Path(__file__).with_suffix(".inc").read_text()
    launch = between(p, "  // Never compare a trace", "  for (auto shot :")
    launch = once(launch, "  PLD_GPU_OPEN(d, tk::options());", """  auto opts = tk::options();
  opts.reclaimThread = false;
  PLD_GPU_OPEN(d, opts);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d));""")
    driver = once(driver, "  // INSERT_NATIVE_SETUP", launch)
    if out.name != "orbit_bundle.generated.cpp":
        raise ValueError(out)
    out.write_text("#include <filesystem>\n#include <fstream>\n" +
                   pair(label) + adapter(h) + graph(p) + driver)


if __name__ == "__main__":
    generate(*map(Path, sys.argv[1:]))
