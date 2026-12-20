// The call family of the room model. No device or threads: one history per path through a small partial order.
// The differential consumes the very same paths, including their replies and the callbacks each step owes.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// ---- call-model sources: begin
namespace palladion::gpu::roomcalls {

// A closed credit scope. Units of 256 KiB (8 KiB for the inherited-obstacle cases). Two admitted frames
// (A older than B), sometimes C outside that child or as successor after B ends. Up to five requests
// each. At most one maker, split at its reserve or the driver's refusal.
// No idle match, loan, readback or speculative free here: the other family covers those.
// Keep concurrent calls on a frame separate from its outstanding growth, its current refusal and all old tickets.
// Event numbers, not frame numbers or equal samples, identify calls, callbacks and refusal records.
constexpr int kSteps = 16, kOwners = 3;
enum Op { Stream, Record, GrowBytes, ParkReserved, ParkMade, Finish, Cut, Register, Release, Admit, Hold, Drop, Pass };
enum Reply {
    Ok, WaitBudget, WaitGrowth, WaitDevice, WaitBound, WaitFrame, HolderEnds, Never, Granted, Waiting, Refused,
    NotRegistered, EndThisFrame, Invalid
};
inline const char* name(Reply r) {
    constexpr const char* names[] = {"ok", "Wait(Budget)", "Wait(Growth)", "Wait(Device)", "Wait(Bound)",
                                    "Wait(Frame)", "AHolderEnds", "Never", "Granted", "Waiting", "Refused",
                                    "registration declined", "EndThisFrame", "invalid"};
    return names[r];
}
inline const char* name(Op op) {
    constexpr const char* names[] = {"stream", "record", "grow", "park Reserved", "park Made", "finish", "cut",
                                    "register", "end", "admit", "hold", "drop", "pass"};
    return names[op];
}
struct Event {
    Op op;
    int owner, size;  // Register: index of the placement whose ticket it uses
    unsigned after;
    bool yield;
};
struct Program {
    std::string name;
    int limit = 8, rootOnly = -1;  // a waiter outside the child, inheriting its obstacle through growth order
    int rootLimit = 64;
    uint64_t unit = 256 * 1024;
    bool child = true, record = false, capped = false, textures = false;
    std::array<int, kOwners> initial{4, 4, -1};  // -1 absent
    std::vector<Event> steps;

