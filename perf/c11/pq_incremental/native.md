# Raw overlay fixture: same private pin, both native backends

The **untimed** fixture is not the corpus replay. At reviewed commit
a702f5cde573b29d90b0c9266e68b6cd685fb67b on 112eacf54, build from
cpp/render/overlay2d/tests/pq_y5 with the opt-in check.sh. No scheduling,
keys, shader or default in production was changed. Run only in a booked,
dedicated checkout with its own PALLADION_RUNTIME_DIR inside tools/env:

```sh
d=cpp/render/overlay2d/tests/pq_y5
bash "$d/check.sh" build
bash "$d/check.sh" "$executor" "$PALLADION_RUNTIME_DIR/artifacts"
```

The checked-in runner produces a raw Y5 record (four 32-bit words per
pixel, no ID plane) from a shared base plus a packed replacement, then
compares the consumer output to a separate fresh producer. One 451×49
fixture, 12 captures, fractional moves, return to base, bit 31, cropped
edges, rebind, clears, fresh fallback and lifecycle checks. For both
runs the runner printed **checked 1060752 raw Y5 words, 7 patches, 11
clears**. Both completed one PqOverlay.Device testcase under validation
with zero XML failures/errors/skips, and the two script invocations on
each host returned zero.

* Vulkan: the 2D lead ran on NVIDIA L4, driver 615.71.10, Vulkan 1.4.351,
  2026-12-16 14:35:10–14:37:01 UTC. Verified from the operator's build
  and battery excerpt and XML summary, not a second launch here.
* Metal: 20261216-1653Z-mini-y5-b1b06696. Dedicated mini checkout
  synced by commit, 16:53:45–16:55:15 UTC on the same date. Apple M2 Pro,
  Metal 4, macOS 27.0 build 26A428. Metal API and GPU validation explicitly
  enabled. The linker ignored duplicate BLAKE3 and trace libraries (a
  warning, not a validation diagnostic). Metal log SHA256
  349583bf9786a0d2b90dc0537ee6a36a50bf46e937e818c972ff919aaf7b7297;
  metal-run1.xml 9f314483a44fa505315789347dd8ed0eb9be9b27b088f93b293e7e157fbdca9a.
  The isolated checkout was removed after the result and digest checks.

This compares each native backend **to itself fresh**, not Metal to Vulkan.
No inference to time, to future policies, arbitrary clips, picking or a
general file path. Real-package and membership studies in this directory
are separate CPU trials. See the private 308c633e4 MVT.md for a distinct
software-Vulkan workload; neither it nor this branch replaced the reviewed
native head.
