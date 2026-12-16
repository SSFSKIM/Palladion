// The device's room model (gpu.h, "Room"; the fourth form): the exhaustive model of the frame pool's room and the
// device's pressure, its family and named worlds, and the gate's guard on the family's stamp. Part of
// pld_gpu_core_test; its sources are digested for the stamp (needstamp, below).
#include "../src/core.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <unistd.h>

namespace palladion::gpu {
namespace {

// ---- The whole family's stamp ---------------------------------------------------------------------------------------
// The exhaustive model below closes its whole family (every class of generated owner pairs and each class's worlds,
// and the named worlds under the fourth form and their red forms) only on an engineering host, sharded into units with
// a marker each (PALLADION_ROOM_MODEL=family, then =stamp; the driver's comment); the gate runs the named worlds and a
// sub-family. So that a head changing the decision, the pressure functions or the model cannot pass the gate without
// the family having closed, the stamp step writes a stamp (a digest of their sources, the class count, the worlds,
// states and transitions, and a digest of the per-class counts, then the named worlds' and the checks' lines and the
// per-class lines), committed as cpp/gpu/tests/need_model.stamp, and TheNeedModelsWholeWorldStampMatchesItsSources
// fails by name when the sources' digest no longer matches it. The whole-family stamp is required for a head that
// changes the model, `needplan`'s decision or its pressure functions, or any site that calls them; a change elsewhere
// in the digested sources may ask the coordinator for a seeded 1-in-20 class sample instead. The digest
// (FNV-1a, 64 bits) covers, in this order, each file's path and then its text between two marker lines, both included:
//  - cpp/gpu/src/core.h, from "namespace needplan {" to "}  // namespace needplan";
//  - cpp/gpu/src/core.cpp, from "namespace needplan {" to "}  // namespace needplan";
//  - cpp/gpu/tests/room_model.cpp, from "// ---- need-model sources: begin" to "// ---- need-model sources: end".
// After a change to any of them: run the family on an engineering host and commit the stamp its stamp step writes.
namespace needstamp {
constexpr const char* kSources[3][3] = {
    {"cpp/gpu/src/core.h", "namespace needplan {", "}  // namespace needplan"},
    {"cpp/gpu/src/core.cpp", "namespace needplan {", "}  // namespace needplan"},
    {"cpp/gpu/tests/room_model.cpp", "// ---- need-model sources: begin", "// ---- need-model sources: end"},
};
// The digest's hex; empty with `err` set when a file or a marker is missing.
std::string digest(std::string* err) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const std::string& t) {
        for (unsigned char c : t) h = (h ^ c) * 1099511628211ull;
    };
    for (const auto& src : kSources) {
        const std::string path = std::string(PLD_SOURCE_DIR) + "/" + src[0];
        std::FILE* fp = std::fopen(path.c_str(), "rb");
        if (!fp) return *err = "cannot read " + std::string(src[0]), std::string();
        std::string text;
        char buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, fp)) > 0;) text.append(buf, n);
        std::fclose(fp);
        const size_t a = text.find(std::string("\n") + src[1]);
        const size_t b = a == std::string::npos ? a : text.find(std::string("\n") + src[2], a + 1);
        if (b == std::string::npos) return *err = std::string(src[0]) + ": a marker is missing", std::string();
        mix(src[0]), mix("\n"), mix(text.substr(a + 1, b + 1 + std::strlen(src[2]) - (a + 1)));
    }
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", (unsigned long long)h);
    return hex;
}
}  // namespace needstamp