    explicit Program(std::string label) : name(std::move(label)) {}
    int add(Op op, int i, int size = 0, unsigned after = 0, bool yield = false) {
        steps.push_back({op, i, size, after, yield});
        return int(steps.size()) - 1;
    }
    unsigned all() const { return (1u << steps.size()) - 1; }
    void then(Op op, int i, int size = 0, bool yield = false) { add(op, i, size, all(), yield); }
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
    // Both orders of refusal and registration. In the mixed group the elder opts in; the younger
    // ordinary waiter must not displace it. Try both API modes again on the chosen frame before release.
    for (bool mixed : {false, true})
        for (Op op : {Stream, Record}) {
            Program p(std::string(mixed ? "mixed park " : "two parked ") + name(op));
            p.textures = true;
            const int a = p.add(op, 0, 1, 0, true);
            const int b = p.add(op, 1, 1, 0, !mixed);
            p.add(Register, 0, a, bit(a));
            p.add(Register, 1, b, bit(b));
            const int victim = mixed ? 0 : 1;
            p.then(Stream, victim, 1, true);
            p.then(Record, victim, 1);
            p.then(GrowBytes, victim, 1);
            p.then(Release, victim);
            p.then(Register, victim, victim ? b : a);
            p.then(Release, 1 - victim);
            out.push_back(p);
        }
    {
        Program p("park with growth");
        p.then(GrowBytes, 1, 1);
        p.then(Stream, 1, 1, true);
        p.then(Register, 1, 1);
        p.then(Stream, 0, 1, true);
        p.then(Register, 0, 3);
        p.then(Stream, 1, 1);
        p.then(Release, 1);
        p.then(Release, 0);
        out.push_back(p);
    }
    {
        // C waits behind A, but owns no byte under the closed child. Telling C would leave the
        // original stall intact: the next pass tells B too, before either frame releases anything.
        Program p("inherited obstacle");
        p.unit = 8192;
        p.initial[2] = 4, p.rootOnly = 2;
        p.then(GrowBytes, 0, 1);
        p.then(Stream, 2, 1, true);
        p.then(Register, 2, 1);
        p.then(Stream, 1, 1, true);
        p.then(Register, 1, 3);
        p.then(Stream, 1, 1);
        p.then(Stream, 2, 1, true);  // distinguish even a spurious call of C from a wrong end instruction
        p.then(Release, 1);
        p.then(Release, 2);
        p.then(Release, 0);
        out.push_back(p);
    }
    {
        // A growth circle with a parked non-holder as its only placement. C may be called for room
        // (leaving growth order moves the root's marks), but is not told to end.
        Program p("inherited circle");
        p.unit = 8192;
        p.initial[2] = 4, p.rootOnly = 2;
        p.then(GrowBytes, 0, 1);
        p.then(Stream, 2, 1, true);
        p.then(Register, 2, 1);
        p.then(GrowBytes, 1, 1);
        p.then(Stream, 2, 1, true);  // C was woken for room, not told EndThisFrame
        p.then(Release, 1);
        p.then(Release, 2);
        p.then(Release, 0);
        out.push_back(p);
    }
    {
        // Y8 with *direct* grows: no preceding Frame ticket. C keeps the full root open.
        // Cutting just the child closes a circle; no later wake is due to judge it.
        Program p("Y8 direct grows");
        p.rootLimit = p.limit = 12;
        p.initial[2] = 4, p.rootOnly = 2;
        p.add(GrowBytes, 0, 1);
        p.add(GrowBytes, 1, 1);
        p.then(Cut, 0, 8);
        p.then(Release, 1);
        p.then(Release, 0);
        p.then(Release, 2);
        out.push_back(p);
    }
    {
        // First a Normal refusal, then a gated one and its held retry. Alternating sizes
        // makes two more fresh arrivals, not two retries of the standing refusal.
        Program p("gated recoveries");
        p.limit = 12, p.capped = true;
        for (int n : {1, 1, 1, 2, 1}) {
            p.then(Stream, 0, n);
            p.then(Register, 0, int(p.steps.size()) - 1);
        }
        p.then(Release, 1);
        p.then(Release, 0);
        out.push_back(p);
    }
    for (bool stale : {false, true}) {
        Program p(stale ? "stale park" : "unparked holder");
        p.then(Stream, 0, 1, stale);
        p.then(Stream, 0, 1, true);  // the new call makes the preceding ticket stale
        if (stale) p.then(Register, 0, 0);
        p.then(Stream, 1, 1);
        p.then(Register, 1, int(p.steps.size()) - 1);
        p.then(Release, 0);
        p.then(Release, 1);
        out.push_back(p);
    }
    {
        Program p("lone impossible pass");
        p.initial[1] = 0;
        p.then(Release, 1);
        p.then(Pass, 0, 4, true);  // refused at open, no other memory can return
        p.then(GrowBytes, 0, 4);
        p.then(Hold, 0, 4);  // keep the original arena full
        p.then(Pass, 0, 4, true);  // the same graph, served a fresh chunk before the refusal
        p.then(Pass, 0, 4, true);  // the same graph, no fresh chunk
        p.then(Drop, 0);
        p.then(Release, 0);
        out.push_back(p);
    }
    return out;
}

enum Callback { Quiet, Called, GrantedLater = 10, RefusedLater = 100 };
struct Observation {
    Reply reply = Ok;
    std::array<Callback, kSteps> callbacks{};  // cumulative required deliveries
    unsigned gatedMakes = 0;  // attempts in the capped multi-size program, not calls held at the gate
    unsigned registered = 0;  // successful subscriptions only (event ids, not owners)
    // The first modeled room event or report makes delivery mandatory. A live subscription may
    // already have fired spuriously on either side (gpu.h, whenRoom). No second call is allowed;
    // an early call on one side does not excuse a missing delivery on the other at that deadline.
    bool accepts(int id, int delivered) const {
        if (callbacks[id] == Quiet && (registered & bit(id))) return delivered == 0 || delivered == Called;
        return delivered == callbacks[id];
    }
    int used = 0;
};
struct Ticket {
    Reply kind = Ok;
    int subscription = -1;
    bool ready = false;
    bool gated = false;  // sampled at commit; only Normal calls are owed recovery
};
struct Holder {
    int credit = -1, growth = -1, refusal = -1;
    bool told = false, dormant = false, parked = false, end = false;
};
struct State {
    std::array<Holder, kOwners> frames{};
    std::array<Ticket, kSteps> tickets{};
    int limit = 0, maker = -1;
    // Mutants: 2 extra recovery for a gated refusal, 19 omit the cut's judgement;
    // 64 count a dormant Yield; 65 remove activation at registration; 66 choose among
    // all waiters; 67 leave the victim's growth registered; 68 lose the sticky answer; 69 activate
    // a stale registration; 70 retain a pass lineage through a served fresh make; 71 count an
    // inheriting non-holder as eligible; 72 require an ordinary holder for the parked-holder rule;
    // 75 exclude the non-holder as a recipient but still count it against a growth circle.
    int mutation = 0, rootOnly = -1;
    bool occupied = false, fresh = false, lineage = false;
    bool gated = false;
    int heldSize = 0;  // one stream key, last gated refusal's size
    Observation answer;
    std::string failure;

