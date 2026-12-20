"""Standalone target for the same 1080p scene. Do not patch the other executable."""
from pathlib import Path
import hashlib
import runpy
import sys


def generate(tests, out):
    here = Path(__file__).resolve().parent
    bundle = here.parent / "2026-12-20-orbit-bundle.py"
    data = bundle.read_bytes()
    if hashlib.sha1(f"blob {len(data)}\0".encode()+data).hexdigest() != "4e8089de25fb42fb2e52b58299c45b9a90138c87":
        raise ValueError("expected 81efdcad7 bundle helpers")
    api = runpy.run_path(str(bundle))
    pinned, once, between = (api[k] for k in ("pinned", "once", "between"))
    driver = pinned(bundle.with_suffix(".inc"), "6d4ab28b1e80463be78fc2fac02dc993631b8020")
    pixels = pinned(tests / "pixels.cpp", "b5554d2cb882091af90580f2881f1303c7f14453")
    h = pinned(tests / "orbit4.h", "c14fba1433df0632a58c2d7d584377f26e48c190")
    label = pinned(here.parent / "2026-12-20-orbit-label.cpp", "45e4c3c37d0e0f1194477f8e50f5c57b63739075")
    control = pinned(tests.parents[3] / "shaders/view3d/control.slang",
                     "d2e4e12e6ac9d8aeb0a80ad87cfec44ca4e812bc")
    if between(control, "uint code(", '[shader("compute")]') not in (here/"orbit_transfer.slang").read_text():
        raise ValueError("output transfer function drift")

    # Retain unmodified dense replay/encode and root consumption for the oracle.
    src = api["graph"](pixels)
    src = once(src, "struct Cycle {", (here/"graph.inc").read_text()+"\nstruct Cycle {")
    src = once(src, "  bool lowered = false;", """  bool lowered = false;
  std::optional<orbit_patch::Request> transfer;""")
    src = once(src, "  Intervals gpu;", """  Intervals gpu;
  A consumed = 0;""")
    stock = between(src, "  if (arithmetic == Arithmetic::Default)", "  auto registry = r.freeze();")
    src = once(src, stock, """  if (cycle.transfer) {
    ASSERT_TRUE(cycle.revision && cycle.enabled && cycle.history && !cycle.previous);
    ASSERT_TRUE(arithmetic==Arithmetic::Pinned && fold==Fold::Whole && !cycle.capture_large);
    narrow::install(r,*cycle.transfer,desc,y);
  } else {
""" + stock + "  }\n")
    src = once(src, "  const auto& need = inst.instance->units.front().reservation;", """
  if (cycle.transfer && trace) {
    // Pure layout control: no admission, submission, or synthetic GPU results.
    const auto& unit=inst.instance->units.front();
    ASSERT_EQ(unit.recycling.views,steps);
    ASSERT_EQ(unit.judged.size(),steps);
    narrow::layout(unit,*ctx.plan,*cycle.transfer,false);
    result.consumed=cycle.transfer->roots();
    return;
  }
  const auto& need = inst.instance->units.front().reservation;""")
    # Intake exists until wait returns. Neither a borrowed slot address nor a
    # provisional result is delivered. A carried ID keeps its host copy.
    old = between(src, "  const U pixels = result.width * result.height;", "  result.charge =")
    src = once(src, old, """  const bool carried = !result.entity.empty();
  std::optional<orbit_patch::Intake> intake;
  if (cycle.transfer) {
    narrow::layout(u,*ctx.plan,*cycle.transfer,carried);
    intake.emplace(orbit_patch::Intake{*cycle.transfer});
    intake->begin(result,carried);
    result.width=cycle.transfer->box.w;
    result.height=cycle.transfer->box.h;
  }
  const U pixels = result.width * result.height;
  if (!intake) {
    if (!cycle.capacity_only) {
      result.rgba8.resize(pixels*4);
      result.linear.resize(pixels*4);
    }
    result.entity.resize(pixels);
  }
  U copied = carried ? 2u : 0u;
""")
    src = once(src, "      if (form != output && form != regions::kPicking) continue;", """      if (intake) {
        const bool picking=form==narrow::ids;
        if (!picking && form!=narrow::color(intake->r)) continue;
        intake->take(picking,rec->readback(i),result);
        if (picking) id_segment=k;
        continue;
      }
      if (form != output && form != regions::kPicking) continue;""")
    src = once(src, "  ASSERT_EQ(copied, cycle.capacity_only ? 2u : 3u);", """  if (intake) {
    ASSERT_TRUE(intake->complete());
    result.consumed+=intake->copied;
  } else {
    ASSERT_EQ(copied, cycle.capacity_only ? 2u : 3u);
  }""")
    src = once(src, "if (form == regions::kPicking) carry_pick = true;",
               "if (form == regions::kPicking || form == narrow::ids) carry_pick = true;")
    src = src[:src.index("void exact(")]
    # Keep the same matching validated device pair. Legacy finish already
    # waits for the capture submission; don't read the legacy frame target.
    launch = between(pixels, "  // Never compare a trace", "  for (auto shot :")
    launch = once(launch, "  PLD_GPU_OPEN(d, tk::options());", """  auto opts = tk::options();
  opts.reclaimThread = false;
  PLD_GPU_OPEN(d, opts);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d));""")
    common = between(driver, "using Bytes8", "Bytes8 gather(")
    common += between(driver, "void make_donor(", "// Each file is staged")
    common = once(common, "(void)legacy.read(legacy.render(input));", "(void)legacy.render(input);")
    native = once((here/"native.inc").read_text(), "  // INSERT_NATIVE_SETUP", launch)
    if out.name != "transfer.generated.cpp":
        raise ValueError(out)
    out.write_text('#ifdef PLD_ORBIT_GATHER\n#include "palladion/shaders/pld_orbit_donor.h"\n#endif\n' +
                   '#include "rect.h"\n#include "palladion/shaders/pld_orbit_transfer.h"\n' +
                   '#include "palladion/render/tier0/overlay.h"\n#include "palladion/render/tier0/strips.h"\n' +
                   api["pair"](label) + api["adapter"](h) + src + common + native)


if __name__ == "__main__":
    generate(*map(Path,sys.argv[1:]))
