// The call family of the room model. No device or threads: one history per path through a small partial order.
// The differential consumes the very same paths, including their replies and the callbacks each step owes.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// ---- call-model sources: begin
namespace palladion::gpu::roomcalls {

// One shared credit scope. Units of 256 KiB. A pair of already admitted frames (A older than B), occasionally a
// successor C admitted after B ends. Each makes up to three calls. There is at most one maker, split at its reserve
// or the driver's refusal. No idle match, loan, readback or speculative free here: the other family covers those.
// Keep concurrent calls on a frame separate from its outstanding growth, its current refusal and all old tickets.
// Event numbers, not frame numbers or equal samples, identify calls, callbacks and refusal records.
constexpr int kSteps = 16, kOwners = 3;
enum Op { Stream, Record, GrowBytes, ParkReserved, ParkMade, Finish, Cut, Register, Release, Admit };
enum Reply {
    Ok, WaitBudget, WaitGrowth, WaitDevice, WaitBound, WaitFrame, HolderEnds, Never, Granted, Waiting, Refused,
    NotRegistered, Invalid
};
inline const char* name(Reply r) {
    constexpr const char* names[] = {"ok", "Wait(Budget)", "Wait(Growth)", "Wait(Device)", "Wait(Bound)",
                                    "Wait(Frame)", "AHolderEnds", "Never", "Granted", "Waiting", "Refused",
                                    "registration declined", "invalid"};
    return names[r];
}
inline const char* name(Op op) {
    constexpr const char* names[] = {"stream", "record", "grow", "park Reserved", "park Made", "finish", "cut",
                                    "register", "end", "admit"};
    return names[op];
}
struct Event {
    Op op;
    int owner, size;  // Register: index of the placement whose ticket it uses
    unsigned after;
};
struct Program {
    std::string name;
    int limit = 8;
    bool child = true, record = false, capped = false, textures = false;
    std::array<int, kOwners> initial{4, 4, -1};  // -1 absent
    std::vector<Event> steps;

    explicit Program(std::string label) : name(std::move(label)) {}
    int add(Op op, int i, int size = 0, unsigned after = 0) {
        steps.push_back({op, i, size, after});
        return int(steps.size()) - 1;
    }
    unsigned all() const { return (1u << steps.size()) - 1; }
    void then(Op op, int i, int size = 0) { add(op, i, size, all()); }
};
inline unsigned bit(int id) { return 1u << id; }

// Generates partial orders, not a random walk. Every linear extension, including every prefix and both orders of
// the final releases, is checked. Only replay on the trace device samples. The histories named after the reads
// pin the edges where a reply used to disagree; none supplies the reply.
inline std::vector<Program> programs() {
    std::vector<Program> out;
    auto close = [&](Program p) {
        const unsigned last = p.all();
        for (int i = 0; i < 2; ++i) p.add(Release, i, 0, last);
        out.push_back(std::move(p));
    };
    for (bool rec : {false, true}) {
        const std::string arm = rec ? " record" : " stream";
        for (bool cut : {false, true}) {
            Program p((cut ? "read 5 B" : "read 5 A") + arm);
            p.child = false, p.limit = 12, p.record = rec, p.capped = !cut;
            p.then(cut ? ParkReserved : ParkMade, 0, 2);
            if (cut) p.then(Cut, 0, 8);
            const unsigned start = p.all();
            if (cut) p.add(GrowBytes, 0, 1, start);
            p.add(GrowBytes, 1, cut ? 1 : 4, start);
            const int finish = p.add(Finish, 0, 0, start);
            p.add(Register, 0, finish, bit(finish));
            close(p);
        }
        for (bool cut : {false, true}) {
            Program p("end during own call" + arm + (cut ? " cut" : " device"));
            p.child = false, p.limit = 12, p.record = rec, p.capped = !cut;
            p.then(cut ? ParkReserved : ParkMade, 0, 2);
            if (cut) p.add(Cut, 0, 8, bit(0));
            p.add(Release, 0, 0, bit(0));
            p.then(Finish, 0);
            p.then(Release, 1);
            out.push_back(p);
        }
    }
    {
        Program p("D14 cut then retry");
        p.child = false, p.limit = 12;
        p.then(ParkReserved, 0, 2);
        p.then(Cut, 0, 5);
        p.then(Finish, 0);
        p.then(Register, 0, 2);
        p.then(Stream, 0, 2);
        close(p);
    }
    {
        Program p("read 1 #2 stale registration");
        p.initial[1] = 0;
        const int t = p.add(Stream, 1, 4);
        p.then(GrowBytes, 1, 4);
        const unsigned ready = p.all();
        p.add(GrowBytes, 1, 2, ready);
        p.add(Register, 1, t, ready);
        p.add(GrowBytes, 0, 2, ready);
        close(p);
    }
    {
        Program p("grow while told");
        p.add(Stream, 1, 1);
        p.add(GrowBytes, 0, 2);
        p.then(Stream, 0, 1);
        p.then(GrowBytes, 0, 1);
        p.then(Release, 1);
        p.then(Admit, 2, 2);
        p.then(Stream, 2, 1);
        p.then(Release, 2);
        p.then(Release, 0);
        out.push_back(p);
    }
    // Frame credit is full. The recording needs scratch, the region needs stream; these frames were admitted
    // with another kind. A second request and the earlier ticket's registration may pass one another.
    for (Op a : {Stream, Record, GrowBytes})
        for (Op b : {Stream, Record, GrowBytes}) {
            Program p(std::string("second request ") + name(a) + "/" + name(b));
            p.textures = true;
            for (int i : {0, 1}) {
                const int first = p.add(i ? Record : Stream, i, 1);
                p.add(Register, i, first, bit(first));
                p.add(i ? b : a, i, 1, bit(first));
            }
            close(p);
        }
    return out;
}

enum Callback { Quiet, Called, GrantedLater = 10, RefusedLater = 100 };
struct Observation {
    Reply reply = Ok;
    std::array<Callback, kSteps> callbacks{};
    int used = 0;
};
struct Ticket {
    Reply kind = Ok;
    int subscription = -1;
    bool ready = false;
};
struct Holder {
    int credit = -1, growth = -1, refusal = -1;
    bool told = false;
};
struct State {
    std::array<Holder, kOwners> frames{};
    std::array<Ticket, kSteps> tickets{};
    int limit = 0, maker = -1;
    Observation answer;
    std::string failure;

