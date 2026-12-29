import os
import sys
R=sys.argv[1].rstrip("/")+"/"
def sub(f,*pairs):
    p=R+f; s=open(p).read()
    for a,b in pairs:
        if b in s: continue
        assert s.count(a)==1,(f,s.count(a),a); s=s.replace(a,b)
    open(p,"w").write(s)
sub("cpp/render/loop/src/engine.cpp",
 ("  c.preset = d.preset ? d.preset.get() : j.preset.get();\n","  c.preset = d.preset ? d.preset.get() : j.preset.get();\n  c.time_each_pass = std::getenv(\"PLD_PASSES\") != nullptr;\n"),
 ("  rec->onDone([in = inbox_, wt](const gpu::Completion& c) {\n    auto tr = wt.lock();\n    if (!tr) return;\n","""  rec->onDone([in = inbox_, wt, raw](const gpu::Completion& c) {
    auto tr = wt.lock();
    if (!tr) return;
    if (std::getenv("PLD_PASSES")) {
        const auto& unit = tr->inst->units[tr->unit];
        if (std::getenv("PLD_SLOTS") && tr->pos == 7) {
          std::string all;
          for (std::uint32_t k = 0; k < unit.graph.slots.size(); ++k) {
            const auto& d = unit.graph.slots[k];
            const std::uint64_t n = d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) * std::max(1u, std::uint32_t(d.texture.samples)) : d.bytes;
            if (n >= 4u << 20) all += "SLOT " + std::to_string(tr->unit) + " " + std::to_string(n) + " " + std::to_string(int(d.own)) + " " + (k < unit.labels.slots.size() ? unit.labels.slots[k] : "?") + "\\n";
          }
          std::fputs(all.c_str(), stderr);
        }
        std::optional<std::uint32_t> open;
        std::string name, out;
        for (std::uint32_t p = 0; p < unit.passes.size(); ++p) {
          if (unit.passes[p].kind != graph::PassSite::Kind::Timestamp) {
            if (open && unit.passes[p].kind == graph::PassSite::Kind::Work) name = unit.labels.passes.at(p);
          } else if (!open) open = p;
          else {
            const auto from = raw->timestamp(*open), to = raw->timestamp(p);
            if (from && to && *from != gpu::kTimestampNotYet && *to != gpu::kTimestampNotYet) out += "PASS " + std::to_string(tr->pos) + " " + std::to_string(*to - *from) + " " + name + "\\n";
            open.reset();
          }
        }
        std::fputs(out.c_str(), stderr);
    }
"""))
sub("cpp/daemon/jobs/src/loop_request.cpp",("  gpu::DeviceOptions o;\n","  gpu::DeviceOptions o;\n  o.timestampsPerList = 4096;\n"))
sub("cpp/render/view3d/src/crowd.cpp",("/ kRows * kRows);\n","/ kRows * kRows);\n  if (const char* e = std::getenv(\"PLD_ROOM\")) h.room = std::min(h.room, U(std::atoi(e)) / 64 * 64);\n  if (const char* e = std::getenv(\"PLD_LARGEST\")) h.largest = float(std::atof(e));\n"))