    explicit State(const Program& p, int mut) : limit(p.limit), mutation(mut), rootOnly(p.rootOnly) {
        for (int i = 0; i < kOwners; ++i) frames[i].credit = p.initial[i];
    }
    int used() const {
        int n = 0;
        for (const auto& f : frames)
            if (f.credit > 0) n += f.credit;
        return n;
    }
    int charged() const {
        return used() - (rootOnly >= 0 && frames[rootOnly].credit > 0 ? frames[rootOnly].credit : 0);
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
            if (f.refusal == j && !f.told) f.refusal = -1, f.parked = f.dormant = false;
        }
    }
    // At a full node every positive need is an obstacle. A growth has precedence over a placement
    // for the stall judgement, but serving the growth does not clear a told refusal beside it.
    bool stalled() const {
        if (maker >= 0 || charged() < limit) return false;
        int holders = 0;
        for (int i = 0; i < kOwners; ++i) {
            const Holder& f = frames[i];
            if (i == rootOnly || f.credit <= 0) continue;
            ++holders;
            if (f.growth < 0 && !f.told && (f.refusal < 0 || f.dormant || tickets[f.refusal].ready)) return false;
        }
        return holders >= 2;
    }
    bool circle() const {
        for (int i = 0; i < kOwners; ++i) {
            const auto& f = frames[i];
            if (i == rootOnly && (f.refusal < 0 || (f.parked && mutation != 75))) continue;
            if (f.credit > 0 && f.growth < 0) return false;
        }
        return true;
    }
    int youngestParked() const {
        for (int i = kOwners; i-- > 0;)
            if (frames[i].parked && (i != rootOnly || mutation == 71)) return i;
        return -1;
    }
    void notify(const Program& p, int i) {
        for (int j = 0; j < int(p.steps.size()); ++j) {
            Ticket& t = tickets[j];
            if (p.steps[j].owner == i && t.subscription >= 0) {
                callback(t.subscription, Called);
                t.subscription = -1;
            }
        }
    }
    // One report is a whole ordinary broadcast, one growth refusal, or the instruction to one
    // eligible parked holder. Count actual outcomes, not branches taken. Never answers leave before
    // the pass. There are no groups of unregistered deficits in the call programs.
    void report(const Program& p) {
        int victim = youngestParked();
        if (mutation == 72) {
            bool ordinary = false;
            for (const Holder& f : frames) ordinary |= f.credit > 0 && !f.parked;
            if (!ordinary) return;
        }
        if (victim >= 0) {
            if (mutation == 66)
                for (int i = victim + 1; i < kOwners; ++i)
                    if (frames[i].credit > 0) victim = i;
            Holder& f = frames[victim];
            if (!f.parked) failure = "youngest overall displaced a parked yielding frame";
            if (f.growth >= 0 && mutation != 67) complete(p, victim, false);
            f.end = true, f.refusal = -1, f.parked = false;
            notify(p, victim);
            wake(p);
            return;
        }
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
            if (f.credit <= 0 || f.growth >= 0 || f.parked) continue;
            f.told = true;
            notify(p, i);
        }
    }
    void pass(const Program& p, Op trigger) {
        for (int i = 0; i < kOwners; ++i) {
            const int g = frames[i].growth;
            if (g < 0) continue;
            if (charged() + p.steps[g].size > limit || used() + p.steps[g].size > p.rootLimit) break;
            complete(p, i, true);
        }
        wake(p);
        if (!stalled()) return;
        for (const Holder& f : frames) {
            if (f.end && f.credit > 0) failure = "second victim before the reported frame ended";
            if (f.refusal >= 0 && p.steps[f.refusal].yield && !f.parked && f.growth < 0 && !f.dormant)
                failure = "stall report counts an unparked yielding holder";
        }
        const auto previous = frames;
        if (!(mutation == 19 && trigger == Cut)) report(p);
        int victims = 0, refused = 0;
        bool broadcast = false;
        for (int i = 0; i < kOwners; ++i) {
            const Holder& f = frames[i];
            if (f.credit <= 0) continue;
            victims += f.end;
            broadcast |= f.told;
            const int g = previous[i].growth;
            // A growth refused at EndThisFrame is part of the same report, not a second victim.
            refused += !f.end && g >= 0 && answer.callbacks[g] == RefusedLater;
        }
        if (!failure.empty()) return;
        if (victims + refused + int(broadcast) != 1) failure = "stalled group without exactly one report";
        if (victims && stalled()) {
            // The next judgement can run before anyone releases. A report must open the obstacle.
            report(p);
            int n = 0;
            for (const Holder& f : frames) n += f.end;
            failure = n > 1 ? "second victim before the reported frame ended" : "reported holder still stalls";
        }
    }
    Reply step(const Program& p, int id) {
        const auto [op, i, n, after, yield] = p.steps[id];
        Holder& f = frames[i];
        if (op == Register) {
            Ticket& t = tickets[n];
            if (t.kind == Ok) return NotRegistered;  // no ticket on an own event
            if (p.steps[n].yield && f.credit < 0) return NotRegistered;
            if (p.steps[n].yield && !t.ready && f.dormant && (f.refusal == n || mutation == 69) && mutation != 65) {
                if (f.refusal != n) failure = "stale ticket parked a new refusal";
                f.dormant = false;
                f.parked = true;
            }
            t.subscription = id;
            answer.registered |= bit(id);
            return Ok;
        }
        if (op == Admit) {
            if (charged() + n > limit) failure = "inadmissible successor";
            f.credit = n;
            return Ok;
        }
        if (op == Cut) {
            limit = n;
            for (int j = 0; j < kOwners; ++j) mark(p, j, true);
            return Ok;
        }
        if (f.end && op != Release && mutation != 68) return op == GrowBytes ? Refused : EndThisFrame;
        f.refusal = -1, f.told = f.dormant = f.parked = false;
        if (op == Hold || op == Drop) {
            occupied = op == Hold;
            return Ok;
        }
        if (op == Pass) {
            if (occupied && !fresh) {
                fresh = true;
                if (mutation != 70) lineage = false;
            }
            if (lineage) return Never;
            lineage = true;
            tickets[id] = {WaitDevice};
            f.refusal = id, f.dormant = yield;
            return WaitDevice;
        }
        if (op == Release) {
            if (f.growth >= 0) complete(p, i, false);
            mark(p, i, true);
            if (f.credit > 0)
                for (Ticket& t : tickets)
                    if (t.kind == WaitDevice) t.ready = true;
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
            if (growing() || charged() + n > limit || used() + n > p.rootLimit) {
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
        if (p.capped && op == Stream) {
            const bool enters = !gated || heldSize != n;
            if (gated && enters) heldSize = n, ++answer.gatedMakes;
            // 2 gives a refused gated make its own recovery. A held retry makes nothing;
            // its lineage suppresses that extra call only for this same shape.
            tickets[id] = {WaitDevice, -1, !gated || (enters && mutation == 2), gated};
            f.refusal = id;
            gated = true;
            return WaitDevice;
        }
        if (charged() + n <= limit && !growing()) {
            f.credit += n;
            return Ok;
        }
        f.refusal = id;
        tickets[id] = {growing() ? WaitGrowth : WaitBudget};
        f.dormant = yield && mutation != 64;
        if (!yield && stalled() && !circle() && youngestParked() < 0) {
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
    uint64_t states = 0, transitions = 0, schedules = 0, extraCalls = 0;
    std::string failure;
};
template <class Visit>
Result explore(const Program& p, Visit visit, int mutation = 0) {
    Result r;
    History h;
    if (p.steps.size() > kSteps) return {0, 0, 0, 0, "too many steps"};
    auto walk = [&](auto& self, unsigned done, const State& s) -> void {
        ++r.states;
        if (!s.failure.empty() && r.failure.empty()) r.failure = p.name + ": " + s.failure;
        if (done == p.all()) {
            for (int j = 0; j < int(p.steps.size()); ++j) {
                const Ticket& t = s.tickets[j];
                if (t.subscription >= 0) r.failure = p.name + ": registered ticket left asleep";
                // Every path is finite. Even an unregistered ticket must have a possible wake
                // or see its frame end on this path, not merely be overwritten by a later call.
                if (t.kind != Ok && !t.ready && s.frames[p.steps[j].owner].credit >= 0)
                    r.failure = p.name + ": issued ticket without a wake or an end";
            }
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
            const Event& e = p.steps[j];
            const Holder& old = s.frames[e.owner];
            if (old.end && (e.op == Record || e.op == Stream) && next.answer.reply != EndThisFrame)
                next.failure = "reported holder lost EndThisFrame";
            if (e.op == Pass && next.answer.reply != (s.fresh ? Never : WaitDevice))
                next.failure = "a served fresh make failed to clear the pass lineage";
            next.pass(p, e.op);
            // A spurious call is allowed by the API. Count it here as a difference in this protocol,
            // not a liveness failure: in the capped pair only the Normal refusal is owed recovery.
            if (e.op == Register && s.tickets[e.size].gated && next.answer.callbacks[j] == Called)
                ++r.extraCalls;
            // The parked owners cannot execute another step until a ticket fires. Do not let a future
            // scripted release serve as a witness to progress on a path blocked here.
            int sleepers = 0;
            for (int i = 0; i < kOwners; ++i) {
                const auto& f = next.frames[i];
                if (f.credit <= 0 || f.refusal < 0) continue;
                const auto& t = next.tickets[f.refusal];
                if (t.subscription >= 0 && !t.ready) ++sleepers;
            }
            if (next.failure.empty() && sleepers >= 2 && next.charged() == next.limit && next.maker < 0)
                next.failure = "two registered holders asleep without a stall report";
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
    walk(walk, 0, State(p, mutation));
    return r;
}
}  // namespace palladion::gpu::roomcalls
// ---- call-model sources: end
namespace palladion::gpu::roomcalls {
void replay(const Program&, const History&);
}  // namespace palladion::gpu::roomcalls