    explicit State(const Program& p) : limit(p.limit) {
        for (int i = 0; i < kOwners; ++i) frames[i].credit = p.initial[i];
    }
    int used() const {
        int n = 0;
        for (const auto& f : frames)
            if (f.credit > 0) n += f.credit;
        return n;
    }
    bool growing() const {
        for (const auto& f : frames)
            if (f.growth >= 0) return true;
        return false;
    }
    void mark(const Program& p, int i, bool root) {
        for (int j = 0; j < int(p.steps.size()); ++j) {
            Ticket& t = tickets[j];
            if (p.steps[j].owner == i || (root && (t.kind == WaitBudget || t.kind == WaitGrowth))) t.ready = true;
        }
    }
    void callback(int j, Callback what) {
        if (answer.callbacks[j] != Quiet) failure = "callback twice";
        answer.callbacks[j] = what;
    }
    void complete(const Program& p, int i, bool grant) {
        Holder& f = frames[i];
        callback(f.growth, grant ? GrantedLater : RefusedLater);
        if (grant) f.credit += p.steps[f.growth].size;
        f.growth = -1;
        mark(p, i, true);
    }
    void wake(const Program& p) {
        for (int j = 0; j < int(p.steps.size()); ++j) {
            Ticket& t = tickets[j];
            if (!t.ready || t.subscription < 0) continue;
            callback(t.subscription, Called);
            t.subscription = -1;
            Holder& f = frames[p.steps[j].owner];
            if (f.refusal == j && !f.told) f.refusal = -1;
        }
    }
    // One node: at its full limit every positive need is an obstacle. A growth has precedence over a placement
    // for the stall judgement, but serving the growth does not clear a told refusal beside it.
    bool stalled() const {
        if (maker >= 0 || used() < limit) return false;
        int holders = 0;
        for (const Holder& f : frames) {
            if (f.credit <= 0) continue;
            ++holders;
            if (f.growth < 0 && !f.told && (f.refusal < 0 || tickets[f.refusal].ready)) return false;
        }
        return holders >= 2;
    }
    bool circle() const {
        for (const Holder& f : frames)
            if (f.credit > 0 && f.growth < 0) return false;
        return true;
    }
    void pass(const Program& p) {
        for (int i = 0; i < kOwners; ++i) {
            const int g = frames[i].growth;
            if (g < 0) continue;
            if (used() + p.steps[g].size > limit) break;
            complete(p, i, true);
        }
        wake(p);
        if (!stalled()) return;
        if (circle()) {
            for (int i = kOwners; i-- > 0;)
                if (frames[i].growth >= 0) {
                    complete(p, i, false);
                    wake(p);
                    return;
                }
        }
        for (int i = 0; i < kOwners; ++i) {
            Holder& f = frames[i];
            if (f.credit <= 0 || f.growth >= 0) continue;
            f.told = true;
            for (int j = 0; j < int(p.steps.size()); ++j) {
                Ticket& t = tickets[j];
                if (p.steps[j].owner == i && t.subscription >= 0) {
                    callback(t.subscription, Called);
                    t.subscription = -1;
                }
            }
        }
    }
    Reply step(const Program& p, int id) {
        const auto [op, i, n, after] = p.steps[id];
        Holder& f = frames[i];
        if (op == Register) {
            Ticket& t = tickets[n];
            if (t.kind == Ok) return NotRegistered;  // no ticket on an own event
            t.subscription = id;
            return Ok;
        }
        if (op == Admit) {
            if (used() + n > limit) failure = "inadmissible successor";
            f.credit = n;
            return Ok;
        }
        if (op == Cut) {
            limit = n;
            for (int j = 0; j < kOwners; ++j) mark(p, j, true);
            return Ok;
        }
        f.refusal = -1, f.told = false;
        if (op == Release) {
            if (f.growth >= 0) complete(p, i, false);
            mark(p, i, true);
            f.credit = -1;
            return Ok;
        }
        if (op == ParkMade || op == ParkReserved) {
            maker = id;
            return Ok;
        }
        if (op == Finish) {
            const Event& e = p.steps[maker];
            maker = -1;
            if (f.credit < 0) return Never;
            // The driver refused the Normal make (its recovery now due), or the cut undid it (the marks
            // from before the cut). Either way the ticket is runnable; neither is a new wait in the stall.
            const Reply r = e.op == ParkMade ? WaitDevice : WaitBound;
            tickets[id] = {r, -1, true};
            return r;
        }
        if (op == GrowBytes) {
            if (f.growth >= 0 || f.credit + n > limit) return Refused;
            if (growing() || used() + n > limit) {
                f.growth = id;
                return Waiting;
            }
            f.credit += n;
            mark(p, i, false);
            return Granted;
        }
        if (n > f.credit) {
            tickets[id] = {WaitFrame};
            f.refusal = id;
            return WaitFrame;
        }
        if (f.credit + n > limit) return Never;
        if (used() + n <= limit && !growing()) {
            f.credit += n;
            return Ok;
        }
        f.refusal = id;
        tickets[id] = {growing() ? WaitGrowth : WaitBudget};
        if (stalled() && !circle()) {
            f.told = true;
            tickets[id] = {};
            return HolderEnds;
        }
        return tickets[id].kind;
    }
};

struct History {
    std::vector<int> order;
    std::vector<Observation> observed;
};
struct Result {
    uint64_t states = 0, transitions = 0, schedules = 0;
    std::string failure;
};
template <class Visit>
Result explore(const Program& p, Visit visit) {
    Result r;
    History h;
    if (p.steps.size() > kSteps) return {0, 0, 0, "too many steps"};
    auto walk = [&](auto& self, unsigned done, const State& s) -> void {
        ++r.states;
        if (!s.failure.empty() && r.failure.empty()) r.failure = p.name + ": " + s.failure;
        if (done == p.all()) {
            for (const Ticket& t : s.tickets)
                if (t.subscription >= 0) r.failure = p.name + ": registered ticket left asleep";
            if (s.used() || s.growing() || s.maker >= 0) r.failure = p.name + ": incomplete end";
            visit(h, r.schedules++);
            return;
        }
        bool enabled = false;
        for (int j = 0; j < int(p.steps.size()); ++j) {
            if ((done & bit(j)) || (p.steps[j].after & ~done)) continue;
            enabled = true;
            State next = s;
            next.answer.reply = next.step(p, j);
            next.pass(p);
            next.answer.used = next.used();
            ++r.transitions;
            h.order.push_back(j);
            h.observed.push_back(next.answer);
            self(self, done | bit(j), next);
            h.order.pop_back();
            h.observed.pop_back();
        }
        if (!enabled) r.failure = p.name + ": no extension";
    };
    walk(walk, 0, State(p));
    return r;
}
}  // namespace palladion::gpu::roomcalls
// ---- call-model sources: end