// ---- need-model sources: begin
// The exhaustive model of the device's room and pressure (gpu.h, "Room"; the fourth form, binding as ruled). It runs
// production's pure functions: needplan::decide decides a pool request whole (commit, batch or wait) and
// needplan::victims a batch's chunks; needplan's Pressure functions (gateAvailable, enter, leave, acknowledged,
// credited, recover, deviceNever) decide who may make and what the device's state becomes, and its token constructors
// and `wakes` decide what a refusal's token samples and when it is called. Around them it states the protocol the device
// keeps: a call's ask under the lock (its obstacles in order, the first met wins), its reservation, its makes one at a
// time outside the lock (each split into the driver's answer, the count and the sample, then the hold that publishes or
// rolls back), a limit cut honoured before an unstarted make, the rollback that retires what a refused call made as
// speculative, frees retired, released by the backend and acknowledged (grouped or one at a time), the pressure step,
// late registration, and the decision pass after every hold (growths, the lowered limit's trim, the recovery, the
// calls).
//
// Owners: two contenders of three kinds, beside an optional persistent holder of device memory: an admission (parts of
// two kinds on the frame root's pool, the pool's bound and its credit), a creation (a range, a product's components or a
// surface's planes: makes under the resident or derived root's credit, no pool) and a placement (a recording or stream
// region in a frame it holds already: a local deficit a grow answers, extra credit for a new chunk or a readback
// top-up, the pool's decision for one chunk, the make, the claim and the retry's recheck, the unclaim). The device has a
// constant physical capacity, which lets prefixes succeed again and again. A limit may be cut for good or cut and
// restored; an owner may leave a refusal unregistered (an optional ticket).
//
// Checks, every world:
//  - never is sound: an owner answered never could not be served even with everything but the persistent holder gone;
//  - the gate-entry bound: fresh gate entries within one stable Gated interval (no arrival, owner release, publication,
//    limit change, grow, non-speculative return or credit) are at most k, the number of contenders: its own counter,
//    since acyclicity alone does not prove it;
//  - quiescent feasibility and terminality: where only events that may never come are left (the persistent holder's
//    release, a cut's restoration), no registered token sleeps whose retry alone would now be served (feasibility) or
//    answered never (terminality); at quiescence every owner is served and released, or answered never;
//  - the cycle check: with only arrivals, owner releases (the holder's included), successful publications, grows and
//    limit changes frozen, the rest of the state graph (failed makes and their frees inside it) has no cycle.
// The named worlds (namedWorlds) are each red under today's protocol (6e3ba93f5) or the fourth form's first wording
// (Form), with the kind of failure named; every world is green under the fourth form.
namespace {
namespace roommodel {
namespace np = detail::needplan;
using detail::MemKind;

// The protocol: the fourth form (production's functions), today's (6e3ba93f5: live-byte samples, tickets by scope, no
// never for creations, M2's undo on the marks after the cut, M5's old bound), or the fourth form's first wording
// (drain at any device refusal, the drain end calling every contended attempt, the gate free taken as ready, never
// with speculative frees left out, frame tokens for every placement).
enum class Form : uint8_t { Fourth, Today, First };
// Per thread: the family runs units on many threads at once, and the named unit switches forms and mutations.
thread_local Form gForm = Form::Fourth;
const char* formName(Form f) { return f == Form::Fourth ? "fourth" : f == Form::Today ? "today" : "first"; }

// The fourth form's mutations (PALLADION_ROOM_MODEL_MUT), each red: 1 a speculative acknowledgement moves the return
// generation; 2 a gated call's device refusal starts a recovery too (the drain end calls it again); 3 the gate opens
// with speculative frees pending; 4 a speculative acknowledgement marks no root; 5 a limit cut's undo waits on the marks
// after the cut, and a root token is not called when a cut makes its request impossible; 6 a placement's extra credit or top-up refused with a frame token; 7 a frame token called on the
// recording's own unwind; 8 a Normal-cohort loser judged never as a gated one is; 9 a Device token samples at its
// refusal, not at its commit; 10 the never-judgement counts the call's own rollback as able to come back; 11 a Gate
// token is not called when the gate becomes available; 12 an E2 or E3 under a gated call returns the device to Normal
// at once (no owed transition, G1); 13 a placement's never-judgement and its Device token's E6 count the memory its
// target frame holds for itself (G2).
int gMutBase = 0;              // the mutation asked for (PALLADION_ROOM_MODEL_MUT)
thread_local int gMut = 0;     // the one this thread runs under

constexpr int kF = 0, kR = 1, kD = 2;  // the frame root (its pool), the resident root, the derived root
enum Kind : uint8_t { KNone, KAdm, KCre, KPlc };
struct Spec {
    uint8_t kind = KNone, root = kF;
    // KAdm: the part of kind 0 and of kind 1 (0: none). KCre: each make (a product's components, a surface's planes).
    // KPlc: sz[0] its new chunk, of kind `pk` (0: a readback top-up, no chunk).
    uint8_t sz[2] = {};
    uint8_t pk = 1;
    uint8_t frame = 0;    // KPlc: the bytes its frame holds already (one chunk of kind 0, charged)
    uint8_t extra = 0;    // KPlc: the credit its new chunk or its top-up needs beyond the frame's reservation
    uint8_t deficit = 0;  // KPlc: the region is a real local deficit: a grow of sz[0] answers it
    uint8_t unwind = 0;   // KPlc: the record placed an earlier slot, which it unwinds when refused
    uint8_t total() const { return uint8_t(sz[0] + sz[1]); }
    // KPlc: what its frame's reservation charged at its admission: its chunk too, unless the chunk needs extra credit
    // (the frame's arenas hold its whole reservation) or is a local deficit (a grow's).
    uint8_t reservation() const { return uint8_t(frame + (sz[0] && !extra && !deficit ? sz[0] : 0)); }
};
struct World {
    std::string name;
    Spec o[2];
    uint8_t cap = 0;                       // the device's physical bytes
    uint8_t holder = 0, holderRoot = kR;   // a persistent holder's bytes (a range under that root)
    uint8_t L[3] = {};                     // the roots' limits (the frame root's is its pool's bound too)
    uint8_t cut = 0;                       // 0 none; 1 a root's limit cut by one for good; 2 cut and restorable
    uint8_t cutRoot = kF;                  // the root whose limit is cut
    uint8_t idle0 = 0;                     // an idle chunk in the pool at the start: kind << 4 | size (0: none)
    uint8_t abandon = 0;                   // an owner may leave a refusal unregistered
    int contenders() const { return (o[0].kind != KNone) + (o[1].kind != KNone); }
};

enum Ph : uint8_t { Fresh, InCall, Holding, Waiting, Done, Never };
enum St : uint8_t { SNone, Answered, Registered, Called };
constexpr uint8_t ob(np::Obstacle o) { return uint8_t(o); }
// A token, as flags: each counter it samples has moved since (0 or 1); cohort: 0 none, 1 its recovery pending, 2 done.
// First: e5 a drain end since, gate a gate release since. Today: the device bound.
struct Tok {
    uint8_t ob = 0, st = SNone;
    uint8_t marks = 0, ret = 0, cred = 0, cohort = 0, frame = 0, gate = 0, e5 = 0, bound = 0;
};
struct Own {
    uint8_t ph = Fresh;
    uint8_t mk = 0;        // InCall: the make (Adm: the part; Cre: the make)
    uint8_t sub = 0;       // InCall: 0 before the driver, 1 answered, 2 counted (today), 3 sampled (today); 4 a
                           // placement's chunk claimed, its retry's recheck next
    uint8_t ok = 0;        // the driver's answer
    uint8_t fresh = 0;     // Adm: the parts made fresh (bit per part)
    uint8_t made = 0;      // InCall: the makes done (bit per make)
    uint8_t took[2] = {};  // Adm: the idle chunk each part took (its bytes); Plc: [0] the chunk it took
    uint8_t gated = 0, cohort = 0, e2 = 0, e3 = 0;  // its entry; E2 and E3 since its commit
    uint8_t atLive = 0, later = 0;                  // today: its samples
    uint8_t grown = 0, growth = 0, charged = 0;     // Plc: its frame grown; a growth waiting; extra and growth charged
    Tok t;
};
// The frees: the unreleased ones are each held on the device (at most `cap` of them); the released ones wait only for
// the acknowledgement, which takes them all at once, so they are kept merged by kind (pushReleased): at most four.
constexpr int kMaxIdle = 6, kMaxFree = 12;
struct State {
    Own o[2];
    uint8_t phys = 0, live = 0;          // the device's bytes; today: what the core counts (made less published)
    uint8_t used[3] = {}, L[3] = {};
    uint8_t held = 0, retiring = 0;      // the pool's
    uint8_t nIdle = 0, idle[kMaxIdle] = {};  // the oldest first: kind << 4 | spec << 3 | size
    uint8_t nFree = 0, fr[kMaxFree] = {};    // sorted: size << 3 | spec << 2 | pool << 1 | released
    uint8_t holder = 0;                  // 1 holds, 2 released
    uint8_t cut = 0;                     // 0 available, 1 cut, 2 restored
    uint8_t phase = 0;                   // 0 Normal, 1 Gated, 2 Draining (first wording)
    uint8_t recovering = 0, owed = 0;    // the fourth form's recovery; back to Normal owed to a gated call's exit
    uint8_t entries = 0;                 // gate entries in this stable interval
};
static_assert(std::is_trivially_copyable_v<State>);
std::string key(const State& s) { return std::string(reinterpret_cast<const char*>(&s), sizeof s); }

// ---- What the state holds.
uint8_t chunk(int kind, int spec, int size) { return uint8_t(kind << 4 | spec << 3 | size); }
int kindOf(uint8_t c) { return c >> 4; }
int specOf(uint8_t c) { return (c >> 3) & 1; }
int sizeOf(uint8_t c) { return c & 7; }
uint8_t freeRec(int size, int spec, int pool) { return uint8_t(size << 3 | spec << 2 | pool << 1); }
int frSize(uint8_t f) { return f >> 3; }
int frSpec(uint8_t f) { return (f >> 2) & 1; }
int frPool(uint8_t f) { return (f >> 1) & 1; }
int frReleased(uint8_t f) { return f & 1; }
int rootOf(const World& w, int i) { return w.o[i].kind == KCre ? w.o[i].root : kF; }
int makers(const State& s) { return (s.o[0].ph == InCall) + (s.o[1].ph == InCall); }
bool gateHeld(const State& s) { return (s.o[0].ph == InCall && s.o[0].gated) || (s.o[1].ph == InCall && s.o[1].gated); }
uint64_t pendSpec(const State& s) {
    uint64_t b = 0;
    for (int j = 0; j < s.nFree; ++j) b += frSpec(s.fr[j]) ? frSize(s.fr[j]) : 0;
    return b;
}
bool gateWaiters(const State& s) {
    for (const Own& o : s.o)
        if (o.ph == Waiting && o.t.ob == ob(np::Obstacle::Gate) && o.t.st == Registered) return true;
    return false;
}
np::Pressure pressureOf(const State& s) {
    np::Pressure p;
    p.gated = s.phase == 1, p.recovering = s.recovering, p.makers = uint64_t(makers(s)), p.pendingSpec = pendSpec(s);
    p.gate = gateHeld(s), p.normalOwed = s.owed;
    return p;
}
void setPressure(State& s, np::Pressure p) {
    if (gMut == 12 && p.normalOwed) p.gated = false, p.normalOwed = false;  // mutation 12: Normal at once
    s.phase = p.gated ? 1 : 0, s.recovering = p.recovering, s.owed = p.normalOwed;
}
bool available(const State& s) {
    if (gForm == Form::Today) return true;
    if (gForm == Form::First) return s.phase == 0 || (s.phase == 1 && !gateHeld(s));
    np::Pressure p = pressureOf(s);
    if (gMut == 3) p.pendingSpec = 0;
    return np::gateAvailable(p);
}
bool growthWaits(const State& s) {
    for (const Own& o : s.o)
        if (o.growth) return true;
    return false;
}
// Whether the owner's request could ever be held by its chain (the limits now).
bool everFits(const State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    if (sp.kind == KAdm) return sp.total() <= s.L[kF];
    if (sp.kind == KCre) return sp.total() <= s.L[sp.root];
    return sp.reservation() + sp.extra + (sp.deficit ? sp.sz[0] : 0) <= s.L[kF] && sp.frame + sp.sz[0] <= s.L[kF];
}
// Whether the owner's request could be served with everything but the persistent holder gone: a never must not be
// answered to it.
bool idealFits(const State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    const int room = int(w.cap) - (s.holder == 1 ? int(w.holder) : 0);
    const int dev = sp.kind == KPlc ? sp.frame + sp.sz[0] : sp.total();
    return dev <= room && everFits(s, w, i);
}
// E6: nothing held, idle, being made or pending on the device (speculative pending included); `ownBytes` and `ownFrees`
// of the retired frees counted out (a refused call's own rollback).
bool nothingBack(const State& s, int ownBytes = 0, int ownFrees = 0) {
    return int(s.phys) - ownBytes == 0 && int(s.nFree) - ownFrees == 0 && makers(s) == 0;
}
// The first wording's E6: speculative frees left out.
bool nothingBackNonSpec(const State& s) {
    int b = s.phys, n = 0;
    for (int j = 0; j < s.nFree; ++j) {
        if (!frSpec(s.fr[j])) ++n;
        else if (!frReleased(s.fr[j])) b -= frSize(s.fr[j]);
    }
    return b == 0 && n == 0 && makers(s) == 0;
}
// Today's canComeBack(device, own): a charge on any root, a make in progress, a free pending beyond its own, idle.
bool canComeBackToday(const State& s, int ownFrees) {
    return s.used[0] || s.used[1] || s.used[2] || makers(s) || int(s.nFree) > ownFrees || s.nIdle;
}

void pushIdle(State& s, uint8_t c) {
    EXPECT_LT(s.nIdle, kMaxIdle);
    if (s.nIdle < kMaxIdle) s.idle[s.nIdle++] = c;
}
void removeIdle(State& s, int i) {
    for (int j = i; j + 1 < s.nIdle; ++j) s.idle[j] = s.idle[j + 1];
    s.idle[--s.nIdle] = 0;
}
void pushFree(State& s, uint8_t f) {
    EXPECT_LT(s.nFree, kMaxFree);
    if (s.nFree >= kMaxFree) return;
    int i = s.nFree++;
    for (; i > 0 && s.fr[i - 1] > f; --i) s.fr[i] = s.fr[i - 1];
    s.fr[i] = f;
}
void removeFree(State& s, int i) {
    for (int j = i; j + 1 < s.nFree; ++j) s.fr[j] = s.fr[j + 1];
    s.fr[--s.nFree] = 0;
}
// A released free, merged with the released free of its kind (speculative, a pool chunk) if there is one: only their sums
// are read (the acknowledgement takes every release), so the merge leaves every answer as it was and bounds the list.
void pushReleased(State& s, uint8_t f) {
    int size = frSize(f);
    for (int j = 0; j < s.nFree; ++j)
        if (frReleased(s.fr[j]) && (s.fr[j] & 6) == (f & 6)) {
            size += frSize(s.fr[j]);
            removeFree(s, j);
            break;
        }
    EXPECT_LT(size, 32);
    pushFree(s, uint8_t(size << 3 | (f & 6) | 1));
}
std::vector<np::Idle> idleList(const State& s) {
    std::vector<np::Idle> v;
    for (int i = 0; i < s.nIdle; ++i) v.push_back({MemKind(kindOf(s.idle[i])), uint64_t(sizeOf(s.idle[i])), uint64_t(i + 1)});
    return v;
}
int findExact(const State& s, int kind, int size) {
    for (int i = s.nIdle; i-- > 0;)
        if (kindOf(s.idle[i]) == kind && sizeOf(s.idle[i]) == size) return i;
    return -1;
}
int findLoan(const State& s, int kind, int size) {
    int best = -1;
    for (int i = s.nIdle; i-- > 0;)
        if (kindOf(s.idle[i]) == kind && sizeOf(s.idle[i]) > size &&
            (best < 0 || sizeOf(s.idle[i]) < sizeOf(s.idle[best])))
            best = i;
    return best;
}
// A pool chunk or another allocation to its free (the retire list). A pool chunk counts in `retiring`.
void retire(State& s, int size, bool spec, bool pool) {
    if (!size) return;
    pushFree(s, freeRec(size, spec, pool));
    if (pool) s.retiring = uint8_t(s.retiring + size);
}

// ---- Events.
bool sampleMarks(uint8_t o) {
    return o == ob(np::Obstacle::Bound) || o == ob(np::Obstacle::Budget) || o == ob(np::Obstacle::Surface) ||
           o == ob(np::Obstacle::Growth);
}
bool hasTok(const Own& o) { return o.ph == Waiting && o.t.st != SNone && o.t.st != Called; }
// A marked change under root r: every token there that samples the root's marks.
void mark(State& s, const World& w, int r) {
    for (int i = 0; i < 2; ++i)
        if (hasTok(s.o[i]) && rootOf(w, i) == r && sampleMarks(s.o[i].t.ob)) s.o[i].t.marks = 1;
}
void markAll(State& s, const World& w) {
    for (int r = 0; r < 3; ++r) mark(s, w, r);
}
// E2: a non-speculative return acknowledged.
void returned(State& s) {
    for (Own& o : s.o) {
        if (hasTok(o)) o.t.ret = 1;
        if (o.ph == InCall) o.e2 = 1;
    }
    if (gForm == Form::First) s.phase = 0;
    s.entries = 0;
}
// A credit under root r (memory back to it; a raised limit): a marked change, and E3.
void creditRoot(State& s, const World& w, int r) {
    mark(s, w, r);
    for (int i = 0; i < 2; ++i) {
        Own& o = s.o[i];
        if (rootOf(w, i) != r) continue;
        if (hasTok(o)) o.t.cred = 1;
        if (o.ph == InCall) o.e3 = 1;
    }
    if (gForm == Form::Fourth) {
        np::Pressure p = pressureOf(s);
        np::credited(p);
        setPressure(s, p);
    }
    s.entries = 0;
}
void uncharge(State& s, const World& w, int r, int bytes) {
    s.used[r] = uint8_t(s.used[r] - bytes);
    mark(s, w, r);
}
// The acknowledgement of every free the backend released (noteReleases): grouped.
void ackAll(State& s, const World& w) {
    int bytes = 0, spec = 0;
    for (int j = s.nFree; j-- > 0;) {
        const uint8_t f = s.fr[j];
        if (!frReleased(f)) continue;
        bytes += frSize(f), spec += frSpec(f) ? frSize(f) : 0;
        if (frPool(f)) s.held = uint8_t(s.held - frSize(f)), s.retiring = uint8_t(s.retiring - frSize(f));
        removeFree(s, j);
    }
    if (!bytes) return;
    if (gForm == Form::Today) {
        s.live = uint8_t(s.live - bytes);
        markAll(s, w);
        return;
    }
    if (gForm == Form::First) {
        if (bytes > spec) markAll(s, w), returned(s);
        return;
    }
    if (gMut != 4 || bytes > spec) markAll(s, w);  // every pool acknowledgement is physical room
    np::Pressure p = pressureOf(s);
    const bool e2 = np::acknowledged(p, uint64_t(bytes), uint64_t(spec));
    setPressure(s, p);
    if (e2 || (gMut == 1 && bytes)) returned(s);
}

// ---- Tokens and answers.
void answerWait(Own& o, np::Obstacle x) {
    const uint8_t keepGrown = o.grown, keepCharged = o.charged, keepGrowth = o.growth;
    o = Own{};
    o.grown = keepGrown, o.charged = keepCharged, o.growth = keepGrowth;
    o.ph = Waiting;
    o.t.ob = ob(x), o.t.st = Answered;
}
// A placement's frame given up (an owner answered never, or leaving its refusal): its chunks go idle, its charge back.
void dropFrame(State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    Own& o = s.o[i];
    if (sp.frame) pushIdle(s, chunk(0, 0, sp.frame));
    mark(s, w, kF);
    s.used[kF] = uint8_t(s.used[kF] - sp.reservation() - o.charged);
    o.charged = 0, o.grown = 0, o.growth = 0;
    creditRoot(s, w, kF);
}
// The owner answered never. Returns a violation when it was not sound.
std::string answerNever(State& s, const World& w, int i) {
    std::string bad;
    if (idealFits(s, w, i)) bad = std::string(i ? "B" : "A") + " answered never though it fits";
    if (w.o[i].kind == KPlc) dropFrame(s, w, i);
    s.o[i] = Own{};
    s.o[i].ph = Never;
    return bad;
}

// The wake predicate of a registered token, as each form has it.
bool wakesNow(const State& s, const World& w, int i) {
    const Own& o = s.o[i];
    const Tok& t = o.t;
    const Spec& sp = w.o[i];
    const np::Obstacle x = np::Obstacle(t.ob);
    if (gForm == Form::Today) {
        if (sp.kind == KCre) {
            const bool fits = s.used[sp.root] + sp.total() <= s.L[sp.root];
            if (x == np::Obstacle::Device) return fits && (s.live < t.bound || t.cred);
            return fits;
        }
        if (x == np::Obstacle::Device) return s.live < t.bound || t.cred || !canComeBackToday(s, 0);
        return t.marks;
    }
    if (gForm == Form::First) {
        switch (x) {
            case np::Obstacle::Device: return t.ret || t.cred || t.e5 || nothingBackNonSpec(s) || !everFits(s, w, i);
            case np::Obstacle::Gate: return t.gate || t.e5 || t.ret;
            case np::Obstacle::Frame: return t.frame;
            default: return t.marks || !everFits(s, w, i);
        }
    }
    np::Token k;
    k.obstacle = x, k.cohort = t.cohort ? 0 : np::kNoCohort;
    np::Now n;
    n.marks = t.marks, n.credits = t.cred, n.returnGen = t.ret, n.cohort = t.cohort == 2 ? 1 : 0, n.frameGen = t.frame;
    n.available = available(s);
    if (gMut == 11 && x == np::Obstacle::Gate) n.available = false;
    n.nothingBack = nothingBack(s, sp.kind == KPlc && gMut != 13 ? sp.frame : 0);
    n.fits = everFits(s, w, i) || (gMut == 5 && sampleMarks(t.ob));
    return np::wakes(k, n);
}

// ---- The decision pass (DeviceImpl::decide), after every hold.
void decidePass(State& s, const World& w) {
    // Growths first: a placement's growth served when its chain has room; the frame's token is called by the grant. One
    // its chain can no longer ever hold (a lowered limit) is refused, and its owner told (Frame::grow's done(false)): it
    // retries, and is answered never.
    for (int i = 0; i < 2; ++i) {
        Own& o = s.o[i];
        if (o.growth && !everFits(s, w, i)) {
            o.growth = 0;
            if (hasTok(o)) o.t.frame = 1;
            mark(s, w, kF);  // a growth that stops waiting
            continue;
        }
        if (!o.growth || s.used[kF] + w.o[i].sz[0] > s.L[kF]) continue;
        s.used[kF] = uint8_t(s.used[kF] + w.o[i].sz[0]);
        o.charged = uint8_t(o.charged + w.o[i].sz[0]), o.grown = 1, o.growth = 0;
        if (hasTok(o) && o.t.ob == ob(np::Obstacle::Frame)) o.t.frame = 1;
        mark(s, w, kF);  // a growth that stops waiting
    }
    // The lowered limit's trim: idle chunks to their free, the oldest first.
    while (s.held - s.retiring > s.L[kF] && s.nIdle) {
        retire(s, sizeOf(s.idle[0]), specOf(s.idle[0]), true);
        removeIdle(s, 0);
    }
    if (gForm == Form::Fourth) {
        np::Pressure p = pressureOf(s);
        if (np::recover(p)) {
            setPressure(s, p);
            for (Own& o : s.o)
                if (o.ph == Waiting && o.t.cohort == 1) o.t.cohort = 2;
        }
    }
    if (gForm == Form::First && s.phase == 2 && !makers(s) && !pendSpec(s)) {
        s.phase = 1;  // the drain's end: every contended attempt called once
        for (Own& o : s.o)
            if (hasTok(o) && (o.t.ob == ob(np::Obstacle::Device) || o.t.ob == ob(np::Obstacle::Gate))) o.t.e5 = 1;
    }
    for (int i = 0; i < 2; ++i)
        if (s.o[i].ph == Waiting && s.o[i].t.st == Registered && wakesNow(s, w, i)) s.o[i].t.st = Called;
}

// ---- The ask (admitOnce, a creation's reservation, a placement's takeChunk), under the lock.
enum Res : uint8_t { RCommit, RPub, RWait, RNever };
struct Asked {
    Res r = RWait;
    bool entered = false;  // a gated reservation (a gate entry)
    std::string bad;
};
// The gate, at a fresh-making call's reservation: false when it must wait (a Gate token).
bool mayEnter(const State& s) {
    if (gForm == Form::Today) return true;
    if (gForm == Form::First) return s.phase == 0 || (s.phase == 1 && !gateHeld(s));
    return available(s);
}
void enterCall(State& s, Own& o, Asked& a) {
    if (gForm == Form::Today) {
        o.atLive = s.live;
        return;
    }
    if (gForm == Form::First) {
        o.gated = s.phase == 1;
        a.entered = o.gated;
        return;
    }
    np::Pressure p = pressureOf(s);
    const np::Entry e = np::enter(p);
    o.gated = e.gated, o.cohort = e.cohort != np::kNoCohort, a.entered = e.gated;
}
Asked ask(State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    Own& o = s.o[i];
    Asked a;
    {
        const uint8_t g = o.grown, c = o.charged, gw = o.growth;
        o = Own{};
        o.grown = g, o.charged = c, o.growth = gw;
    }
    auto wait = [&](np::Obstacle x) {
        answerWait(o, x);
        a.r = RWait;
        return a;
    };
    auto never = [&] {
        a.bad = answerNever(s, w, i);
        a.r = RNever;
        return a;
    };
    const np::Obstacle frameOr = gForm == Form::First ? np::Obstacle::Frame : np::Obstacle::Budget;
    const np::Obstacle frameOrBound = gForm == Form::First ? np::Obstacle::Frame : np::Obstacle::Bound;
    if (sp.kind == KCre) {
        const int r = sp.root;
        if (sp.total() > s.L[r] && gForm != Form::Today) return never();  // creations gain never
        if (s.used[r] + sp.total() > s.L[r]) return wait(np::Obstacle::Budget);
        if (!mayEnter(s)) return wait(np::Obstacle::Gate);
        s.used[r] = uint8_t(s.used[r] + sp.total());
        o.ph = InCall, o.mk = sp.sz[0] ? 0 : 1;
        enterCall(s, o, a);
        a.r = RCommit;
        return a;
    }
    if (sp.kind == KAdm) {
        if (sp.total() > s.L[kF]) return never();
        if (growthWaits(s)) return wait(np::Obstacle::Growth);
        if (s.used[kF] + sp.total() > s.L[kF]) return wait(np::Obstacle::Budget);
        uint64_t parts[4] = {sp.sz[0], sp.sz[1], 0, 0};
        const std::vector<np::Idle> il = idleList(s);
        const np::Plan pl = np::decide(parts, np::IdleView{il}, s.held, s.retiring, s.L[kF], true);
        if (pl.outcome == np::Outcome::Batch) {
            for (size_t v : np::victims(pl, il)) retire(s, sizeOf(s.idle[v]), specOf(s.idle[v]), true), s.idle[v] = 0xff;
            for (int j = s.nIdle; j-- > 0;)
                if (s.idle[j] == 0xff) removeIdle(s, j);
            return wait(np::Obstacle::Bound);
        }
        if (pl.outcome == np::Outcome::Wait) return wait(np::Obstacle::Bound);
        uint8_t fresh = 0, freshBytes = 0;
        for (int k = 0; k < 2; ++k)
            if (sp.sz[k] && pl.step[k] == np::Step::Fresh) fresh |= uint8_t(1 << k), freshBytes = uint8_t(freshBytes + sp.sz[k]);
        if (fresh && !mayEnter(s)) return wait(np::Obstacle::Gate);
        for (int k = 0; k < 2; ++k) {
            if (!sp.sz[k] || pl.step[k] == np::Step::Fresh) continue;
            const int at = pl.step[k] == np::Step::Exact ? findExact(s, k, sp.sz[k]) : findLoan(s, k, sp.sz[k]);
            EXPECT_GE(at, 0) << "a chunk the decision chose is not idle";
            if (at < 0) continue;
            o.took[k] = uint8_t(sizeOf(s.idle[at]));
            removeIdle(s, at);
        }
        s.held = uint8_t(s.held + freshBytes);
        s.used[kF] = uint8_t(s.used[kF] + sp.total());
        o.fresh = fresh;
        if (!fresh) {
            o.ph = Holding;
            a.r = RPub;
            return a;
        }
        o.ph = InCall, o.mk = (fresh & 1) ? 0 : 1;
        enterCall(s, o, a);
        a.r = RCommit;
        return a;
    }
    // A placement.
    if (!everFits(s, w, i)) return never();
    if (sp.deficit && !o.grown) {
        answerWait(o, np::Obstacle::Frame);
        // Its own unwind returns its earlier slot to the frame after the token sampled the frame's generation.
        if (sp.unwind && (gForm == Form::First || gMut == 7)) o.t.frame = 1;
        a.r = RWait;
        return a;
    }
    if (sp.extra && s.used[kF] + sp.extra > s.L[kF]) return wait(gMut == 6 ? np::Obstacle::Frame : frameOr);
    if (!sp.sz[0]) {  // a top-up: its credit alone
        s.used[kF] = uint8_t(s.used[kF] + sp.extra), o.charged = uint8_t(o.charged + sp.extra);
        o.ph = Holding;
        a.r = RPub;
        return a;
    }
    uint64_t parts[4] = {};
    parts[sp.pk] = sp.sz[0];
    const std::vector<np::Idle> il = idleList(s);
    const np::Plan pl = np::decide(parts, np::IdleView{il}, s.held, s.retiring, s.L[kF], true);
    if (pl.outcome == np::Outcome::Batch) {
        for (size_t v : np::victims(pl, il)) retire(s, sizeOf(s.idle[v]), specOf(s.idle[v]), true), s.idle[v] = 0xff;
        for (int j = s.nIdle; j-- > 0;)
            if (s.idle[j] == 0xff) removeIdle(s, j);
        return wait(frameOrBound);
    }
    if (pl.outcome == np::Outcome::Wait) return wait(frameOrBound);
    if (pl.step[sp.pk] != np::Step::Fresh) {
        const int at = pl.step[sp.pk] == np::Step::Exact ? findExact(s, sp.pk, sp.sz[0]) : findLoan(s, sp.pk, sp.sz[0]);
        EXPECT_GE(at, 0) << "a chunk the decision chose is not idle";
        if (at >= 0) o.took[0] = uint8_t(sizeOf(s.idle[at])), removeIdle(s, at);
        s.used[kF] = uint8_t(s.used[kF] + sp.extra), o.charged = uint8_t(o.charged + sp.extra);
        o.ph = Holding;
        a.r = RPub;
        return a;
    }
    if (!mayEnter(s)) return wait(np::Obstacle::Gate);
    s.held = uint8_t(s.held + sp.sz[0]);
    o.ph = InCall, o.fresh = 1, o.mk = 0;
    enterCall(s, o, a);
    a.r = RCommit;
    return a;
}

// ---- A maker's exit (the one hold): the pressure's transition.
void leaveCall(State& s, const World& w, int i, np::Exit x, int spec) {
    Own& o = s.o[i];
    (void)w;
    if (gForm == Form::Today) return;
    if (gForm == Form::First) {
        if (o.gated)
            for (Own& y : s.o)
                if (hasTok(y) && y.t.ob == ob(np::Obstacle::Gate)) y.t.gate = 1;  // E4: every queued Gate token
        if (x == np::Exit::Refused) s.phase = 2;
        else if (x == np::Exit::Published && o.gated && !gateWaiters(s)) s.phase = 0;
        return;
    }
    np::Pressure p = pressureOf(s);
    p.pendingSpec = 0;  // the model counts pending speculative bytes from its frees: `spec` is retired by the caller
    const np::Entry e{bool(o.gated), o.cohort ? 0 : np::kNoCohort};
    np::leave(p, e, x, uint64_t(spec), gateWaiters(s));
    setPressure(s, p);
    if (gMut == 2 && x == np::Exit::Refused && o.gated) s.recovering = 1, o.cohort = 1;
}
int makeSize(const Spec& sp, int mk) { return sp.kind == KPlc ? sp.sz[0] : sp.sz[mk]; }
int nextMake(const Spec& sp, const Own& o) {
    if (sp.kind == KAdm) return (o.mk == 0 && (o.fresh & 2)) ? 1 : -1;
    if (sp.kind == KCre) return (o.mk == 0 && sp.sz[1]) ? 1 : -1;
    return -1;
}
// A committed call undone: what it made to its free (speculative), what it took back idle, its reservation and charge
// back. The bytes and the number of its own frees.
std::pair<int, int> rollBack(State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    Own& o = s.o[i];
    int own = 0, n = 0;
    if (sp.kind == KAdm) {
        for (int k = 0; k < 2; ++k) {
            if (!sp.sz[k]) continue;
            if (o.took[k]) {
                pushIdle(s, chunk(k, 0, o.took[k]));
                continue;
            }
            if (o.made & (1 << k)) retire(s, sp.sz[k], true, true), own += sp.sz[k], ++n;
            else s.held = uint8_t(s.held - sp.sz[k]);  // its unmade reservation
        }
        mark(s, w, kF);  // taken chunks idle again, a released reservation
        uncharge(s, w, kF, sp.total());
    } else if (sp.kind == KCre) {
        for (int k = 0; k < 2; ++k)
            if (o.made & (1 << k)) retire(s, sp.sz[k], true, false), own += sp.sz[k], ++n;
        uncharge(s, w, sp.root, sp.total());
    } else {
        s.held = uint8_t(s.held - sp.sz[0]);  // its reservation, unmade
        mark(s, w, kF);
    }
    return {own, n};
}
// A device refusal's answer, in the refusing hold, after the rollback.
std::string deviceAnswer(State& s, const World& w, int i, int own, int ownFrees) {
    const Spec& sp = w.o[i];
    Own& o = s.o[i];
    const Own was = o;
    o.ph = Waiting, o.t = Tok{};  // it has left: no longer a maker
    if (gForm == Form::Today) {
        if (sp.kind == KAdm) {
            const bool ret = (s.live > own ? s.live - own : 0) < was.atLive || was.e3;
            if (!ret && !canComeBackToday(s, ownFrees)) return answerNever(s, w, i);
            const int both = std::max<int>({was.atLive, was.later, s.live});
            answerWait(o, np::Obstacle::Device);
            o.t.bound = uint8_t(std::max(0, both - own)), o.t.cred = was.e3;
            return {};
        }
        const int at = std::max<int>(was.atLive, was.later);
        answerWait(o, np::Obstacle::Device);
        o.t.bound = uint8_t(std::max(0, std::max<int>(at, s.live) - own)), o.t.cred = was.e3;
        return {};
    }
    if (gForm == Form::First) {
        if (!was.e2 && !was.e3 && nothingBackNonSpec(s)) return answerNever(s, w, i);
        answerWait(o, np::Obstacle::Device);
        o.t.ret = was.e2, o.t.cred = was.e3;
        return {};
    }
    np::Entry e{bool(was.gated), was.cohort ? 0 : np::kNoCohort};
    if (gMut == 8) e.gated = true;
    // A placement's target frame holds its own memory for the waiting caller, which gives it back only by giving the
    // frame up: not something else that can come back (G2).
    const int frame = sp.kind == KPlc && gMut != 13 ? sp.frame : 0;
    const bool others = gMut == 10 ? !nothingBack(s) : !nothingBack(s, own + frame, ownFrees);
    if (np::deviceNever(e, was.e2 || was.e3, others)) return answerNever(s, w, i);
    answerWait(o, np::Obstacle::Device);
    o.t.ret = gMut == 9 ? 0 : was.e2, o.t.cred = gMut == 9 ? 0 : was.e3, o.t.cohort = was.cohort ? 1 : 0;
    return {};
}

// ---- Transitions.
enum class T : uint8_t {
    Arrive, Retry, Register, Abandon, Cancel, Drive, Count, Sample, Lock, Recheck, Release, HolderRelease, Reclaim,
    Ack, Pressure, Cut, Restore, Grow
};
const char* tName(T t) {
    static const char* n[] = {"arrive", "retry", "register", "abandon", "limit-cancels", "driver", "count", "sample",
                              "lock", "recheck", "release", "holder-releases", "reclaim", "ack", "pressure", "cut",
                              "restore", "grow"};
    return n[int(t)];
}
struct Next {
    State s;
    T t;
    int who;
    bool frozen;      // the cycle check's frozen events: arrivals, owner releases, publications, grows, limit changes
    std::string bad;  // a violation on the transition
};
bool frozenKind(T t) {
    return t == T::Arrive || t == T::Release || t == T::HolderRelease || t == T::Cut || t == T::Restore || t == T::Grow;
}
std::string gateCount(State& s, const World& w, const Asked& a) {
    if (!a.entered || gForm != Form::Fourth) return {};  // the bound is the fourth form's
    s.entries = uint8_t(s.entries + 1);
    if (s.entries > w.contenders())
        return std::to_string(s.entries) + " gate entries in one stable interval, with " +
               std::to_string(w.contenders()) + " contenders";
    return {};
}

std::vector<Next> successors(const State& s0, const World& w) {
    std::vector<Next> out;
    auto emit = [&](State s, T t, int who, bool pub, std::string bad = {}) {
        if (pub || t == T::Release || t == T::HolderRelease || t == T::Cut || t == T::Restore || t == T::Grow)
            s.entries = 0;
        decidePass(s, w);
        out.push_back({s, t, who, frozenKind(t) || pub, std::move(bad)});
    };
    for (int i = 0; i < 2; ++i) {
        const Spec& sp = w.o[i];
        if (sp.kind == KNone) continue;
        const Own& o = s0.o[i];
        auto doAsk = [&](State s, T t) {
            if (t == T::Arrive) s.entries = 0;
            Asked a = ask(s, w, i);
            std::string bad = a.bad;
            if (bad.empty()) bad = gateCount(s, w, a);
            emit(s, t, i, a.r == RPub, bad);
        };
        switch (o.ph) {
            case Fresh: doAsk(s0, T::Arrive); break;
            case Waiting:
                if (o.t.st == Answered) {
                    State s = s0;
                    s.o[i].t.st = wakesNow(s, w, i) ? Called : Registered;
                    emit(s, T::Register, i, false);
                    if (w.abandon) {
                        State x = s0;
                        if (sp.kind == KPlc) dropFrame(x, w, i);
                        x.o[i] = Own{};
                        x.o[i].ph = Done;
                        emit(x, T::Abandon, i, false);
                    }
                }
                if (o.t.st == Called) doAsk(s0, T::Retry);
                if (sp.kind == KPlc && o.t.ob == ob(np::Obstacle::Frame) && sp.deficit && !o.grown && !o.growth &&
                    o.t.st != SNone) {
                    State s = s0;
                    Own& x = s.o[i];
                    if (!everFits(s, w, i)) {
                        x.t.frame = 1;  // refused at once (Grow::Refused): its owner retries, and is answered never
                    } else if (s.used[kF] + sp.sz[0] <= s.L[kF]) {
                        s.used[kF] = uint8_t(s.used[kF] + sp.sz[0]);
                        x.charged = uint8_t(x.charged + sp.sz[0]), x.grown = 1, x.t.frame = 1;
                    } else {
                        x.growth = 1;
                    }
                    emit(s, T::Grow, i, false);
                }
                break;
            case InCall: {
                if (o.sub == 4) {  // a placement's retry: its recheck under the lock
                    State s = s0;
                    Own& x = s.o[i];
                    if (sp.extra && s.used[kF] + sp.extra > s.L[kF]) {
                        // Unclaimed: the chunk goes idle, still carrying the bit (made by a call that did not use it).
                        pushIdle(s, chunk(sp.pk, 1, sp.sz[0]));
                        mark(s, w, kF);
                        leaveCall(s, w, i, np::Exit::Undone, 0);
                        answerWait(x, gMut == 6 || gForm == Form::First ? np::Obstacle::Frame : np::Obstacle::Budget);
                        emit(s, T::Recheck, i, false);
                    } else {
                        s.used[kF] = uint8_t(s.used[kF] + sp.extra), x.charged = uint8_t(x.charged + sp.extra);
                        leaveCall(s, w, i, np::Exit::Published, 0);
                        const uint8_t g = x.grown, c = x.charged;
                        x = Own{};
                        x.ph = Holding, x.grown = g, x.charged = c;
                        emit(s, T::Recheck, i, true);
                    }
                    break;
                }
                const int size = makeSize(sp, o.mk);
                if (o.sub == 0) {
                    // A limit cut since the commit: no new chunk until the pool is within it; the call is undone.
                    if (sp.kind != KCre && s0.held > s0.L[kF]) {
                        State s = s0;
                        const Own was = s.o[i];
                        const auto [own, n] = rollBack(s, w, i);
                        (void)n;
                        leaveCall(s, w, i, np::Exit::Undone, own);
                        std::string bad;
                        if (!everFits(s, w, i) && gForm != Form::Today && gMut != 5) {
                            bad = answerNever(s, w, i);
                        } else {
                            answerWait(s.o[i], np::Obstacle::Bound);
                            // On the marks before the cut, which the cut moved: called at once.
                            s.o[i].t.marks = gForm == Form::Today || gMut == 5 ? 0 : 1;
                        }
                        (void)was;
                        emit(s, T::Cancel, i, false, bad);
                        break;
                    }
                    State s = s0;
                    Own& x = s.o[i];
                    x.ok = s.phys + size <= w.cap;
                    if (x.ok) s.phys = uint8_t(s.phys + size);
                    x.sub = 1;
                    emit(s, T::Drive, i, false);
                    break;
                }
                if (gForm == Form::Today && o.sub == 1) {
                    State s = s0;
                    if (s.o[i].ok) s.live = uint8_t(s.live + size);
                    s.o[i].sub = 2;
                    emit(s, T::Count, i, false);
                    break;
                }
                if (gForm == Form::Today && o.sub == 2) {
                    State s = s0;
                    // An admission's refusal reads its refusing make's sample; a creation's raises one sample.
                    s.o[i].later = sp.kind == KAdm ? s.live : std::max(s.o[i].later, s.live);
                    s.o[i].sub = 3;
                    emit(s, T::Sample, i, false);
                    break;
                }
                // The hold after the make.
                State s = s0;
                Own& x = s.o[i];
                if (x.ok) {
                    x.made |= uint8_t(1 << (sp.kind == KPlc ? 0 : o.mk));
                    x.ok = 0, x.sub = 0;
                    if (sp.kind == KPlc) {
                        x.sub = 4;
                        emit(s, T::Lock, i, false);
                        break;
                    }
                    const int nx = nextMake(sp, x);
                    if (nx >= 0) {
                        x.mk = uint8_t(nx);
                        emit(s, T::Lock, i, false);
                        break;
                    }
                    leaveCall(s, w, i, np::Exit::Published, 0);
                    const uint8_t t0 = x.took[0], t1 = x.took[1], m = x.made;
                    x = Own{};
                    x.ph = Holding, x.took[0] = t0, x.took[1] = t1, x.made = m;
                    emit(s, T::Lock, i, true);
                    break;
                }
                const auto [own, n] = rollBack(s, w, i);
                leaveCall(s, w, i, np::Exit::Refused, own);
                const std::string bad = deviceAnswer(s, w, i, own, n);
                emit(s, T::Lock, i, false, bad);
                break;
            }
            case Holding: {
                State s = s0;
                Own& x = s.o[i];
                if (sp.kind == KAdm) {
                    for (int k = 0; k < 2; ++k)
                        if (sp.sz[k]) pushIdle(s, chunk(k, 0, x.took[k] ? x.took[k] : sp.sz[k]));
                    mark(s, w, kF);
                    s.used[kF] = uint8_t(s.used[kF] - sp.total());
                    creditRoot(s, w, kF);
                } else if (sp.kind == KCre) {
                    for (int k = 0; k < 2; ++k) retire(s, sp.sz[k], false, false);
                    s.used[sp.root] = uint8_t(s.used[sp.root] - sp.total());
                    creditRoot(s, w, sp.root);
                } else {
                    if (sp.sz[0]) pushIdle(s, chunk(sp.pk, 0, x.took[0] ? x.took[0] : sp.sz[0]));
                    dropFrame(s, w, i);
                }
                x = Own{};
                x.ph = Done;
                emit(s, T::Release, i, false);
                break;
            }
            default: break;
        }
    }
    // The persistent holder's release (an event that may never come).
    if (s0.holder == 1) {
        State s = s0;
        s.holder = 2;
        retire(s, w.holder, false, false);
        s.used[w.holderRoot] = uint8_t(s.used[w.holderRoot] - w.holder);
        creditRoot(s, w, w.holderRoot);
        emit(s, T::HolderRelease, -1, false);
    }
    // The reclaim step frees one retired entry (fair reclaim, any order); an acknowledgement takes every release.
    for (int j = 0; j < s0.nFree; ++j) {
        if (frReleased(s0.fr[j]) || (j && s0.fr[j] == s0.fr[j - 1])) continue;
        State s = s0;
        const uint8_t f = s.fr[j];
        removeFree(s, j);
        pushReleased(s, f);
        s.phys = uint8_t(s.phys - frSize(f));
        emit(s, T::Reclaim, -1, false);
    }
    bool anyReleased = false;
    for (int j = 0; j < s0.nFree; ++j) anyReleased |= frReleased(s0.fr[j]) != 0;
    if (anyReleased) {
        State s = s0;
        ackAll(s, w);
        emit(s, T::Ack, -1, false);
    }
    // The pressure step: while a device wait stays, every idle chunk to its free.
    bool deviceWaits = false;
    for (const Own& o : s0.o) deviceWaits |= o.ph == Waiting && o.t.ob == ob(np::Obstacle::Device);
    if (deviceWaits && s0.nIdle) {
        State s = s0;
        while (s.nIdle) retire(s, sizeOf(s.idle[0]), specOf(s.idle[0]), true), removeIdle(s, 0);
        emit(s, T::Pressure, -1, false);
    }
    // The limit.
    if (w.cut && s0.cut == 0) {
        State s = s0;
        s.L[w.cutRoot] = uint8_t(s.L[w.cutRoot] - 1), s.cut = 1;
        mark(s, w, w.cutRoot);
        emit(s, T::Cut, -1, false);
    }
    if (w.cut == 2 && s0.cut == 1) {
        State s = s0;
        s.L[w.cutRoot] = uint8_t(s.L[w.cutRoot] + 1), s.cut = 2;
        creditRoot(s, w, w.cutRoot);  // raised: a real return
        emit(s, T::Restore, -1, false);
    }
    return out;
}

State initial(const World& w) {
    State s;
    for (int r = 0; r < 3; ++r) s.L[r] = w.L[r];
    if (w.holder) s.holder = 1, s.phys = w.holder, s.live = w.holder, s.used[w.holderRoot] = w.holder;
    if (w.idle0) {
        pushIdle(s, chunk(w.idle0 >> 4, 0, w.idle0 & 7));
        s.phys = uint8_t(s.phys + (w.idle0 & 7)), s.live = uint8_t(s.live + (w.idle0 & 7));
        s.held = uint8_t(s.held + (w.idle0 & 7));
    }
    for (int i = 0; i < 2; ++i)
        if (w.o[i].kind == KPlc) {
            const uint8_t f = w.o[i].frame;
            s.phys = uint8_t(s.phys + f), s.live = uint8_t(s.live + f), s.held = uint8_t(s.held + f);
            s.used[kF] = uint8_t(s.used[kF] + w.o[i].reservation());
        }
    return s;
}

// What the owner's retry would get now, alone (no other step between): served, never, or a wait.
Res retryAlone(const State& s0, const World& w, int i) {
    State s = s0;
    s.o[i].t.st = Called;
    const Asked a = ask(s, w, i);
    if (a.r != RCommit) return a.r == RPub ? RPub : a.r;
    for (int guard = 0; guard < 16; ++guard) {
        std::vector<Next> next = successors(s, w);
        bool moved = false;
        for (const Next& n : next)
            if (n.who == i && (n.t == T::Drive || n.t == T::Count || n.t == T::Sample || n.t == T::Lock ||
                               n.t == T::Recheck || n.t == T::Cancel)) {
                s = n.s, moved = true;
                break;
            }
        if (!moved) break;
        if (s.o[i].ph == Holding) return RPub;
        if (s.o[i].ph == Never) return RNever;
        if (s.o[i].ph == Waiting) return RWait;
    }
    return RWait;
}

// ---- Exploring a world.
enum Kind2 : uint8_t { KNever, KGate, KStrand, KTerminal, KCycle, KKinds };
const char* kindName(int k) {
    static const char* n[] = {"never", "gate", "strand", "terminal", "cycle"};
    return n[k];
}
struct Counts {
    uint64_t states = 0, transitions = 0, quiescent = 0, sleepers = 0, publications = 0, maxEntries = 0;
    std::string failure[KKinds];  // the first of each kind
    bool red() const {
        for (const auto& f : failure)
            if (!f.empty()) return true;
        return false;
    }
    std::string first() const {
        for (int k = 0; k < KKinds; ++k)
            if (!failure[k].empty()) return std::string(kindName(k)) + ": " + failure[k];
        return {};
    }
};
std::string describe(const World& w) {
    auto sp = [](const Spec& x) {
        char b[64];
        if (x.kind == KNone) return std::string("-");
        if (x.kind == KAdm) std::snprintf(b, sizeof b, "adm %d+%d", x.sz[0], x.sz[1]);
        else if (x.kind == KCre) std::snprintf(b, sizeof b, "cre %c %d+%d", "FRD"[x.root], x.sz[0], x.sz[1]);
        else
            std::snprintf(b, sizeof b, "plc f%d c%d k%d x%d%s%s", x.frame, x.sz[0], x.pk, x.extra, x.deficit ? " def" : "",
                          x.unwind ? " unw" : "");
        return std::string(b);
    };
    char b[256];
    std::snprintf(b, sizeof b, "%s%sA %s; B %s; cap %d holder %d%c L %d/%d/%d cut %d%c idle %d abandon %d",
                  w.name.c_str(), w.name.empty() ? "" : ": ", sp(w.o[0]).c_str(), sp(w.o[1]).c_str(), w.cap, w.holder,
                  "FRD"[w.holderRoot], w.L[0], w.L[1], w.L[2], w.cut, "FRD"[w.cutRoot], w.idle0, w.abandon);
    return b;
}
// A state's owners and pressure, for a failure's report.
std::string dump(const State& s) {
    std::string out;
    for (int i = 0; i < 2; ++i) {
        const Own& o = s.o[i];
        char b[160];
        std::snprintf(b, sizeof b, " %c{ph %d sub %d gated %d cohort %d e2 %d e3 %d tok %d/%d m%d r%d c%d k%d f%d}", i ? 'B' : 'A',
                      o.ph, o.sub, o.gated, o.cohort, o.e2, o.e3, o.t.ob, o.t.st, o.t.marks, o.t.ret, o.t.cred,
                      o.t.cohort, o.t.frame);
        out += b;
    }
    char b[160];
    std::snprintf(b, sizeof b, " dev{phys %d phase %d rec %d owed %d frees %d idle %d held %d L %d/%d/%d used %d/%d/%d}",
                  s.phys, s.phase, s.recovering, s.owed, s.nFree, s.nIdle, s.held, s.L[0], s.L[1], s.L[2], s.used[0],
                  s.used[1], s.used[2]);
    return out + b;
}
Counts explore(const World& w) {
    Counts c;
    std::unordered_map<std::string, uint32_t> seen;
    std::vector<State> states;
    std::vector<std::pair<uint32_t, uint8_t>> parent;  // (state, transition << 2 | who + 1)
    std::vector<uint32_t> edgeAt, edges;               // the non-frozen edges, by state (the cycle check)
    std::vector<uint8_t> edgeT;
    auto trail = [&](uint32_t at) {
        std::string t;
        for (uint32_t x = at; x != 0;) {
            const auto [p, tr] = parent[x];
            t = std::string(" ") + tName(T(tr >> 2)) + ((tr & 3) ? (tr & 3) == 1 ? "(A)" : "(B)" : "") + t;
            x = p;
        }
        return t;
    };
    auto fail = [&](int kind, const std::string& what, uint32_t at) {
        if (c.failure[kind].empty()) c.failure[kind] = what + " [" + describe(w) + "]:" + trail(at) + "; at it:" + dump(states[at]);
    };
    const State s0 = initial(w);
    seen.emplace(key(s0), 0);
    states.push_back(s0);
    parent.push_back({0, 0});
    for (uint32_t at = 0; at < states.size(); ++at) {
        const State s = states[at];
        const std::vector<Next> next = successors(s, w);
        c.transitions += next.size();
        edgeAt.push_back(uint32_t(edges.size()));
        if (next.empty()) {
            ++c.quiescent;
            for (int i = 0; i < 2; ++i)
                if (w.o[i].kind != KNone && s.o[i].ph != Done && s.o[i].ph != Never)
                    fail(KTerminal, std::string(i ? "B" : "A") + " left unserved at quiescence", at);
        }
        bool onlyMayNever = true;
        for (const Next& n : next) onlyMayNever &= n.t == T::HolderRelease || n.t == T::Restore;
        if (onlyMayNever) {
            ++c.sleepers;
            for (int i = 0; i < 2; ++i) {
                if (w.o[i].kind == KNone || s.o[i].ph != Waiting || s.o[i].t.st != Registered) continue;
                const Res r = retryAlone(s, w, i);
                const std::string who = i ? "B" : "A";
                if (r == RPub)
                    fail(KStrand, who + " asleep while its retry alone would be served (with only events that may never come left)", at);
                if (r == RNever)
                    fail(KTerminal, who + " asleep while its retry would be answered never (with only events that may never come left)", at);
            }
        }
        for (const Next& n : next) {
            uint32_t to;
            auto it = seen.find(key(n.s));
            if (it == seen.end()) {
                to = uint32_t(states.size());
                seen.emplace(key(n.s), to);
                states.push_back(n.s);
                parent.push_back({at, uint8_t(int(n.t) << 2 | (n.who + 1))});
            } else {
                to = it->second;
            }
            if (!n.bad.empty()) {
                const int k = n.bad.find("gate entries") != std::string::npos ? KGate : KNever;
                if (c.failure[k].empty())
                    c.failure[k] = n.bad + " [" + describe(w) + "]:" + trail(at) + " " + tName(n.t) +
                                   (n.who >= 0 ? n.who ? "(B)" : "(A)" : "") + "; before it:" + dump(s);
            }
            c.maxEntries = std::max<uint64_t>(c.maxEntries, n.s.entries);
            if (n.frozen && n.t != T::Arrive && n.t != T::Release && n.t != T::HolderRelease && n.t != T::Cut &&
                n.t != T::Restore && n.t != T::Grow)
                ++c.publications;
            if (!n.frozen) edges.push_back(to), edgeT.push_back(uint8_t(int(n.t) << 2 | (n.who + 1)));
        }
    }
    edgeAt.push_back(uint32_t(edges.size()));
    c.states = states.size();
    // The cycle check: Kahn's algorithm over the non-frozen edges; what is left lies on or behind a cycle.
    std::vector<uint32_t> indeg(states.size(), 0);
    for (uint32_t e : edges) ++indeg[e];
    std::vector<uint32_t> q;
    for (uint32_t x = 0; x < states.size(); ++x)
        if (!indeg[x]) q.push_back(x);
    for (size_t h = 0; h < q.size(); ++h)
        for (uint32_t e = edgeAt[q[h]]; e < edgeAt[q[h] + 1]; ++e)
            if (--indeg[edges[e]] == 0) q.push_back(edges[e]);
    if (q.size() != states.size()) {
        // Every state left has a predecessor left: walk backwards until one repeats, then read the cycle forwards.
        std::vector<std::vector<std::pair<uint32_t, uint8_t>>> pred(states.size());
        for (uint32_t x = 0; x < states.size(); ++x)
            if (indeg[x])
                for (uint32_t e = edgeAt[x]; e < edgeAt[x + 1]; ++e)
                    if (indeg[edges[e]]) pred[edges[e]].push_back({x, edgeT[e]});
        uint32_t x = 0;
        while (!indeg[x]) ++x;
        std::vector<int> pos(states.size(), -1);
        std::vector<std::pair<uint32_t, uint8_t>> back;  // (predecessor, the edge's transition into the state before)
        while (pos[x] < 0) {
            pos[x] = int(back.size());
            back.push_back(pred[x].front());
            x = pred[x].front().first;
        }
        std::string cyc;
        for (size_t k = back.size(); k-- > size_t(pos[x]);) {
            const uint8_t tr = back[k].second;
            cyc += std::string(cyc.empty() ? "" : " ") + tName(T(tr >> 2)) + ((tr & 3) ? (tr & 3) == 1 ? "(A)" : "(B)" : "");
        }
        if (c.failure[KCycle].empty())
            c.failure[KCycle] = "a cycle with arrivals, releases, publications, grows and limit changes frozen [" +
                                describe(w) + "]: reached by" + trail(x) + "; then " + cyc;
    }
    return c;
}

// ---- The worlds.
Spec adm(int a, int b) {
    Spec x;
    x.kind = KAdm, x.root = kF, x.sz[0] = uint8_t(a), x.sz[1] = uint8_t(b);
    return x;
}
Spec cre(int root, int a, int b = 0) {
    Spec x;
    x.kind = KCre, x.root = uint8_t(root), x.sz[0] = uint8_t(a), x.sz[1] = uint8_t(b);
    return x;
}
Spec plc(int frame, int chunk, int extra = 0, int deficit = 0, int unwind = 0, int kind = 1) {
    Spec x;
    x.kind = KPlc, x.root = kF, x.frame = uint8_t(frame), x.sz[0] = uint8_t(chunk), x.extra = uint8_t(extra);
    x.deficit = uint8_t(deficit), x.unwind = uint8_t(unwind), x.pk = uint8_t(kind);
    return x;
}
World world(std::string name, Spec a, Spec b, int cap, int lf, int lr = 8, int ld = 8) {
    World w;
    w.name = std::move(name), w.o[0] = a, w.o[1] = b, w.cap = uint8_t(cap);
    w.L[kF] = uint8_t(lf), w.L[kR] = uint8_t(lr), w.L[kD] = uint8_t(ld);
    return w;
}
// The named worlds: each red under the form it names, with the kind of failure it names, and green under the fourth.
struct Named {
    World w;
    Form red;
    int kind;
    int redMut = 0;  // red under the fourth form with this mutation (the section before a ruling), else under `red`
};
std::vector<Named> namedWorlds() {
    std::vector<Named> v;
    // B1: a fair livelock though each fits alone (the empty pool's limit 4, the device's 2; two admissions of 1 + 1).
    v.push_back({world("B1", adm(1, 1), adm(1, 1), 2, 4), Form::Today, KCycle});
    // B2: a cross-root strand (a persistent unit; B's derived range fills the device before it is counted; A's resident
    // range is refused and registers before B publishes, then B drops it).
    {
        World w = world("B2", cre(kD, 1), cre(kR, 1), 2, 4, 4, 4);
        w.holder = 1, w.holderRoot = kR;
        v.push_back({w, Form::Today, KStrand});
    }
    // One contender beside a persistent holder that fills the device: the drain end calls it again and again.
    {
        World w = world("one contender, persistent holder", adm(1, 0), Spec{}, 1, 2);
        w.holder = 1, w.holderRoot = kR;
        v.push_back({w, Form::First, KCycle});
    }
    // The device holds 1: A's two parts take it with its first, refused its second; B (1) refused beside A's pending
    // speculative free is answered never though it fits.
    v.push_back({world("cap-1 speculative never", adm(1, 1), adm(1, 0), 1, 4), Form::First, KNever});
    // M1: two creations overlapping on a device that refuses every make, registered late.
    v.push_back({world("M1 overlapping creators", cre(kR, 1), cre(kR, 1), 0, 2, 2, 2), Form::Today, KTerminal});
    // M2: a limit cut for good below an admission's unstarted make; the terminal check.
    {
        World w = world("M2 permanent cut", adm(2, 0), Spec{}, 4, 2);
        w.cut = 1;
        v.push_back({w, Form::Today, KTerminal});
    }
    // M5: a persistent unit and another root's unit; parts 1 + 2; the second refused; the other root's unit released
    // between the refusal and its sample. Today's bound took the call's own bytes out of the commit's sample too.
    {
        World w = world("M5 the commit's sample", adm(1, 2), cre(kD, 1), 4, 4);
        w.holder = 1, w.holderRoot = kR;
        v.push_back({w, Form::Today, KStrand});
    }
    // G1: a credit on another root (a cut restored) under a gated call's feet. Before the ruling, the device went
    // Normal at once: a Normal maker's prefix met the gated call, whose never-judgement then answered never though it
    // fits.
    {
        World w = world("G1 back to Normal under a gated call", adm(1, 1), cre(kR, 1), 1, 2, 1, 1);
        w.cut = 2, w.cutRoot = kF;
        v.push_back({w, Form::Fourth, KNever, 12});
    }
    // G2: a placement whose frame and chunk the device can never hold together, beside an admission its frame's
    // credit blocks. Before the ruling, its own frame counted as something that can come back: never unanswered.
    v.push_back({world("G2 a placement waits on its own frame", plc(1, 1, 1), adm(1, 1), 1, 2, 1, 1), Form::Fourth,
                 KTerminal, 13});
    // Placements. A competitor admission holds the frame root's last credit or pool room, and is undone by a limit cut
    // for good (its rollback) before the placement registers.
    {
        World w = world("placement: extra credit refused before its claim", plc(1, 1, 1), adm(1, 1), 6, 3);
        w.cut = 1;
        v.push_back({w, Form::First, KStrand});
    }
    {
        World w = world("placement: the readback top-up", plc(1, 0, 1), adm(1, 1), 6, 3);
        w.cut = 1;
        v.push_back({w, Form::First, KStrand});
    }
    v.push_back({world("placement: a local deficit and the recording's own unwind", plc(1, 1, 0, 1, 1), Spec{}, 4, 3),
                 Form::First, KCycle});
    // The placement's chunk is within its reservation; the pool is at its bound with an idle chunk beside B's
    // reservation, so the placement's ask schedules a batch and waits on the bound; B is undone before it registers.
    {
        World w = world("placement: a competitor's rollback before late registration", plc(1, 1), adm(2, 0), 6, 4);
        w.cut = 1, w.idle0 = 0 << 4 | 1;
        v.push_back({w, Form::First, KStrand});
    }
    return v;
}

// The family: every unordered pair of the programs (and each alone), each class's worlds over the device's capacity,
// a persistent holder, the frame root's limit, the other roots' limits, a limit cut, an idle chunk and optional tickets.
std::vector<Spec> programs() {
    return {adm(1, 0), adm(2, 0), adm(1, 1), adm(2, 1), adm(1, 2), cre(kR, 1), cre(kD, 1), cre(kR, 1, 1),
            cre(kD, 2), cre(kD, 1, 1), plc(1, 1), plc(1, 1, 1), plc(1, 0, 1), plc(1, 1, 0, 1, 1), plc(2, 1),
            plc(1, 2, 1)};
}
std::string specName(const Spec& x) {
    char b[48];
    if (x.kind == KNone) return "none";
    if (x.kind == KAdm) std::snprintf(b, sizeof b, "adm%d%d", x.sz[0], x.sz[1]);
    else if (x.kind == KCre) std::snprintf(b, sizeof b, "cre%c%d%d", "FRD"[x.root], x.sz[0], x.sz[1]);
    else std::snprintf(b, sizeof b, "plc%d%d%d%d%d", x.frame, x.sz[0], x.extra, x.deficit, x.unwind);
    return b;
}
struct Class {
    Spec a, b;
    std::string name() const { return specName(a) + "+" + specName(b); }
};
std::vector<Class> classes() {
    const auto ps = programs();
    std::vector<Class> out;
    for (size_t i = 0; i < ps.size(); ++i) {
        out.push_back({ps[i], Spec{}});
        for (size_t j = i; j < ps.size(); ++j) out.push_back({ps[i], ps[j]});
    }
    return out;
}
int devNeed(const Spec& x) { return x.kind == KPlc ? x.frame + x.sz[0] : x.total(); }
int creditOn(const Spec& x, int r) {
    if (x.kind == KNone) return 0;
    if (x.kind == KCre) return x.root == r ? x.total() : 0;
    if (r != kF) return 0;
    return x.kind == KAdm ? x.total() : x.reservation() + x.extra + (x.deficit ? x.sz[0] : 0);
}
// Whether the world starts admissibly: what is held at the start fits the device and the limits.
bool admissible(const World& w) {
    const State s = initial(w);
    return s.phys <= w.cap && s.held <= w.L[kF] && s.used[kF] <= w.L[kF] && s.used[kR] <= w.L[kR] &&
           s.used[kD] <= w.L[kD];
}
int poolOn(const Spec& x) { return x.kind == KAdm ? x.total() : x.kind == KPlc ? x.frame + x.sz[0] : 0; }
std::vector<World> worlds(const Class& c) {
    std::vector<World> out;
    const Spec& a = c.a;
    const Spec& b = c.b;
    const int big = std::max(devNeed(a), devNeed(b)), sum = devNeed(a) + devNeed(b);
    const bool pool = a.kind == KAdm || a.kind == KPlc || b.kind == KAdm || b.kind == KPlc;
    // The roots a cut may lower: each owner's own.
    std::set<int> cutRoots;
    for (const Spec* x : {&a, &b})
        if (x->kind != KNone) cutRoots.insert(x->kind == KCre ? x->root : kF);
    for (int holder = 0; holder < 3; ++holder) {
        const int h = holder ? 1 : 0;
        std::set<int> caps;
        for (int cap : {big - 1, big, sum - 1, sum})
            if (cap >= 0) caps.insert(cap + h);
        // The frame root: both its credit and its pool's bound (2 when no owner uses it).
        const int fBig = std::max({creditOn(a, kF), creditOn(b, kF), poolOn(a), poolOn(b)});
        const int fSum = std::max(creditOn(a, kF) + creditOn(b, kF), poolOn(a) + poolOn(b));
        std::set<int> lfs;
        for (int l : {fBig, fSum - 1, fSum})
            if (l >= std::max(1, fBig)) lfs.insert(l);
        if (lfs.empty()) lfs.insert(2);
        for (int cap : caps)
            for (int lf : lfs)
                for (int tight = 0; tight < 2; ++tight)
                    for (int cut = 0; cut < 3; ++cut)
                        for (int cr : cutRoots)
                            for (int idle = 0; idle < 2; ++idle)
                                for (int abandon = 0; abandon < 2; ++abandon) {
                                    if (!cut && cr != *cutRoots.begin()) continue;
                                    if (idle && !pool) continue;
                                    if (tight && creditOn(a, kR) + creditOn(b, kR) + creditOn(a, kD) + creditOn(b, kD) == 0)
                                        continue;
                                    World w;
                                    w.o[0] = a, w.o[1] = b, w.cap = uint8_t(cap), w.holder = uint8_t(h);
                                    w.holderRoot = uint8_t(holder == 2 ? kD : kR);
                                    w.L[kF] = uint8_t(lf);
                                    for (int r : {kR, kD}) {
                                        const int mine = h && w.holderRoot == r ? h : 0;
                                        const int need = creditOn(a, r) + creditOn(b, r) + mine;
                                        const int one = std::max(creditOn(a, r), creditOn(b, r)) + mine;
                                        w.L[r] = uint8_t(std::max(2, tight ? one : need));
                                    }
                                    if (cut && w.L[cr] < 2) continue;
                                    w.cut = uint8_t(cut), w.cutRoot = uint8_t(cr);
                                    w.idle0 = uint8_t(idle ? (0 << 4 | 1) : 0), w.abandon = uint8_t(abandon);
                                    if (admissible(w)) out.push_back(w);
                                }
    }
    return out;
}

// ---- Running it.
struct ClassResult {
    std::string name;
    uint64_t worlds = 0, states = 0, transitions = 0, quiescent = 0, sleepers = 0, publications = 0, maxStates = 0;
    uint64_t maxEntries = 0;
    double seconds = 0;
    std::string failure;
};
void add(ClassResult& r, const Counts& c) {
    ++r.worlds;
    r.states += c.states, r.transitions += c.transitions, r.quiescent += c.quiescent, r.sleepers += c.sleepers;
    r.publications += c.publications, r.maxStates = std::max(r.maxStates, c.states);
    r.maxEntries = std::max(r.maxEntries, c.maxEntries);
}
ClassResult runClass(const Class& cl) {
    gForm = Form::Fourth, gMut = gMutBase;
    ClassResult r;
    r.name = cl.name();
    const auto t0 = std::chrono::steady_clock::now();
    for (const World& w : worlds(cl)) {
        const Counts c = explore(w);
        add(r, c);
        if (c.red()) {
            r.failure = c.first();
            break;
        }
    }
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return r;
}
// The named worlds: each green under the fourth form, and red under its named form with its named kind.
ClassResult runNamed() {
    gForm = Form::Fourth, gMut = gMutBase;
    ClassResult r;
    r.name = "named";
    const auto t0 = std::chrono::steady_clock::now();
    for (const Named& n : namedWorlds()) {
        gForm = Form::Fourth;
        const Counts g = explore(n.w);
        add(r, g);
        std::printf("[room-model] named %s: fourth %s, %llu states, %llu transitions, at most %llu gate entries\n",
                    n.w.name.c_str(), g.red() ? "RED" : "green", (unsigned long long)g.states,
                    (unsigned long long)g.transitions, (unsigned long long)g.maxEntries);
        if (g.red() && r.failure.empty()) r.failure = n.w.name + " is red under the fourth form: " + g.first();
        if (gMutBase) continue;
        gForm = n.red, gMut = n.redMut;
        const Counts x = explore(n.w);
        gForm = Form::Fourth, gMut = gMutBase;
        add(r, x);
        const bool named = !x.failure[n.kind].empty();
        const std::string under = n.redMut ? "fourth with mutation " + std::to_string(n.redMut) : formName(n.red);
        std::printf("[room-model] named %s: %s %s (%s): %s\n", n.w.name.c_str(), under.c_str(),
                    named ? "red as named" : "NOT RED as named", kindName(n.kind),
                    named ? x.failure[n.kind].c_str() : x.first().c_str());
        if (!named && r.failure.empty())
            r.failure = n.w.name + " is not red under " + under + " with " + kindName(n.kind);
    }
    std::fflush(stdout);
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return r;
}
// The gate's classes: a sub-family of every kind pair, run whole.
std::vector<Class> gateClasses() {
    return {{adm(1, 1), adm(1, 1)}, {adm(1, 1), cre(kR, 1)}, {cre(kD, 1), cre(kR, 1, 1)}, {plc(1, 1, 1), adm(1, 1)},
            {plc(1, 0, 1), cre(kR, 1)}, {plc(1, 1, 0, 1, 1), adm(1, 0)}};
}

// ---- The family, sharded (PALLADION_ROOM_MODEL=family, then =stamp, with PALLADION_ROOM_MODEL_DIR). Each unit (a
// class, or the named worlds) is independent and deterministic, so its marker (<dir>/<unit>.done, written whole)
// carries its verdict, counts and CPU-s at the sources' digest, and a relaunch runs only the units not marked at the
// digest it was built from. The stamp is written only by the stamp step, which refuses a missing unit, a red one, or one
// marked at another digest than its own sources'.
struct Unit {
    std::string file, name;
    uint64_t weight;
    std::function<ClassResult()> run;
};
std::vector<Unit> familyUnits() {
    std::vector<Unit> us;
    for (const Class& c : classes()) {
        const uint64_t weight = uint64_t(devNeed(c.a) + devNeed(c.b)) * 4 + (c.a.kind == KPlc) + (c.b.kind == KPlc);
        us.push_back({"class-" + c.name() + ".done", "class " + c.name(), weight, [c] { return runClass(c); }});
    }
    us.push_back({"named.done", "named", 0, [] { return runNamed(); }});
    return us;
}
std::string readWhole(const std::string& path, bool* ok) {
    std::string text;
    std::FILE* fp = std::fopen(path.c_str(), "rb");
    *ok = fp != nullptr;
    if (!fp) return text;
    char buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, fp)) > 0;) text.append(buf, n);
    std::fclose(fp);
    return text;
}
bool writeWhole(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    std::FILE* fp = std::fopen(tmp.c_str(), "wb");
    if (!fp) return false;
    bool ok = std::fwrite(text.data(), 1, text.size(), fp) == text.size();
    ok = std::fflush(fp) == 0 && ::fsync(::fileno(fp)) == 0 && ok;
    ok = std::fclose(fp) == 0 && ok;
    return ok && std::rename(tmp.c_str(), path.c_str()) == 0;
}
std::map<std::string, std::string> readMarker(const std::string& path) {
    std::map<std::string, std::string> m;
    bool ok = false;
    const std::string text = readWhole(path, &ok);
    for (size_t at = 0; ok && at < text.size();) {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        const std::string line = text.substr(at, e - at);
        const size_t sp = line.find(' ');
        m[line.substr(0, sp)] = sp == std::string::npos ? "" : line.substr(sp + 1);
        at = e + 1;
    }
    return m;
}
bool writeMarker(const std::string& path, const std::string& digest, const std::string& unit, const ClassResult& r) {
    std::string failure = r.failure;
    std::replace(failure.begin(), failure.end(), '\n', ' ');
    char b[512];
    std::snprintf(b, sizeof b,
                  "digest %s\nunit %s\nverdict %s\nworlds %llu\nstates %llu\ntransitions %llu\nquiescent %llu\n"
                  "sleepers %llu\npublications %llu\nlargest %llu\nentries %llu\ncpu %.1f\n",
                  digest.c_str(), unit.c_str(), r.failure.empty() ? "green" : "red", (unsigned long long)r.worlds,
                  (unsigned long long)r.states, (unsigned long long)r.transitions, (unsigned long long)r.quiescent,
                  (unsigned long long)r.sleepers, (unsigned long long)r.publications, (unsigned long long)r.maxStates,
                  (unsigned long long)r.maxEntries, r.seconds);
    return writeWhole(path, std::string(b) + "failure " + failure + "\n");
}
// The threads the family may use now: the count in <dir>/threads, re-read before each unit, else the default.
int allowedThreads(const std::string& dir, int fallback) {
    std::FILE* fp = std::fopen((dir + "/threads").c_str(), "rb");
    if (!fp) return fallback;
    int n = -1;
    const bool ok = std::fscanf(fp, "%d", &n) == 1;
    std::fclose(fp);
    return ok && n >= 0 ? n : fallback;
}
std::string runFamily(const std::string& dir, const std::string& digest, int threads) {
    const auto us = familyUnits();
    std::vector<size_t> todo;
    for (size_t i = 0; i < us.size(); ++i) {
        const auto mk = readMarker(dir + "/" + us[i].file);
        const auto d = mk.find("digest"), u = mk.find("unit");
        if (d == mk.end() || d->second != digest || u == mk.end() || u->second != us[i].name) todo.push_back(i);
    }
    std::stable_sort(todo.begin(), todo.end(), [&](size_t x, size_t y) { return us[x].weight > us[y].weight; });
    std::printf("[room-model] family at %s: %zu units, %zu marked at this digest, running %zu\n", digest.c_str(),
                us.size(), us.size() - todo.size(), todo.size());
    std::fflush(stdout);
    std::atomic<size_t> next{0};
    std::mutex m;
    std::string failure;
    const int spawn = std::max(threads, int(std::thread::hardware_concurrency()));
    std::vector<std::thread> ts;
    for (int t = 0; t < spawn; ++t)
        ts.emplace_back([&, t] {
            for (;;) {
                if (next.load() >= todo.size()) return;
                if (t >= allowedThreads(dir, threads)) {
                    std::this_thread::sleep_for(std::chrono::seconds(15));
                    continue;
                }
                const size_t j = next.fetch_add(1);
                if (j >= todo.size()) return;
                const Unit& u = us[todo[j]];
                const ClassResult r = u.run();
                const bool wrote = writeMarker(dir + "/" + u.file, digest, u.name, r);
                std::lock_guard<std::mutex> l(m);
                std::printf("[room-model-done] %s worlds %llu states %llu largest %llu %.1f s%s%s%s\n", u.name.c_str(),
                            (unsigned long long)r.worlds, (unsigned long long)r.states,
                            (unsigned long long)r.maxStates, r.seconds, wrote ? "" : " (its marker was NOT written)",
                            r.failure.empty() ? "" : " FAILED: ", r.failure.c_str());
                std::fflush(stdout);
                if (failure.empty() && !r.failure.empty()) failure = u.name + ": " + r.failure;
                if (failure.empty() && !wrote) failure = "cannot write " + dir + "/" + u.file;
            }
        });
    for (auto& t : ts) t.join();
    return failure;
}
std::string stampFamily(const std::string& dir, const std::string& digest, std::string* refused) {
    const auto us = familyUnits();
    std::vector<std::pair<std::string, ClassResult>> cls;
    ClassResult named;
    for (const Unit& u : us) {
        auto mk = readMarker(dir + "/" + u.file);
        if (mk.empty()) return *refused = "no marker for " + u.name + " (" + u.file + ")", std::string();
        if (mk["unit"] != u.name) return *refused = u.file + " marks another unit: " + mk["unit"], std::string();
        if (mk["digest"] != digest)
            return *refused = u.name + " is marked at digest " + mk["digest"] + ", the sources are at " + digest +
                              " (mixed digests)",
                   std::string();
        if (mk["verdict"] != "green") return *refused = u.name + " is red: " + mk["failure"], std::string();
        auto n = [&](const char* k) { return uint64_t(std::strtoull(mk[k].c_str(), nullptr, 10)); };
        ClassResult r;
        r.name = u.name, r.worlds = n("worlds"), r.states = n("states"), r.transitions = n("transitions");
        r.quiescent = n("quiescent"), r.sleepers = n("sleepers"), r.publications = n("publications");
        r.maxStates = n("largest"), r.maxEntries = n("entries"), r.seconds = std::strtod(mk["cpu"].c_str(), nullptr);
        if (u.name == "named") named = r;
        else cls.push_back({u.name, r});
    }
    std::sort(cls.begin(), cls.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    uint64_t worlds = 0, states = 0, transitions = 0, maxStates = 0, maxEntries = 0, perClass = 1469598103934665603ull;
    double cpu = 0;
    std::string lines;
    for (const auto& [name, r] : cls) {
        worlds += r.worlds, states += r.states, transitions += r.transitions, cpu += r.seconds;
        maxStates = std::max(maxStates, r.maxStates), maxEntries = std::max(maxEntries, r.maxEntries);
        const std::string line = name + " worlds " + std::to_string(r.worlds) + " states " + std::to_string(r.states) +
                                 " transitions " + std::to_string(r.transitions);
        for (unsigned char ch : line) perClass = (perClass ^ ch) * 1099511628211ull;
        char tail[160];
        std::snprintf(tail, sizeof tail, " quiescent %llu sleepers %llu publications %llu largest %llu entries %llu cpu %.1f\n",
                      (unsigned long long)r.quiescent, (unsigned long long)r.sleepers,
                      (unsigned long long)r.publications, (unsigned long long)r.maxStates,
                      (unsigned long long)r.maxEntries, r.seconds);
        lines += line + tail;
    }
    char head[1024];
    std::snprintf(head, sizeof head,
                  "fnv1a64 %s classes %zu worlds %llu states %llu transitions %llu perclass %016llx\n"
                  "named: %llu worlds (fourth and their red forms), %llu states\n"
                  "checks: sound never, gate entries at most k (most seen %llu), quiescent feasibility and terminality, "
                  "acyclic with arrivals, releases, publications, grows and limit changes frozen\n"
                  "cpu-s: classes %.0f, named %.0f; largest world %llu states\n",
                  digest.c_str(), cls.size(), (unsigned long long)worlds, (unsigned long long)states,
                  (unsigned long long)transitions, (unsigned long long)perClass, (unsigned long long)named.worlds,
                  (unsigned long long)named.states, (unsigned long long)maxEntries, cpu, named.seconds,
                  (unsigned long long)maxStates);
    const std::string text = head + lines;
    if (!writeWhole(dir + "/need_model.stamp", text))
        return *refused = "cannot write " + dir + "/need_model.stamp", std::string();
    return text;
}
}  // namespace roommodel
}  // namespace
// PALLADION_ROOM_MODEL: "gate" (the default: the named worlds, green under the fourth form and red under their named
// forms, and the gate's classes), "smoke" (B1 alone), "named" (the named worlds alone), "family" (every unit not yet
// marked in PALLADION_ROOM_MODEL_DIR at these sources' digest), "stamp" (the stamp from that directory's markers),
// "sample:<n>" (every n-th class, with its time and size: the family's cost); PALLADION_ROOM_MODEL_MUT: a mutation
// (1-13) of the fourth form, which must be red on the gate's set; PALLADION_ROOM_MODEL_THREADS: the threads (8).
TEST(FramePool, TheRoomModelHoldsLivenessOverItsWorlds) {
    using namespace roommodel;
    const char* modeEnv = std::getenv("PALLADION_ROOM_MODEL");
    const std::string mode = modeEnv ? modeEnv : "gate";
    const char* mutEnv = std::getenv("PALLADION_ROOM_MODEL_MUT");
    gMutBase = gMut = mutEnv ? std::atoi(mutEnv) : 0;
    gForm = Form::Fourth;
    const char* thrEnv = std::getenv("PALLADION_ROOM_MODEL_THREADS");
    const int threads = thrEnv ? std::max(1, std::atoi(thrEnv)) : 8;
    if (mode == "family" || mode == "stamp") {
        ASSERT_EQ(gMut, 0) << "the family runs unmutated";
        const char* dirEnv = std::getenv("PALLADION_ROOM_MODEL_DIR");
        ASSERT_TRUE(dirEnv && *dirEnv) << "the family's markers need PALLADION_ROOM_MODEL_DIR";
        std::string err;
        const std::string d = needstamp::digest(&err);
        ASSERT_FALSE(d.empty()) << err;
        if (mode == "family") {
            const std::string failure = runFamily(dirEnv, d, threads);
            std::printf("[room-model] family at %s: %s\n", d.c_str(),
                        failure.empty() ? "every unit run is green; PALLADION_ROOM_MODEL=stamp writes the stamp"
                                        : failure.c_str());
            EXPECT_TRUE(failure.empty()) << failure;
            return;
        }
        std::string refused;
        const std::string text = stampFamily(dirEnv, d, &refused);
        ASSERT_FALSE(text.empty()) << "the stamp is refused: " << refused;
        std::printf("[room-model] stamp, written to %s/need_model.stamp:\n%s", dirEnv, text.c_str());
        return;
    }
    std::vector<ClassResult> results;
    std::mutex m;
    auto parallel = [&](size_t n, const std::function<ClassResult(size_t)>& f) {
        std::atomic<size_t> next{0};
        std::vector<std::thread> ts;
        for (int t = 0; t < threads; ++t)
            ts.emplace_back([&] {
                for (size_t j; (j = next.fetch_add(1)) < n;) {
                    ClassResult r = f(j);
                    std::lock_guard<std::mutex> l(m);
                    std::printf("[room-model-done] %s worlds %llu states %llu largest %llu %.1f s%s%s\n",
                                r.name.c_str(), (unsigned long long)r.worlds, (unsigned long long)r.states,
                                (unsigned long long)r.maxStates, r.seconds, r.failure.empty() ? "" : " FAILED: ",
                                r.failure.c_str());
                    std::fflush(stdout);
                    results.push_back(std::move(r));
                }
            });
        for (auto& t : ts) t.join();
    };
    const auto t0 = std::chrono::steady_clock::now();
    if (mode == "smoke") {
        gForm = Form::Fourth;
        const Counts c = explore(namedWorlds()[0].w);
        ClassResult r;
        r.name = "B1";
        add(r, c);
        r.failure = c.first();
        results.push_back(r);
    } else if (mode.rfind("class:", 0) == 0) {
        for (const Class& c : classes())
            if (c.name() == mode.substr(6)) results.push_back(runClass(c));
    } else if (mode == "named") {
        results.push_back(runNamed());
    } else if (mode == "gate") {
        results.push_back(runNamed());
        const auto gc = gateClasses();
        parallel(gc.size(), [&](size_t j) { return runClass(gc[j]); });
    } else if (mode.rfind("sample:", 0) == 0) {
        const auto cs = classes();
        const size_t every = std::max<size_t>(1, std::strtoul(mode.c_str() + 7, nullptr, 10));
        std::vector<size_t> pick;
        for (size_t j = 0; j < cs.size(); j += every) pick.push_back(j);
        std::printf("[room-model] %zu classes, running %zu\n", cs.size(), pick.size());
        parallel(pick.size(), [&](size_t j) { return runClass(cs[pick[j]]); });
    } else {
        FAIL() << "unknown PALLADION_ROOM_MODEL " << mode;
    }
    uint64_t worlds = 0, states = 0, transitions = 0, quiescent = 0, sleepers = 0, maxStates = 0, maxEntries = 0;
    double cpu = 0;
    std::string failure;
    for (const ClassResult& r : results) {
        worlds += r.worlds, states += r.states, transitions += r.transitions, quiescent += r.quiescent;
        sleepers += r.sleepers, maxStates = std::max(maxStates, r.maxStates), cpu += r.seconds;
        maxEntries = std::max(maxEntries, r.maxEntries);
        if (failure.empty() && !r.failure.empty()) failure = r.name + ": " + r.failure;
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("[room-model] %s, mutation %d: %zu units, %llu worlds, %llu states, %llu transitions, %llu quiescent, "
                "%llu sleeper checks, at most %llu gate entries, largest world %llu states; %.0f CPU-s, %.0f s wall\n",
                mode.c_str(), gMut, results.size(), (unsigned long long)worlds, (unsigned long long)states,
                (unsigned long long)transitions, (unsigned long long)quiescent, (unsigned long long)sleepers,
                (unsigned long long)maxEntries, (unsigned long long)maxStates, cpu, wall);
    if (gMut) {
        std::printf("[room-model] mutation %d: %s\n", gMut, failure.empty() ? "GREEN (not caught)" : failure.c_str());
        EXPECT_FALSE(failure.empty()) << "mutation " << gMut << " was not caught";
        return;
    }
    EXPECT_TRUE(failure.empty()) << failure;
}
// ---- need-model sources: end

// The gate's guard on the whole family (the stamp's comment above): the committed stamp's digest is the sources' now.
TEST(FramePool, TheNeedModelsWholeWorldStampMatchesItsSources) {
    std::string err;
    const std::string d = needstamp::digest(&err);
    ASSERT_FALSE(d.empty()) << err;
    const std::string path = std::string(PLD_SOURCE_DIR) + "/cpp/gpu/tests/need_model.stamp";
    std::FILE* fp = std::fopen(path.c_str(), "rb");
    ASSERT_TRUE(fp) << "no committed stamp at cpp/gpu/tests/need_model.stamp";
    char line[512] = {};
    const bool read = std::fgets(line, sizeof line, fp) != nullptr;
    std::fclose(fp);
    ASSERT_TRUE(read) << "the stamp is empty";
    char hex[64] = {};
    ASSERT_EQ(std::sscanf(line, "fnv1a64 %63s", hex), 1) << "the stamp's line is malformed: " << line;
    EXPECT_EQ(std::string(hex), d)
        << "the decision's or the model's sources changed since the family last closed: run "
           "PALLADION_ROOM_MODEL=family, then =stamp, with PALLADION_ROOM_MODEL_DIR set, pld_gpu_core_test "
           "--gtest_filter=FramePool.TheRoomModel* on an engineering host and commit the stamp it writes "
           "(cpp/gpu/tests/need_model.stamp). The whole-family stamp is required for a head that changes the model, "
           "`needplan`'s decision or its pressure functions (the gate, the token, the wake predicate), or any site "
           "that calls them; a change elsewhere in the digested sources may ask the coordinator for a seeded 1-in-20 "
           "class sample instead.";
}

}  // namespace
}  // namespace palladion::gpu
