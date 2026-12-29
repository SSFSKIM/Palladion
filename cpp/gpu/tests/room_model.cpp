// The device's room model (gpu.h, "Room"; the fourth form): the exhaustive model of the frame pool's room and the
// device's pressure, its family and named worlds, and the gate's guard on the family's stamp. Part of
// pld_gpu_core_test; its sources are digested for the stamp (needstamp, below).
#include "../src/core.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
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
// needplan::victims a batch's chunks; the Pressure functions, lineageHeld and deviceNever decide who may make
// and how pressure changes. needplan::wakes judges the model's sampled flags; behindGrowths, stallGroups and
// youngestGrowth decide the growth order, closure and circle rule. Around them it states the protocol the device
// keeps: a call's ask under the lock (its obstacles in order, the first met wins), its reservation, its makes one at a
// time outside the lock (each split into the driver's answer, the count and the sample, then the hold that publishes or
// rolls back), a limit cut honoured before an unstarted make, the rollback that retires what a refused call made as
// speculative, frees retired, released by the backend and acknowledged (grouped or one at a time), the pressure step,
// late registration, and the decision pass after every hold (growths, the lowered limit's trim, the recovery, the
// calls).
//
// Owners: two contenders of three kinds, beside an optional persistent holder of device memory: an admission (parts of
// two kinds on the frame root's pool, the pool's bound and its credit, and a share of the queue's memory), a creation (a range, a product's components or a
// surface's planes: makes under the resident or derived root's credit, no pool) and a placement (a recording or stream
// region in a frame it holds already: a local deficit a grow answers, extra credit for a new chunk or a readback
// top-up, the pool's decision for one chunk, the make, the claim and the retry's recheck, the unclaim). The device has a
// constant physical capacity, which lets prefixes succeed again and again. A limit may be cut for good or cut and
// restored; an owner may leave a refusal unregistered (an optional ticket).
//
// Checks, every world:
//  - never is sound: an owner answered never could not be served even with everything but the persistent holder gone;
//  - the gate form's per-entry invariant: every gated entry is its retry lineage's first (an arrival, a readmission or
//    a new request starts a lineage) or follows a moved mark the gate's decision reads (E2, E3)
//    since the lineage's last gated entry; an entry nothing accounts for is named. The derived count: fresh gate
//    entries within one stable Gated interval (no arrival, owner release, publication, limit change, grow,
//    non-speculative return or credit) are at most k, the number of contenders;
//  - token completeness over the gate's decision: no owner is parked on a Device token that does not wake while its
//    request would be served by an attempt now (feasibleNow, an oracle written apart from ask: ungated, the gate, its
//    lineage and its availability left out), unless a wake is due. Due, each class checked as delivered (deliveredDue:
//    from the excused state the due events' owners alone, the driver's reclaim, acknowledgement and pressure steps and
//    the makers in flight, call the waiter or re-judge its request on every path, no caller's act between): a pending
//    non-speculative free (its acknowledgement is E2); a pending recovery of the waiter's own cohort (it completes when
//    the makers and speculative bytes drain); or idle chunks beside a Device waiter (the pressure step retires them).
//    A stall edge's call is already made when due (the token is Called, not parked);
//  - quiescent feasibility and terminality: where only events that may never come are left (the persistent holder's
//    release, a cut's restoration), no registered token sleeps whose retry alone would now be served (feasibility) or
//    answered never (terminality); at quiescence every owner is served and released, or answered never;
//  - the cycle check: with only arrivals, owner releases (the holder's included), successful publications, grows and
//    limit changes frozen, the rest of the state graph (failed makes and their frees inside it) has no cycle.
// Form S (ruled): a linked group of at least two holders, all waiting (even before registration), with no
// outside source of room in their closed scopes, answers its placements AHolderEnds; the caller ends a frame
// holding memory there, its own or another's (Told: ends-self, ends-other). Where every waiting frame waits on a
// growth, the circle rule refuses the youngest registered growth instead (done(false)); that frame stops waiting and
// its caller ends it as a step of its own (unwinds). The caller may also end its frame at any Wait instead of waiting
// (ends-own). An ended frame is readmitted (readmits: atomically, with its chunk exact from
// idle or fresh, not through the gate). A frame's own loan that blocks it is given back while no block sits in it,
// else LoansEnd ends the frame for a readmission without loans. A readback top-up never waits (ReadsInHook).
// Fairness conditions, the callers' contracts (gpu.h): a frame or a readback hold that holds memory and is not
// waiting is eventually ended or dropped by its holder without needing a waiting frame to progress (holders release
// nondeterministically, never frozen out); a frame-local Wait is answered by the caller growing or ending the frame
// (grow and ends-own are always enabled); on AHolderEnds the caller ends at least one frame holding memory in the
// scope, and does not readmit a frame it ended before a surviving waiter has been served (readmits is enabled only
// then, or when no waiter survives, and is inside the cycle check, so an unbounded run of ends and readmissions is a
// cycle).
// Waiting (gpu.h's one definition): from a refusal of one of the frame's own requests, before its late registration
// too, until a runnable wake for room (settled before any stall is judged), its next call, or its end. A retry ends
// waiting and the refusal it may return starts it again in the same step, so no stall is judged across a gap.
// The queue's memory (gpu.h): an admission may ask a share, and a placement's frame may hold one. A chunk of kind 0 that the
// shares take in turn stands while a frame holds it; a share no larger joins it, a larger one takes an idle chunk or makes
// one beside it, one at a time. Its holders are charged together the largest share under each node. A frame admitted
// without loans joins its own size alone, and beside a larger chunk that stands has one of its own that no other joins.
// Products' memory (gpu.h, "A product's memory"): a creation may ask the device for more than its bytes, a size class or a
// chunk, and asks for the bytes alone where that is refused, before it counts as refused. One that may lie in the shared
// chunk that stands takes places there, with no make, and with no gate where it makes nothing at all; a texture's image is
// a make of its own beside a place. The chunk holds a persistent product, whose release may never come, and goes whole when
// nothing is left in it. A place without an image is free as its product goes, with the credit. One with an image is free once
// the image is destroyed: a credit then; or, of a call that came to nothing, as speculative memory is acknowledged.
// The gate form (ruled): a retry revalidates and runs its ungated parts first; a contender then enters the gate only as
// its lineage's first gated entry or after a moved mark the gate reads; otherwise it is answered the standing refusal
// without entering: AHolderEnds while the scope is stalled with it counted, never when nothing but what it holds for
// itself can come back (E6), else Wait on a fresh Device token. A stall-called retry and a told frame's re-call are
// retries like any other.
// PALLADION_ROOM_MODEL_TRAILX=1 annotates a failure's trail with each state's gate entries, phase, owners (phase,
// token obstacle and state, s stall-called, g gated) and the frame root's charge and the pool's bytes.
// Each named world must be green under the fourth form; its red arm, if any, must fail as named under
// an earlier protocol or a mutation.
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

// The fourth form's mutations (PALLADION_ROOM_MODEL_MUT), red except as noted below:
// 1 a speculative acknowledgement moves the return generation; 2 a gated refusal starts a recovery too;
// 3 the gate opens with speculative frees pending; 4 a speculative ack marks no root; 5 a cut's undo waits on the
// marks after the cut, and a root token is not called when a cut makes its request impossible; 6 a placement's extra
// credit or top-up refused with a frame token; 7 a frame token called on the recording's own unwind; 8 a Normal-cohort
// loser judged never as a gated one is; 9 a Device token samples at its refusal, not at its commit; 10 the never-
// judgement counts the call's own rollback as able to come back; 11 a Gate token is not called when the gate becomes
// available; 12 an E2 or E3 under a gated call returns the device to Normal at once (no owed transition, G1); 13 a
// placement's never-judgement and its Device token's E6 count the memory its target frame holds for itself (G2). Form
// S: 14 no stall detection (the section before it); 15-19 the stall not judged on one trigger edge: 15 a holder starts
// waiting (a registration, a growth), 16 a maker in flight ends, 17 a pending free completes, 18 a non-waiting holder
// is released or a frame ended, 19 a limit changes; 20 an ended frame readmitted at once (no contract); 21 LoansEnd
// answered as a wait; 22 LoansEnd answered never; 23 both the youngest-growth refusal and AHolderEnds in a mixed stall;
// 24 the stall ignores makers in flight; 25 the stall ignores pending frees; 26 a stall of one frame; 27 a readback
// top-up waits for its credit; 28 no loan rule (give back, LoansEnd); 29 neither the stall nor the loan rule; 30 the
// readmission contract weakened to "after a surviving waiter has retried" (not served); 31 a record-time device refusal
// (no maker) does not gate the device; 32 a resize's refused or thrown exit does not mark its root; 33 the caller may
// end every frame holding memory in the scope (no survivor; with two answers, after its stall has gone too); 34 the
// call at a stall's edge ends waiting; 35 the AHolderEnds answer ends waiting; 36 a frame woken for room it has not
// retried for counts as waiting; 37 a second fresh gated entry in an unchanged interval (the gate form's suppression
// off: a presented lineage whose marks are unchanged treated as an arrival); 38 the gate holds a contender back though
// a mark it reads has moved; 39 an exposed record-time refusal gets no cleanup opportunity (no recovery, no cohort); 40
// a placement's unclaimed chunk goes idle still carrying the speculative bit, its exit counting nothing speculative
// (the gate opens on it); 41 the stall's fast path skips while fewer than three frames wait; 42 the waiting counter
// stale across a retry that ends and restarts waiting in one step; 43 the standing refusal's finality judged with
// pending frees left out (before they are acknowledged): a premature never (E43, an early retry). 44 the frame whose
// growth the circle rule refused still counts as waiting on its growth until it ends (production's setWaiting(false)
// left out): the rule refuses a second growth while the first frame still holds memory (S13). 45 a lineage value
// accepted across a different shape or scope (L3, L4); 46, 47 the lineage value leaves out one mark the gate reads: E2
// (X2, B1), E3; 48 (its cohort's recovery left out) is retired: the field is removed (kGateReads says why). The stall's
// closure (ruled): 49 one scope, the device's (Y2); 50 a frame's scope its root's, whatever it waits on (Y3); 51 a
// node's scope taken at its root (Y4); 52 the remainder counted as one group, no partner needed (Y5); 53 the fast path
// counts waiters per obstacle (Y1). 54 the idle chunks never returned while the closure counts them outside (I1); 55
// the pool's idle chunks counted outside its scope, though nothing returns them (I2). Growth order (production's): 56 a
// younger growth served out of order, at its grow and in the pass, while an older one on a chain meeting its own waits;
// 57 a growth held behind an older one takes no obstacle (O1); 59 a placement's credit held behind a growth takes no
// obstacle (O2); 60 the circle rule refuses the youngest of any two registered growths, stalled or not (O3: the
// inheritance closes nothing that is open, and a spurious refusal fails as a missed one does). 56 guards against
// starvation under unbounded arrival, which no finite world shows; held by
// Budget.AnOlderGrowthIsServedBeforeYoungerOnesThatArriveAfterItAndWouldFit (core_test.cpp). 58 a frame's gated
// entry kept after a make the device served (its chunk unclaimed): its retry held back while the room is there
// (P1). 61 a Device refusal counted against a stall before its recovery runs (E17).
// The queue's memory: 62 an undone commit's share is a credit (its own rollback lets it into the gate again); 63 a holder's
// end that leaves the chunk others hold calls nobody, though a node's charge fell; 64 the end of the make that others wait
// for calls nobody; 65 a chunk larger than its lone holder's share is no loan of that frame; 66 a frame readmitted without
// loans joins a larger chunk.
// Products' memory: 67 a chunk or class refused counts as the call's refusal, its bytes alone not asked for; 68 a place that is
// free only after its product's credit calls nobody; 69 the place of a call that came to nothing is a credit; 70 it is not
// speculative; 71 a chunk with nothing left in it is not given back.
// Redundancies and retired arms. 2 is redundant since its cohort's recovery left
// the lineage value: the drain end's extra call meets a held-back retry. 8 and 10 are retired by ruling: the
// own-rollback exclusion is gone and never has one judgement, the standing refusal's; 10 restores the old judgement at
// the refusal, which was sound until the device loan rule moved to the standing refusal: it answers never to a frame
// still holding its loan (S12); 8 alters only that judgement (a Normal-cohort loser's retry enters the gate, so the
// standing refusal never meets one).
// 17 is necessary: a hold can drop while a speculative free is pending, leaving only its acknowledgement
// to close the stall (E17s). That acknowledgement marks every root but is no E2, hence no Device wake.
// 19 is redundant in these worlds. A raise removes obstacles. A cut moves the frame generation of every
// affected waiter, including the Frame ticket behind every registered growth here (Y8). The growth still
// counts as waiting, but that ticket enables a retry, whose hold judges again. A direct grow need not have a
// ticket: production must judge the cut itself. 15 is necessary: registering behind an older growth can
// itself close a circle by inheritance.
// 47 removes E3 from the lineage, not the ticket. A credit alone returns no physical memory. Any bytes it
// returns either go to their free (E2 on acknowledgement), or go idle and are reused or retired by the due
// pressure step (E2). This includes a loan's whole chunk; a frame ending after giving it back can return
// credit without returning any more bytes. E3 buys promptness and stays in the gate's decision.
int gMutBase = 0;              // the mutation asked for (PALLADION_ROOM_MODEL_MUT)
thread_local int gMut = 0;     // the one this thread runs under

constexpr int kF = 0, kR = 1, kD = 2;  // the frame root (its pool), the resident root, the derived root
constexpr int kC1 = 3, kC2 = 4;        // two children of the frame root: a frame may be admitted under one
constexpr int kNodes = 5;
// A budget node's parent (-1 for a root), and its root. A request is charged along its node's chain, and every node
// on it has its own limit.
int parentOf(int n) { return n == kC1 || n == kC2 ? kF : -1; }
int rootOfNode(int n) { return parentOf(n) < 0 ? n : parentOf(n); }
// Whether two nodes' chains meet (BudgetImpl::sharesChain): a growth on one may not overtake an older one on the other.
bool sharesChain(int a, int b) {
    for (int n = a; n >= 0; n = parentOf(n))
        for (int m = b; m >= 0; m = parentOf(m))
            if (n == m) return true;
    return false;
}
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
    uint8_t loan = 0;     // KPlc: its frame's chunk is a loan this many bytes larger than its charge
    uint8_t blocked = 0;  // KPlc: a block sits in the loan (else the layer can give the loan back)
    uint8_t rec = 0;      // KPlc: no chunk; record-time device memory (a texture in an existing arena, a pass's open)
    uint8_t rsz = 0;      // KCre: a resize of the world's product to sz[0] (old generation unbound)
    uint8_t thr = 0;      // KCre resize: its make throws
    uint8_t spin = 0;     // never presents its lineage: its every call an arrival (World::spins more, then it gives up)
    uint8_t share = 0;    // KAdm: the share of the queue's memory it asks. KPlc: the one its frame holds
    uint8_t nol = 0;      // KAdm: admitted without loans
    uint8_t stays = 0;    // KAdm: its frame's end may never come (another loop's)
    uint8_t cls = 0;      // KCre: what its class or chunk has beside each make's bytes, asked for first
    uint8_t inp = 0;      // KCre: its parts may lie in the shared chunk (World::chunk)
    uint8_t tex = 0;      // KCre: each part has an image, made after all its memory
    uint8_t borrow = 0;   // presents owner borrow-1's lineage value at its arrival (another request's shape or scope)
    uint8_t total() const { return uint8_t(sz[0] + sz[1]); }
    // KPlc: what its frame's reservation charged at its admission: its chunk too, unless the chunk needs extra credit
    // (the frame's arenas hold its whole reservation) or is a local deficit (a grow's).
    uint8_t reservation() const { return uint8_t(frame + (sz[0] && !extra && !deficit ? sz[0] : 0)); }
};
constexpr int kN = 3;  // owners: the family's pairs leave the third empty; a named world may use all three
inline std::string who(int i) { return std::string(1, char('A' + i)); }
struct World {
    std::string name;
    Spec o[kN];
    uint8_t cap = 0;                       // the device's physical bytes
    uint8_t holder = 0, holderRoot = kR;   // a persistent holder's bytes (a range under that node)
    uint8_t holder2 = 0, holder2Root = kR; // a second persistent range
    uint8_t fh = 0, fhNode = kD;           // a frame under that node holding these bytes, never waiting (another
                                           // loop's), its release an event that may never come
    uint8_t rbHold = 0;                    // a readback hold on a frame's chunk, held from the start: memory in the
                                           // scope that is no frame's own and does not wait (`others`); its drop
                                           // frees nothing a root or the device samples
    uint8_t L[kNodes] = {};                // the nodes' limits (the frame root's is its pool's bound too)
    uint8_t cut = 0;                       // 0 none; 1 a root's limit cut by one for good; 2 cut and restorable
    uint8_t cutRoot = kF;                  // the node whose limit is cut (a root or a child)
    uint8_t idle0 = 0;                     // an idle chunk in the pool at the start: kind << 4 | size (0: none)
    uint8_t q0 = 0;                        // the queue's chunk that stands at the start, held by the placements that share
    uint8_t abandon = 0;                   // an owner may leave a refusal unregistered
    uint8_t prod = 0, prodRoot = kR;       // a product's bytes (held from the start), which resizes resize
    uint8_t chunk = 0, chunkHeld = 0;      // a shared chunk of products under the derived root, and of it a persistent
                                           // product's bytes (its release may never come)
    uint8_t imageRefused = 0;              // the device refuses a creation's second image while `holder` holds
    uint8_t endOwn = 1;                    // a frame's caller may end it at any Wait instead of waiting
    uint8_t early = 0;                     // how many retries before a ticket is called (registered or not) the
                                           // owners may make in all
    uint8_t carryOn = 0;                   // a frame's caller may call again instead of ending the frame whose
                                           // growth the circle rule refused
    uint8_t spins = 2;                     // a spinner's arrivals after its first
    int contenders() const {
        int n = 0;
        for (const Spec& x : o) n += x.kind != KNone;
        return n;
    }
};

// Told: answered an own event the caller acts on (AHolderEnds: it ends a frame holding memory in the scope, its own or
// another's). Ended: its frame ended by its caller (a stall's choice, a Wait it chose not to wait on, LoansEnd), its
// readmission next under the contract. Unwinds: its growth refused by the circle rule (done(false)): not waiting, it
// owes its end, which its caller makes as a step of its own.
enum Ph : uint8_t { Fresh, InCall, Holding, Waiting, Done, Never, Told, Ended, Unwinds };
enum St : uint8_t { SNone, Answered, Registered, Called };
constexpr uint8_t ob(np::Obstacle o) { return uint8_t(o); }
// A token, as flags: each counter it samples has moved since (0 or 1); cohort: 0 none, 1 its recovery pending, 2 done.
// First: e5 a drain end since, gate a gate release since. Today: the device bound.
struct Tok {
    uint8_t ob = 0, st = SNone;
    uint8_t stall = 0;  // called by a stall's edge (form S): still a waiter until it retries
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
    // Plc: readmitted holding no loan (1: on a plain chunk; 2: its caller asked, Reservation::noLoan, after LoansEnd:
    // no chunk is lent to it for a placement either); its unused loan given back
    uint8_t noLoan = 0, gaveBack = 0;
    uint8_t recHeld = 0;                            // Plc: its record-time memory held
    uint8_t mayRedo = 0;                            // Ended: a surviving waiter has been served (or none is left)
    uint8_t re = 0;     // Fresh: readmitted after a stall's end (its arrival is in the cycle check); Ended: by a stall
    // The gate form: its request's retry lineage (a new request, readmission or arrival starts one) has made a gated
    // entry (gl); a mark the gate's decision reads (E2, E3) has moved since that entry (gm).
    uint8_t gl = 0, gm = 0;
    // Cre, a bit per part: in the shared chunk; its memory made with what its class has more. `ex`: that was refused, and
    // the next ask is for the bytes alone.
    uint8_t placed = 0, big = 0, ex = 0;
    Tok t;
};
// The frees: the unreleased ones are each held on the device (at most `cap` of them); the released ones wait only for
// the acknowledgement, which takes them all at once, so they are kept merged by kind (pushReleased): at most four.
constexpr int kMaxIdle = 6, kMaxFree = 12;
struct State {
    Own o[kN];
    uint8_t phys = 0, live = 0;          // the device's bytes; today: what the core counts (made less published)
    uint8_t used[kNodes] = {}, L[kNodes] = {};
    uint8_t held = 0, retiring = 0;      // the pool's
    uint8_t holder2 = 0, fh = 0;         // the second range, the frame holder: 1 held, 2 released
    uint8_t nIdle = 0, idle[kMaxIdle] = {};  // the oldest first: kind << 4 | spec << 3 | size
    uint8_t nFree = 0, fr[kMaxFree] = {};    // sorted: size << 3 | spec << 2 | pool << 1 | released
    uint8_t holder = 0;                  // 1 holds, 2 released
    uint8_t cut = 0;                     // 0 available, 1 cut, 2 restored
    uint8_t phase = 0;                   // 0 Normal, 1 Gated, 2 Draining (first wording)
    uint8_t recovering = 0, owed = 0;    // the fourth form's recovery; back to Normal owed to a gated call's exit
    uint8_t entries = 0;                 // gate entries in this stable interval
    uint8_t rb = 0;                      // the readback hold still held
    int8_t nw = 0;                       // frames waiting, as the layer's counter keeps it (the stall's fast path)
    uint8_t viol = 0;                    // a violation the decision pass found (read and cleared by the step)
    uint8_t prod = 0, prodBusy = 0;      // the product's bytes; the resize in flight (owner + 1)
    uint8_t refused = 0;                 // a record-time device refusal since the device was last Normal
    uint8_t early = 0;                   // early retries made (World::early bounds them)
    uint8_t spun = 0;                    // a spinner's arrivals after its first
    uint8_t ord = 0;                     // the frames' admission order (olderThan)
    // The queue's memory: its chunks' bytes (0: none), which stands, which owner makes one (each + 1), the size of the last
    // that stood; per owner, the chunk its frame holds (+ 1) and what its share is charged.
    uint8_t qb[kN] = {}, qs = 0, qm = 0, ql = 0, qc[kN] = {}, qn[kN] = {};
    // The products' shared chunk: its bytes (0: gone), those free, its persistent product (1 held, 2 released), and the
    // places whose image still stands: of products that went, and of calls that came to nothing.
    uint8_t cb = 0, cg = 0, ch = 0, pp = 0, ps = 0;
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
int rootOf(const World& w, int i) {
    return w.o[i].kind == KCre ? w.o[i].root : w.o[i].kind == KPlc ? rootOfNode(w.o[i].root) : kF;
}
// A frame's node (a placement's `root` names the budget its frame is admitted under), and the chain's operations.
int nodeOf(const World& w, int i) { return w.o[i].kind == KPlc || w.o[i].kind == KAdm ? w.o[i].root : rootOf(w, i); }
bool chainFits(const State& s, int n, int b) {
    for (; n >= 0; n = parentOf(n))
        if (s.used[n] + b > s.L[n]) return false;
    return true;
}
void chainCharge(State& s, int n, int b) {
    for (; n >= 0; n = parentOf(n)) s.used[n] = uint8_t(s.used[n] + b);
}
bool chainLimitsHold(const State& s, int n, int b) {  // whether `b` alone fits every limit on the chain
    for (; n >= 0; n = parentOf(n))
        if (b > s.L[n]) return false;
    return true;
}
bool onChain(int of, int n);
// The queue's memory: how many frames hold chunk c; what it is charged at node n, the largest share under it; whether `own`
// and a share fit the chain (c < 0: a chunk that nothing is charged for yet).
int holdersOf(const State& s, int c) {
    int n = 0;
    for (int i = 0; i < kN; ++i) n += s.qc[i] == c + 1;
    return n;
}
int chargeAt(const State& s, const World& w, int c, int n) {
    int most = 0;
    for (int i = 0; c >= 0 && i < kN; ++i)
        if (s.qc[i] == c + 1 && onChain(nodeOf(w, i), n)) most = std::max(most, int(s.qn[i]));
    return most;
}
bool shareFits(const State& s, const World& w, int node, int own, int share, int c) {
    for (int n = node; n >= 0; n = parentOf(n))
        if (s.used[n] + own + std::max(0, share - chargeAt(s, w, c, n)) > s.L[n]) return false;
    return true;
}
void joinShare(State& s, const World& w, int i, int c, int share) {
    for (int n = nodeOf(w, i); n >= 0; n = parentOf(n))
        s.used[n] = uint8_t(s.used[n] + std::max(0, share - chargeAt(s, w, c, n)));
    s.qc[i] = uint8_t(c + 1), s.qn[i] = uint8_t(share);
}
// A new chunk's index (each owner holds one at most, so one is free).
int newQueueChunk(State& s, int size) {
    int c = 0;
    while (c < kN - 1 && s.qb[c]) ++c;
    EXPECT_EQ(s.qb[c], 0);
    s.qb[c] = uint8_t(size);
    return c;
}
void leaveShare(State& s, const World& w, int i, bool undone);
// Of the chunk that owner i's frame holds, the bytes past its charge: its loan, when it alone holds it.
int beyondOf(const State& s, int i) { return s.qc[i] ? s.qb[s.qc[i] - 1] - s.qn[i] : 0; }
int loneBeyond(const State& s, int i) { return s.qc[i] && holdersOf(s, s.qc[i] - 1) == 1 ? beyondOf(s, i) : 0; }
// With no recording binding the old generation a resize needs room for the difference, but reserves the
// entire new generation until publish (the old stays charged beside it).
int resizeNeed(const State& s, const Spec& sp) { return std::max(0, int(sp.sz[0]) - int(s.prod)); }
int makers(const State& s) {
    int n = 0;
    for (const Own& o : s.o) n += o.ph == InCall;
    return n;
}
bool gateHeld(const State& s) {
    for (const Own& o : s.o)
        if (o.ph == InCall && o.gated) return true;
    return false;
}
uint64_t pendSpec(const State& s) {
    uint64_t b = 0;
    for (int j = 0; j < s.nFree; ++j) b += frSpec(s.fr[j]) ? frSize(s.fr[j]) : 0;
    return b + (gMut != 70 ? s.ps : 0);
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
    if (!p.gated) s.refused = 0;
}
bool available(const State& s) {
    if (gForm == Form::Today) return true;
    if (gForm == Form::First) return s.phase == 0 || (s.phase == 1 && !gateHeld(s));
    np::Pressure p = pressureOf(s);
    if (gMut == 3) p.pendingSpec = 0;
    return np::gateAvailable(p);
}
// The frames' admission order (production's list of waiting growths is in it: serveGrowths serves them oldest first,
// and the circle rule refuses the youngest registered growth). At the start the owners' order; a readmission makes its
// frame the youngest. Kept only between frames that can grow (a local deficit): no other decision reads it. Bit p of
// State::ord, for the pair p of owners j < k, is set when j was admitted after k.
static_assert(kN == 3, "pairBit numbers three owners' pairs");
int pairBit(int j, int k) { return j + k - 1; }  // (0,1) 0, (0,2) 1, (1,2) 2
bool olderThan(const State& s, int j, int k) {
    return j < k ? !(s.ord >> pairBit(j, k) & 1) : (s.ord >> pairBit(k, j) & 1) != 0;
}
void readmitted(State& s, const World& w, int i) {
    if (w.o[i].kind != KPlc || !w.o[i].deficit) return;
    for (int j = 0; j < kN; ++j) {
        if (j == i || w.o[j].kind != KPlc || !w.o[j].deficit) continue;
        if (i < j) s.ord = uint8_t(s.ord | 1u << pairBit(i, j));
        else s.ord = uint8_t(s.ord & ~(1u << pairBit(j, i)));
    }
}
// Growth order: production's rule itself (np::behindGrowths, core.h), over the model's registered growths. The
// request is owner `self`'s registered growth, or (self < 0, or an owner with no growth registered) any other request
// on node `node`: an admission, a placement's credit, a new grow. Whether a registered growth holds it back; with
// `inherit`, called with the owner of every growth it is held behind (their refusing nodes are its stall obstacles).
template <class Inherit = np::NoInherit>
bool heldBehindGrowth(const State& s, const World& w, int self, int node, Inherit&& inherit = {}) {
    int g[kN];
    size_t n = 0, me = np::kNotAGrowth;
    for (int i = 0; i < kN; ++i)
        if (s.o[i].growth) {
            if (i == self) me = n;
            g[n++] = i;
        }
    const auto older = [&](size_t a, size_t b) { return olderThan(s, g[a], g[b]); };
    const auto meets = [&](size_t a, size_t b) {
        return sharesChain(w.o[g[a]].root, b == np::kNotAGrowth ? node : w.o[g[b]].root);
    };
    if constexpr (std::is_same_v<std::decay_t<Inherit>, np::NoInherit>)
        return np::behindGrowths(n, me, older, meets, np::NoInherit{});
    else
        return np::behindGrowths(n, me, older, meets, [&](size_t a) { inherit(g[a]); });
}
// Whether a registered growth waits on a chain meeting frame i's (production's grow: a new growth does not overtake
// it, and registers; 56: it overtakes).
bool growthOnChain(const State& s, const World& w, int i) {
    if (gMut == 56) return false;
    return heldBehindGrowth(s, w, -1, w.o[i].root);
}
// The frame holds a lent chunk whole on the device and in the pool. Only its charge counts against the
// reservation (FrameImpl::physical_). Giving the chunk back releases that much reservation space, not credit.
int frameChunk(const Spec& sp, const Own& o) { return o.gaveBack ? 0 : sp.frame + (o.noLoan ? 0 : sp.loan); }
int extraWithoutChunk(const Spec& sp) { return std::max(0, int(sp.extra) - sp.frame); }
int extraOf(const Spec& sp, const Own& o) { return o.gaveBack ? extraWithoutChunk(sp) : sp.extra; }
// Whether the owner's request could ever be held by its chain (the limits now).
bool everFits(const State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    if (sp.kind == KAdm) return chainLimitsHold(s, sp.root, sp.total() + sp.share);
    if (sp.kind == KCre) return sp.total() <= s.L[sp.root];
    const int extra = extraOf(sp, s.o[i]);
    return chainLimitsHold(s, sp.root, sp.reservation() + extra + (sp.deficit ? sp.sz[0] : 0) + sp.share) &&
           (s.o[i].gaveBack ? 0 : sp.frame) + sp.sz[0] + sp.share <= s.L[rootOfNode(sp.root)];
}
// Whether the device refuses the image of a creation's part k now.
bool imageRefused(const State& s, const World& w, int k) { return w.imageRefused && k == 1 && s.holder == 1; }
// A creation's makes: the memory of each part that has no place, then each part's image. The next from `k` on (-1: none).
int creMake(const Spec& sp, uint8_t placed, int k) {
    for (; k < 4; ++k)
        if (k < 2 ? sp.sz[k] && !(placed >> k & 1) : sp.tex && sp.sz[k - 2]) return k;
    return -1;
}
// What part k's memory has of the device.
int partBytes(const Spec& sp, const Own& o, int k) { return sp.sz[k] + (o.big >> k & 1 ? sp.cls : 0); }
// Whether the owner's request could be served with everything but the persistent holder gone: a never must not be
// answered to it.
bool idealFits(const State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    const int room = int(w.cap) - (s.holder == 1 ? int(w.holder) : 0) - (s.holder2 == 1 ? int(w.holder2) : 0) -
                     (s.fh == 1 ? int(w.fh) : 0);
    int dev = (sp.kind == KPlc ? (s.o[i].gaveBack ? 0 : sp.frame) + sp.sz[0] + sp.rec : sp.total()) + sp.share;
    if (s.ch == 1) {  // the chunk stands with its persistent product, the rest of it free
        dev += w.chunk;
        for (int k = 0, left = w.chunk - w.chunkHeld; k < 2 && sp.kind == KCre && sp.inp; ++k)
            if (sp.sz[k] <= left) left -= sp.sz[k], dev -= sp.sz[k];
    }
    return dev <= room && everFits(s, w, i) && !(imageRefused(s, w, 1) && sp.tex && sp.sz[1]);
}
// E6: a placement excludes its own reservation and its own whole chunk, never idle memory (including a
// returned loan) or another frame's credit even when it holds no chunk. 10 also counts out its own rollback.
bool nothingBack(const State& s, const World& w, int i, int ownFrees = 0, int rollback = 0) {
    const bool placement = w.o[i].kind == KPlc && gMut != 13;
    const bool lone = placement && s.qc[i] && holdersOf(s, s.qc[i] - 1) == 1;  // the queue's chunk, its own while no other holds it
    const int bytes = placement ? frameChunk(w.o[i], s.o[i]) + (lone ? s.qb[s.qc[i] - 1] : 0) : 0;
    const int credit = placement ? w.o[i].reservation() + s.o[i].charged + (lone ? s.qn[i] : 0) : 0;
    return s.phys == bytes + rollback && s.used[kF] + s.used[kR] + s.used[kD] == credit &&
           s.nFree == ownFrees && !makers(s);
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

// The probe's worlds (below) may hold more chunks than the state keeps: past the idle slots it skips the world, counted
// (gOverflow), where a hand-built world fails by name.
thread_local bool gProbe = false, gOverflow = false;
void pushIdle(State& s, uint8_t c) {
    if (gProbe && s.nIdle >= kMaxIdle) gOverflow = true;
    if (!gProbe) EXPECT_LT(s.nIdle, kMaxIdle);
    if (s.nIdle < kMaxIdle) s.idle[s.nIdle++] = c;
}
void removeIdle(State& s, int i) {
    for (int j = i; j + 1 < s.nIdle; ++j) s.idle[j] = s.idle[j + 1];
    s.idle[--s.nIdle] = 0;
}
void pushFree(State& s, uint8_t f) {
    if (gProbe && s.nFree >= kMaxFree) gOverflow = true;
    if (!gProbe) EXPECT_LT(s.nFree, kMaxFree);
    if (s.nFree >= kMaxFree) return;
    int i = s.nFree++;
    for (; i > 0 && s.fr[i - 1] > f; --i) s.fr[i] = s.fr[i - 1];
    s.fr[i] = f;
}
void removeFree(State& s, int i) {
    for (int j = i; j + 1 < s.nFree; ++j) s.fr[j] = s.fr[j + 1];
    s.fr[--s.nFree] = 0;
}
// A released free, merged with the released free of its kind (speculative, a pool chunk) if there is one: only their
// sums are read (the acknowledgement takes every release), so the merge leaves every answer as it was and bounds the
// list.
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

// Bytes of the shared chunk free again. With nothing left in it, it goes to its free whole.
void givePlaces(State& s, int n) {
    s.cg = uint8_t(s.cg + n);
    if (!s.cb || s.cg != s.cb || gMut == 71) return;
    retire(s, s.cb, false, false);
    s.cb = s.cg = 0;
}

// ---- Events.
bool sampleMarks(uint8_t o) {
    return o == ob(np::Obstacle::Bound) || o == ob(np::Obstacle::Budget) || o == ob(np::Obstacle::Surface) ||
           o == ob(np::Obstacle::Growth);
}
// A stall call (or AHolderEnds) keeps the frame's wait record live until its next call, even without a
// registered callback. Its samples still move: room returning can wake that record and allow the re-call.
bool hasTok(const Own& o) {
    return o.ph == Told || (o.ph == Waiting && o.t.st != SNone && (o.t.st != Called || o.t.stall));
}
// A marked change under root r: every token there that samples the root's marks.
void mark(State& s, const World& w, int r) {
    for (int i = 0; i < kN; ++i)
        if (hasTok(s.o[i]) && rootOf(w, i) == r && sampleMarks(s.o[i].t.ob)) s.o[i].t.marks = 1;
}
void markAll(State& s, const World& w) {
    for (int r = 0; r < 3; ++r) mark(s, w, r);
}
// ---- The gate form's lineage. The marks the gate's decision reads, stated once (kGateReads): a lineage's value
// carries each as it was at the request's last gated entry, and a retry presenting the value makes a fresh gated entry
// only once one of them has moved (gm). Admissions and creations carry the value in their refusal and present it on
// the retry (the layer keeps no record of them); a frame keeps it in its waiting record. A call presenting no value,
// or one whose scope or shape does not match it, is an arrival. 46, 47: one mark left out of the value.
// Its cohort's recovery is not in the set (ruled): a gated entry joins no cohort (np::enter), so the only lineage in a
// cohort is an exposed record-time refusal's, whose retry tests its fit before its lineage; the mark would change only
// when its never comes, never whether it is sound (48, kept in the table, retired with the field). A change that lets
// a gated entry join a cohort brings it back.
// A return acknowledged; a credit under its root; its cohort's recovery.
enum class GateMark : uint8_t { E2, E3, Cohort };
constexpr GateMark kGateReads[] = {GateMark::E2, GateMark::E3};
// The stall's obstacle table (needplan::stallGroups; oracleObstacles and oracleOutside check it). Requests
// are judged now, including those whose frame was told AHolderEnds and has not re-called:
//   Device  a Device refusal with no wake or recovery owed, or the fresh chunk's held lineage. The oracle
//           instead asks whether the driver could serve it now. Scope: every holder on the device; outside
//           besides those, any maker or pending free, and idle chunks while a Device record presses for them.
//   Node n  a placement's extra credit, or a grow (a registered growth, an answered local deficit), refused by node n
//           of its chain (every node has its own limit); a registered growth refused nowhere, held behind an older one
//           on a chain meeting its own, takes that one's refusing nodes. Scope: what is charged through n, its
//           subtree: the frames under it; outside besides those, the makers charged through it.
//   Pool    a fresh chunk past its root's pool's bound. Scope: the frames under that root; outside besides those, the
//           makers that place or admit there, the pool's retiring frees. Its idle chunks are not outside: a wait at
//           the bound means the pool's decision found them unable to cover the shortfall (it batches them if they
//           can), and nothing else returns them.
// The readback hold is outside every scope. A persistent range (a resident holder, a product) is never outside: it
// may never come back, and only a frame's end can make room beside it. A frame with no obstacle now is not stuck.

bool carried(GateMark m) {
    if ((gMut == 46 && m == GateMark::E2) || (gMut == 47 && m == GateMark::E3)) return false;
    for (GateMark r : kGateReads)
        if (r == m) return true;
    return false;
}
void gateMarkMoved(Own& o, GateMark m) {
    if (carried(m)) o.gm = o.gl;  // read only with a gated entry made (a canonical state otherwise)
}
// E2: a non-speculative return acknowledged.
void returned(State& s) {
    for (Own& o : s.o) {
        gateMarkMoved(o, GateMark::E2);
        if (hasTok(o)) o.t.ret = 1;
        if (o.ph == InCall) o.e2 = 1;
    }
    if (gForm == Form::First) s.phase = 0;
    s.entries = 0;
}
// A credit under root r (memory back to it; a raised limit): a marked change, and E3.
void creditRoot(State& s, const World& w, int r) {
    mark(s, w, r);
    for (int i = 0; i < kN; ++i) {
        Own& o = s.o[i];
        if (rootOf(w, i) != r) continue;
        gateMarkMoved(o, GateMark::E3);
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
// A frame lets its share go: what each node is charged for the chunk falls to the largest that is left. A credit where the
// root's falls (an undone commit's own is none), and a mark in any case. With its last holder the chunk is idle; one never
// made is nothing (its reservation is its caller's to release): the last of its admission's makes, so any that is undone.
void leaveShare(State& s, const World& w, int i, bool undone) {
    if (!s.qc[i]) return;
    const int c = s.qc[i] - 1, charge = s.qn[i];
    s.qc[i] = 0, s.qn[i] = 0;
    int back = 0;
    for (int n = nodeOf(w, i); n >= 0; n = parentOf(n)) {
        back = std::max(0, charge - chargeAt(s, w, c, n));
        s.used[n] = uint8_t(s.used[n] - back);
    }
    const bool last = holdersOf(s, c) == 0;
    if (last || gMut != 63) {
        if (back && (!undone || gMut == 62)) creditRoot(s, w, kF);
        else mark(s, w, kF);
    }
    if (!last) return;
    if (!undone || !(s.o[i].fresh & 4)) pushIdle(s, chunk(0, 0, s.qb[c]));
    if (s.qs == c + 1) s.qs = 0, s.ql = s.qb[c];
    s.qb[c] = 0;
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
    const uint8_t keepGrown = o.grown, keepCharged = o.charged, keepGrowth = o.growth, nl = o.noLoan, gb = o.gaveBack;
    const uint8_t gl = o.gl, gm = o.gm;
    o = Own{};
    o.grown = keepGrown, o.charged = keepCharged, o.growth = keepGrowth, o.noLoan = nl, o.gaveBack = gb;
    o.gl = gl, o.gm = gm;
    o.ph = Waiting;
    o.t.ob = ob(x), o.t.st = Answered;
}
// A placement's frame given up (an owner answered never, or leaving its refusal): its chunks go idle, its charge back.
void dropFrame(State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    Own& o = s.o[i];
    if (frameChunk(sp, o)) pushIdle(s, chunk(0, 0, frameChunk(sp, o)));
    mark(s, w, kF);
    chainCharge(s, sp.root, -(sp.reservation() + o.charged));
    o.charged = 0, o.grown = 0, o.growth = 0;
    creditRoot(s, w, kF);
    leaveShare(s, w, i, false);
}
// Its caller ends the frame (a stall's choice, a Wait it does not wait on, LoansEnd): a published placement's chunk
// goes idle with it; the owner is readmitted later under the contract.
void endFrame(State& s, const World& w, int j, bool byStall) {
    const Spec& sp = w.o[j];
    Own& o = s.o[j];
    if (o.ph == Holding && sp.sz[0]) pushIdle(s, chunk(sp.pk, 0, o.took[0] ? o.took[0] : sp.sz[0]));
    if (o.ph == Holding && o.recHeld) retire(s, sp.rec, false, false);
    dropFrame(s, w, j);
    const uint8_t nl = o.noLoan;
    o = Own{};
    o.ph = Ended, o.noLoan = nl, o.re = byStall;
}
// The owner answered never. Returns a violation when it was not sound.
std::string answerNever(State& s, const World& w, int i) {
    std::string bad;
    if (idealFits(s, w, i)) bad = who(i) + " answered never though it fits";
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
    // A placement's ticket also samples its frame's usable-local-change generation, whatever its obstacle (production's
    // wakesOf); a Frame ticket's is its obstacle's own.
    if (sp.kind == KPlc && t.frame && x != np::Obstacle::Frame) return true;
    np::Token k;
    k.obstacle = x, k.cohort = t.cohort ? 0 : np::kNoCohort;
    np::Now n;
    n.marks = t.marks, n.credits = t.cred, n.returnGen = t.ret, n.cohort = t.cohort == 2 ? 1 : 0, n.frameGen = t.frame;
    n.available = available(s);
    if (gMut == 11 && x == np::Obstacle::Gate) n.available = false;
    n.nothingBack = nothingBack(s, w, i);
    n.fits = everFits(s, w, i) || (gMut == 5 && sampleMarks(t.ob));
    return np::wakes(k, n);
}

// ---- Form S: waiting and the stall, under the device's lock. Credit, pool and device scopes can differ.
bool holdsFrame(const State& s, const World& w, int j) {
    const uint8_t ph = s.o[j].ph;
    return w.o[j].kind == KPlc && ph != Done && ph != Never && ph != Ended;
}
// Waiting (form S's one definition, gpu.h): from a refusal of one of the frame's own requests (Wait, or
// OwnEvent(AHolderEnds)) until the first of: its ticket resolves because room came back for it (a runnable wake,
// settled before any stall is judged: stallWaiter), its next call into the layer, its end. Neither the call at a
// stall's edge (34: it clears waiting) nor the AHolderEnds answer (35: it clears waiting) ends it. The gate is no room
// (a held gate is a maker in flight). 36: a frame woken for room it has not yet retried for counts as waiting.
bool roomWait(const Own& o) {
    if (o.ph == Told) return gMut != 35;
    if (o.ph == Unwinds) return gMut == 44;  // 44: still waiting on its refused growth until it ends
    if (o.growth) return true;  // waits on its grow's callback: a wake of its frame's ticket ends nothing (wokeFrame)
    if (o.ph != Waiting || o.t.ob == ob(np::Obstacle::Gate) || o.t.ob == ob(np::Obstacle::None)) return false;
    if (o.t.st == Registered || o.t.st == Answered) return true;  // from the refusal, before its late registration too
    if (o.t.st == Called && o.t.stall) return gMut != 34;
    return o.t.st == Called && gMut == 36;
}
// A growth waiter: its grow registered, or answered its frame-local deficit (its caller's grow answers it).
bool growthWaiter(const Own& o) {
    if (o.ph == Unwinds) return gMut == 44;
    return o.growth || (o.ph == Waiting && o.t.ob == ob(np::Obstacle::Frame));
}
bool wakesNow(const State& s, const World& w, int i);
// Waiting in the stall, the runnable wakes settled first: a registered token its hold's changes call is no waiter.
bool stallWaiter(const State& s, const World& w, int j) {
    const Own& o = s.o[j];
    // A refused recheck has installed its wait record, but is still a maker until its exit.
    if (o.ph == InCall && o.sub == 4) return o.t.st == Answered;
    return roomWait(o) &&
           (o.growth || !(o.ph == Waiting && (o.t.st == Registered || o.t.st == Answered) && wakesNow(s, w, j)));
}
// ---- The stall's closure (ruled): a greatest fixed point over the waiting frames, by exact obstacle (the obstacle
// table is beside kGateReads).
constexpr uint16_t kObDevice = 1, kObPool = 2;
constexpr uint16_t obNode(int n) { return uint16_t(4u << n); }
// Whether node `n` is on the chain of node `of`.
bool onChain(int of, int n) {
    for (; of >= 0; of = parentOf(of))
        if (of == n) return true;
    return false;
}
// Only the oracle sees the driver's capacity. Neither this table nor the subset search uses stallGroups.
uint16_t oracleObstacles(const State& s, const World& w, int j) {
    const Spec& sp = w.o[j];
    const Own& o = s.o[j];
    uint16_t x = 0;
    auto nodes = [&](int b) {
        for (int n = sp.root; n >= 0; n = parentOf(n))
            if (s.used[n] + b > s.L[n]) x |= obNode(n);
    };
    // The nodes refusing growth g now: the obstacles of a request held behind it (np::behindGrowths).
    auto refusingOf = [&](int g) {
        for (int n = w.o[g].root; n >= 0; n = parentOf(n))
            if (s.used[n] + w.o[g].sz[0] > s.L[n]) x |= obNode(n);
    };
    if (o.ph == Unwinds || o.growth || (o.ph == Waiting && o.t.ob == ob(np::Obstacle::Frame))) {
        nodes(sp.sz[0]);  // a grow
        // A registered growth is served only after every older growth on a chain meeting its own (none overtakes it):
        // their refusing nodes are its obstacles beside its own (57: none, so held behind them alone it is not stuck).
        if (o.growth) heldBehindGrowth(s, w, j, sp.root, refusingOf);
    } else if (sp.rec) {
        if (s.phys + sp.rec > w.cap) x |= kObDevice;
    } else {
        const int extra = extraOf(sp, o);
        if (extra) nodes(extra);
        // Its credit held behind a registered growth on its chain (growths first): that growth's refusing nodes, and
        // those of every growth it waits behind (59: none, so a placement held behind a growth alone is not stuck).
        if (extra) heldBehindGrowth(s, w, -1, sp.root, refusingOf);
        if (sp.sz[0] && findExact(s, sp.pk, sp.sz[0]) < 0) {
            if (s.held + sp.sz[0] > s.L[kF]) x |= kObPool;
            if (s.phys + sp.sz[0] > w.cap) x |= kObDevice;
        }
    }
    return x;
}
// The obstacles in whose scope frame k holds memory (a frame holds on the device, on its chain, in its root's pool).
uint16_t holdsIn(int node) {
    uint16_t x = kObDevice;
    for (int n = node; n >= 0; n = parentOf(n)) x |= obNode(n);
    if (rootOfNode(node) == kF) x |= kObPool;
    return x;
}
int ownerNode(const World& w, int i) { return w.o[i].kind == KCre ? w.o[i].root : nodeOf(w, i); }
// Whether the pressure step runs: a frame or call waits on a Device ticket (it retires every idle chunk then).
bool pressed(const State& s, const World& w) {
    for (int i = 0; i < kN; ++i) {
        const Own& o = s.o[i];
        if (o.t.ob != ob(np::Obstacle::Device)) continue;
        if (o.ph == Told || (o.ph == Waiting && (o.t.stall || !wakesNow(s, w, i)))) return true;
    }
    return false;
}
bool oracleOutside(const State& s, const World& w, uint16_t x) {
    if (s.rb) return true;
    if (s.fh == 1 && (holdsIn(w.fhNode) & x)) return true;
    if (x == kObDevice) return makers(s) || s.nFree || s.pp || s.ps || (s.nIdle && pressed(s, w));
    bool maker = false;
    for (int i = 0; i < kN; ++i) {
        if (s.o[i].ph != InCall) continue;
        if (x == kObPool) maker |= w.o[i].kind != KCre && rootOfNode(ownerNode(w, i)) == kF;
        else
            for (int n = 0; n < kNodes; ++n) maker |= (x & obNode(n)) && onChain(ownerNode(w, i), n);
    }
    return maker || (x == kObPool && s.retiring);
}
// The model supplies facts to the same obstacle table, closure and grouping as the device. Perturbations
// affect only the decision, never the independently enumerated subsets in checkStallAnswer.
struct ModelRules : np::StallRules {
    uint16_t seen = 0;
    bool* pair = nullptr;  // 53: the fast path insists on two waiters on the very same obstacle
    void adjust(int root, std::vector<np::StallObstacle<int>>& obs) {
        using K = np::StallKind;
        if (gMut == 49 && !obs.empty()) obs = {{K::Device}};
        if (gMut == 50) obs = {{K::Node, root}};
        if (gMut == 51)
            for (auto& o : obs)
                if (o.kind == K::Node) o.node = rootOfNode(o.node);
        if (pair) {
            uint16_t mask = 0;
            for (const auto& o : obs)
                mask |= o.kind == K::Device ? kObDevice : o.kind == K::Pool ? kObPool : obNode(o.node);
            *pair |= (seen & mask) != 0;
            seen |= mask;
        }
    }
};
struct ModelGroup {
    unsigned frames = 0;
    np::Scope scope;
};
std::vector<ModelGroup> stallGroups(const State& s, const World& w, bool* pair = nullptr) {
    np::StallWait<int> waits[kN];
    np::StallGrowth<int> growths[kN];
    size_t n = 0, ng = 0;
    np::StallBudget<int> budgets[kNodes] = {};
    for (int j = 0; j < kNodes; ++j) {
        auto& b = budgets[j];
        b.parent = parentOf(j) < 0 ? j : parentOf(j);
        b.used = s.used[j], b.limit = s.L[j], b.readback = s.rb;
    }
    budgets[kF].held = s.held;
    budgets[kF].retiring = (gMut != 25 && s.retiring) || (gMut == 55 && s.nIdle);
    np::StallDevice device{0, gMut != 24 && makers(s), gMut != 25 && (s.nFree || s.pp || s.ps), bool(s.rb),
                           gMut != 25 && s.nIdle, pressed(s, w)};
    auto holder = [&](int node) {
        ++device.frames;
        for (int j = node; j >= 0; j = parentOf(j)) ++budgets[j].frames;
    };
    if (s.fh == 1) holder(w.fhNode);
    for (int i = 0; i < kN; ++i) {
        const Spec& sp = w.o[i];
        const Own& o = s.o[i];
        const int node = nodeOf(w, i);
        if (gMut != 24 && o.ph == InCall) {
            for (int j = node; j >= 0; j = parentOf(j)) budgets[j].makers = true;
            if (sp.kind != KCre) budgets[rootOfNode(node)].poolMakers = true;
        }
        if (o.growth) growths[ng++] = {uint64_t(i), node, sp.sz[0]};
        if (!holdsFrame(s, w, i)) continue;
        holder(node);
        if (!stallWaiter(s, w, i)) continue;
        const bool deficit = o.ph == Unwinds || o.t.ob == ob(np::Obstacle::Frame);
        const bool exact = sp.sz[0] && findExact(s, sp.pk, sp.sz[0]) >= 0;
        // Like the layer, no access to the driver's capacity: an unwoken Device record, or a gated
        // refusal of this very request since which neither E2 nor E3 has moved.
        const bool held = sp.sz[0] && np::lineageHeld(s.phase == 1, o.gl, o.gm);
        const bool refused = np::deviceObstacle(np::Obstacle(o.t.ob), o.t.cohort && gMut != 61,
                                                wakesNow(s, w, i), held);
        waits[n++] = {uint64_t(i), node, uint64_t(deficit ? sp.sz[0] : extraOf(sp, o)), deficit,
                      sp.sz[0], exact, refused};
    }
    ModelRules rules;
    rules.inheritGrowth = gMut != 57, rules.inheritCredit = gMut != 59;
    rules.requirePartner = gMut != 26 && gMut != 52;
    rules.pair = pair;
    auto closed = np::stallGroups<int>(
        {waits, n}, {growths, ng}, [&](int j) { return budgets[j]; }, device,
        [&](uint64_t a, uint64_t b) { return olderThan(s, int(a), int(b)); }, rules);
    std::vector<ModelGroup> out;
    for (const auto& group : closed) {
        if (gMut != 52 || out.empty()) out.emplace_back();  // 52: the whole remainder one group
        ModelGroup& g = out.back();
        for (size_t j : group.frames) g.frames |= 1u << waits[j].id;
        g.scope.frames += group.scope.frames, g.scope.waiting += group.scope.waiting;
        g.scope.growths += group.scope.growths;
        if (gMut == 26 && g.scope.frames == 1) g.scope.frames = g.scope.waiting = 2, g.scope.growths *= 2;
    }
    return out;
}
bool inStall(const State& s, const World& w, int j) {
    for (const auto& g : stallGroups(s, w))
        if ((g.frames >> j & 1) && np::stalled(g.scope)) return true;
    return false;
}
// The stall answer's own check, written apart from the fixed point: AHolderEnds to `self` stands only if some set of
// at least two frames holding memory, self among them, every one waiting, is closed: each member has an obstacle whose
// scope holds no frame outside the set, nothing else outside, and another member (the subsets enumerated).
// `what`: the answer judged (AHolderEnds to a placement, or the circle rule's refusal of a registered growth): either is
// sound only inside a closed set of waiting frames, and a spurious one fails as a missed one does.
std::string checkStallAnswer(const State& s, const World& w, int self, const char* what = "answered AHolderEnds") {
    auto waiting = [&](int j) {  // the definition, written apart from roomWait and its mutations
        const Own& o = s.o[j];
        if (j == self || o.ph == Told || o.growth) return true;  // a registered growth waits on its grow's callback
        if (o.ph != Waiting || o.t.ob == ob(np::Obstacle::Gate) || o.t.ob == ob(np::Obstacle::None)) return false;
        if (o.t.st == Called) return o.t.stall != 0;
        return (o.t.st == Registered || o.t.st == Answered) && !wakesNow(s, w, j);
    };
    const std::string me = who(self) + " " + what;
    unsigned frames = 0;
    for (int j = 0; j < kN; ++j) frames |= holdsFrame(s, w, j) ? 1u << j : 0u;
    if (__builtin_popcount(frames) < 2) return me + " with one frame holding memory";
    for (unsigned g = frames; g; g = (g - 1) & frames) {
        if (!(g >> self & 1) || __builtin_popcount(g) < 2) continue;
        bool ok = true;
        for (int j = 0; j < kN && ok; ++j) {
            if (!(g >> j & 1)) continue;
            if (!waiting(j)) {
                ok = false;
                break;
            }
            const uint16_t obs = oracleObstacles(s, w, j);
            bool closed = false;
            for (uint16_t x = 1; x && !closed; x = uint16_t(x << 1)) {
                if (!(obs & x) || oracleOutside(s, w, x)) continue;
                bool inside = true, other = false;
                for (int k = 0; k < kN; ++k)
                    if ((frames >> k & 1) && (holdsIn(nodeOf(w, k)) & x)) inside &= (g >> k & 1) != 0, other |= k != j;
                closed = inside && other;
            }
            ok = closed;
        }
        if (ok) return {};
    }
    // Why not, for the report: the first reason over the whole device.
    for (int j = 0; j < kN; ++j)
        if ((frames >> j & 1) && !waiting(j)) return me + " while a frame holding memory does not wait";
    if (makers(s)) return me + " while a maker is in flight";
    if (s.nFree) return me + " while a free is pending";
    return me + " outside any closed set of waiting frames";
}
bool formS() { return gForm == Form::Fourth && gMut != 14 && gMut != 29; }

// ---- The decision pass (DeviceImpl::decide), after every hold.
void endFrame(State& s, const World& w, int j, bool byStall);
// Frames waiting now, by the definition (the counter's truth).
int waitingNow(const State& s, const World& w) {
    int n = 0;
    for (int j = 0; j < kN; ++j) n += holdsFrame(s, w, j) && roomWait(s.o[j]);
    return n;
}
void settleCount(State& s, int before, int after) { s.nw = int8_t(int(s.nw) + after - before); }
// The fast path's threshold: two waiting frames (41: three; 26, a stall of one frame, lets one through).
int fastPathBelow() { return gMut == 41 ? 3 : gMut == 26 ? 1 : 2; }
// The fast path, a necessary condition for a non-empty closure: at least two frames holding memory wait, on anything,
// by the counter the waiting definition keeps (`plus`: frames about to wait, not yet in it). A closure's group holds
// at least two waiting frames, but they may wait on different obstacles, so the count is of holders waiting on
// anything, not of the waiters on one obstacle (53: per obstacle, which misses the crossing circle).
bool fastPath(const State& s, const World& w, int plus) {
    if (gMut != 53) return int(s.nw) + plus >= fastPathBelow();
    bool pair = false;
    stallGroups(s, w, &pair);
    return pair;
}
// As in placementAnswer, startWaiting has already installed the new refusal's wait record.
// Count that frame once on the fast path; the closure still settles any wake due on its new record.
bool stalledWith(const State& s, const World& w, int self, bool counted) {
    return fastPath(s, w, counted ? 0 : 1) && inStall(s, w, self);
}
void judgeStall(State& s, const World& w);
void decidePass(State& s, const World& w, bool judge = true) {
    const int w0 = waitingNow(s, w);
    // Growths first, the oldest frame first (serveGrowths): a placement's growth served when its chain has room; the
    // frame's token is called by the grant. One its chain can no longer ever hold (a lowered limit) is refused, and
    // its owner told (Frame::grow's done(false)): it retries, and is answered never. One that does not fit holds back
    // every younger one on a chain meeting its own, which may not overtake it (56: it may).
    bool visited[kN] = {};
    for (int step = 0; step < kN; ++step) {
        int i = -1;
        for (int j = 0; j < kN; ++j)
            if (!visited[j] && s.o[j].growth && (i < 0 || olderThan(s, j, i))) i = j;
        if (i < 0) break;
        visited[i] = true;
        Own& o = s.o[i];
        if (!everFits(s, w, i)) {
            o.growth = 0;
            if (hasTok(o)) o.t.frame = 1;
            mark(s, w, kF);  // a growth that stops waiting
            continue;
        }
        // The older growths still registered are the ones that did not fit (served and refused ones have left).
        const bool behind = gMut != 56 && heldBehindGrowth(s, w, i, w.o[i].root);
        if (behind || !chainFits(s, w.o[i].root, w.o[i].sz[0])) continue;
        chainCharge(s, w.o[i].root, w.o[i].sz[0]);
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
                if (hasTok(o) && o.t.cohort == 1) o.t.cohort = 2, gateMarkMoved(o, GateMark::Cohort);
        }
    }
    if (gForm == Form::First && s.phase == 2 && !makers(s) && !pendSpec(s)) {
        s.phase = 1;  // the drain's end: every contended attempt called once
        for (Own& o : s.o)
            if (hasTok(o) && (o.t.ob == ob(np::Obstacle::Device) || o.t.ob == ob(np::Obstacle::Gate))) o.t.e5 = 1;
    }
    for (int i = 0; i < kN; ++i)
        if (s.o[i].ph == Waiting && s.o[i].t.st == Registered && wakesNow(s, w, i)) s.o[i].t.st = Called;
    // Form S, after the owed exits and the runnable wakes, after every pass (level-triggered): a stalled scope is
    // reported. The fast path skips the predicate while fewer than two frames wait (41: fewer than three), read
    // from the counter the waiting definition keeps.
    const int w1 = waitingNow(s, w);
    settleCount(s, w0, w1);
    if (judge && formS() && fastPath(s, w, 0)) judgeStall(s, w);
    settleCount(s, w1, waitingNow(s, w));
}
// Every waiting holder in a stalled scope on something other than a growth is called once (its retry is answered
// AHolderEnds while the scope stays stalled). Where every waiting holder waits on a growth, today's circle rule
// (checkGrowthCircles) refuses the youngest registered growth (done(false)): the one place the layer picks, since a
// growth waiter waits on its grow's callback and has no call AHolderEnds could answer. That frame stops waiting and owes
// its end, which its caller makes as a step of its own, a hold whose pass serves the others (Unwinds). With no growth
// registered yet the rule waits: the deficits' grows are the caller's answer, and each registration is a pass.
void refuseGrowth(State& s, const World& w, int j) {
    if (j < 0) return;
    for (int k = 0; k < kN; ++k)
        if (s.o[k].ph == Unwinds && holdsFrame(s, w, k)) s.viol = 2;  // a second refusal while the first holds memory
    // A refusal outside any closed set of waiting frames is spurious: "end this frame" where room could still come.
    if (!s.viol && !checkStallAnswer(s, w, j, "refused by the circle rule").empty()) s.viol = 3;
    Own& o = s.o[j];
    o.growth = 0, o.ph = Unwinds, o.t = Tok{};
    mark(s, w, kF);  // a growth that stops waiting
}
// Each stalled linked group is judged on its own: the circle rule inside the group, or its non-growth waiters called.
void judgeStall(State& s, const World& w) {
    if (gMut == 60) {  // the circle rule without the closure: the youngest of any two registered growths, stalled or not
        int y = -1, n = 0;
        for (int j = 0; j < kN; ++j)
            if (s.o[j].ph == Waiting && s.o[j].growth) ++n, y = y < 0 || olderThan(s, y, j) ? j : y;
        if (n >= 2) refuseGrowth(s, w, y);
        return;
    }
    for (const auto& [g, c] : stallGroups(s, w)) {
        if (!np::stalled(c)) continue;
        auto youngestGrowth = [&] {  // registered growths only, by admission as production walks them, in the group
            const size_t y = np::youngestGrowth(
                kN, [&](size_t j) { return (g >> j & 1) && s.o[j].ph == Waiting && s.o[j].growth; },
                [&](size_t a, size_t b) { return olderThan(s, int(a), int(b)); });
            return y == np::kNotAGrowth ? -1 : int(y);
        };
        if (np::growthCircle(c)) {
            refuseGrowth(s, w, youngestGrowth());
            continue;
        }
        for (int j = 0; j < kN; ++j)
            if ((g >> j & 1) && s.o[j].ph == Waiting && roomWait(s.o[j]) && !growthWaiter(s.o[j]))
                s.o[j].t.st = Called, s.o[j].t.stall = 1;
        if (gMut == 23 && c.growths && youngestGrowth() >= 0) {  // both answers: the growth refused too
            refuseGrowth(s, w, youngestGrowth());
            s.viol = 1;  // a growth refused by the circle rule while a holder in the group waits on other than a growth
        }
    }
}

// ---- The ask (admitOnce, a creation's reservation, a placement's takeChunk), under the lock.
enum Res : uint8_t { RCommit, RPub, RWait, RNever, RTold };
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
    // Every gated entry is the lineage's first, or follows a moved mark the gate reads (the per-entry invariant).
    if (e.gated) {
        if (o.gl && !o.gm && a.bad.empty())
            a.bad = "two fresh gate entries in one unchanged interval (no arrival, no moved mark the gate reads)";
        o.gl = 1, o.gm = 0;
    }
    // A record-time refusal gates the device until it is Normal again: no fresh make enters Normal in between.
    if (!e.gated && s.refused && a.bad.empty()) a.bad = "a fresh make entered Normal after a record-time refusal";
}
// The gate form: a contender whose lineage made a gated entry, with no mark the gate reads moved since, does not enter
// the gate again: it is answered the standing refusal without entering (37: it enters; 38: it is held back even when a
// mark moved).
bool suppressed(const State& s, const Own& o) {
    if (gForm != Form::Fourth || gMut == 37) return false;
    return np::lineageHeld(pressureOf(s).gated, o.gl, o.gm && gMut != 38);
}
// The standing refusal's finality: nothing but what it holds for itself can come back (E6), and nothing it waits on
// moved since its refused gated entry: never.
bool standingNever(const State& s, const World& w, int i) {
    return np::deviceNever(np::Entry{true, np::kNoCohort}, false, !nothingBack(s, w, i, gMut == 43 ? s.nFree : 0));
}
void leaveCall(State& s, const World& w, int i, np::Exit x, int spec);
Asked ask(State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    Own& o = s.o[i];
    Asked a;
    const bool counted = holdsFrame(s, w, i) && roomWait(o);  // in the waiting counter already (a waiting frame's retry)
    const bool recheck = o.ph == InCall && o.sub == 4;
    if (!recheck) {
        const uint8_t g = o.grown, c = o.charged, gw = o.growth, nl = o.noLoan, gb = o.gaveBack, gl = o.gl, gm = o.gm;
        o = Own{};
        o.grown = g, o.charged = c, o.growth = gw, o.noLoan = nl, o.gaveBack = gb, o.gl = gl, o.gm = gm;
    }
    // On the make's retry the credit and loan decisions below run again, before taking the claimed chunk.
    // If it leaves unclaimed the exit retires it as speculative (40: left idle and the gate opens on it).
    // The device served that entry: it carries no lineage (58: kept).
    auto unclaim = [&](np::Obstacle ticket = np::Obstacle::None) {
        if (!recheck) return;
        if (gMut == 40) pushIdle(s, chunk(sp.pk, 1, sp.sz[0]));
        else retire(s, sp.sz[0], true, true);
        leaveCall(s, w, i, np::Exit::Undone, gMut == 40 ? 0 : sp.sz[0]);
        if (gMut != 58) o.gl = 0;
        // allocBlock sampled the ticket before exitCall released the claim. Its own rollback marks
        // that ticket too: registration calls it even before the speculative free is acknowledged.
        if (ticket != np::Obstacle::None) answerWait(o, ticket);
        mark(s, w, kF);
    };
    auto wait = [&](np::Obstacle x) {
        if (recheck) unclaim(x);
        else answerWait(o, x);
        a.r = RWait;
        return a;
    };
    auto never = [&] {
        unclaim();
        a.bad = answerNever(s, w, i);
        a.r = RNever;
        return a;
    };
    const np::Obstacle frameOr = gForm == Form::First ? np::Obstacle::Frame : np::Obstacle::Budget;
    const np::Obstacle frameOrBound = gForm == Form::First ? np::Obstacle::Frame : np::Obstacle::Bound;
    if (sp.kind == KCre) {
        const int r = sp.root;
        if (sp.total() > s.L[r] && gForm != Form::Today) return never();  // before even a busy resize
        // A resize while another resize of the product is in flight: Wait on the root's marks, which the in-flight
        // resize's exit moves on every exit.
        if (sp.rsz && s.prodBusy && s.prodBusy != i + 1) return wait(np::Obstacle::Budget);
        const int need = sp.rsz ? resizeNeed(s, sp) : sp.total();
        if (need && s.used[r] + need > s.L[r]) return wait(np::Obstacle::Budget);
        uint8_t placed = 0, took = 0;
        for (int k = 0; k < 2 && sp.inp; ++k)
            if (sp.sz[k] && took + sp.sz[k] <= s.cg) placed = uint8_t(placed | 1 << k), took = uint8_t(took + sp.sz[k]);
        const int first = creMake(sp, placed, 0);
        if (first < 0) {  // it makes nothing: no maker
            s.cg = uint8_t(s.cg - took), s.used[r] = uint8_t(s.used[r] + sp.total());
            o.placed = placed, o.ph = Holding;
            a.r = RPub;
            return a;
        }
        if (!mayEnter(s)) return wait(np::Obstacle::Gate);
        if (suppressed(s, o)) return standingNever(s, w, i) ? never() : wait(np::Obstacle::Device);
        s.used[r] = uint8_t(s.used[r] + sp.total());
        if (sp.rsz) s.prodBusy = uint8_t(i + 1);
        s.cg = uint8_t(s.cg - took), o.placed = placed, o.big = 0, o.ex = 0;
        o.ph = InCall, o.mk = uint8_t(first);
        enterCall(s, o, a);
        a.r = RCommit;
        return a;
    }
    if (sp.kind == KAdm) {
        const int stands = s.qs ? s.qb[s.qs - 1] : 0;
        // Without loans a share joins its own size alone; beside a larger one that stands it has a chunk of its own.
        const int share = sp.share;
        const bool apart = share && sp.nol && stands > share;
        const uint64_t parts[4] = {sp.sz[0], sp.sz[1], 0, 0};
        const int total = int(parts[0] + parts[1]);
        if (!chainLimitsHold(s, sp.root, total + share)) return never();
        if (heldBehindGrowth(s, w, -1, sp.root)) return wait(np::Obstacle::Growth);
        int c = share && stands >= share && !apart ? s.qs - 1 : -1;
        if (!shareFits(s, w, sp.root, total, share, c)) return wait(np::Obstacle::Budget);
        const bool needsOne = share && c < 0;
        if (needsOne && !apart && s.qm) return wait(np::Obstacle::Bound);  // one is made at a time; its end marks the root
        // Of the idle: the last that stood, unless it is more than twice the share or leaves the rest no room, else one of
        // the share's own size; out of the decision's sight, and back where it was unless the call commits.
        int tookAt = -1;
        uint8_t tookChunk = 0;
        auto take = [&](int size) {
            tookAt = findExact(s, 0, size);
            if (tookAt >= 0) tookChunk = s.idle[tookAt], removeIdle(s, tookAt);
        };
        auto putBack = [&] {
            if (tookAt < 0) return;
            pushIdle(s, tookChunk);
            for (int j = s.nIdle - 1; j > tookAt; --j) std::swap(s.idle[j], s.idle[j - 1]);
            tookAt = -1;
        };
        if (needsOne) {
            if (s.ql > share && s.ql <= (sp.nol ? share : 2 * share)) {
                take(s.ql);
                const std::vector<np::Idle> rest = idleList(s);
                if (np::decide(parts, np::IdleView{rest}, s.held, s.retiring, s.L[kF], !sp.nol).outcome != np::Outcome::Commit) putBack();
            }
            if (tookAt < 0) take(share);
        }
        const int more = needsOne && tookAt < 0 ? share : 0;
        const std::vector<np::Idle> il = idleList(s);
        const np::Plan pl = np::decide(parts, np::IdleView{il}, s.held, s.retiring, s.L[kF], !sp.nol, uint64_t(more));
        if (pl.outcome == np::Outcome::Batch) {
            for (size_t v : np::victims(pl, il)) retire(s, sizeOf(s.idle[v]), specOf(s.idle[v]), true), s.idle[v] = 0xff;
            for (int j = s.nIdle; j-- > 0;)
                if (s.idle[j] == 0xff) removeIdle(s, j), tookAt -= j < tookAt;
            putBack();
            return wait(np::Obstacle::Bound);
        }
        if (pl.outcome == np::Outcome::Wait) return putBack(), wait(np::Obstacle::Bound);
        uint8_t fresh = more ? 4 : 0, freshBytes = uint8_t(more);
        for (int k = 0; k < 2; ++k)
            if (parts[k] && pl.step[k] == np::Step::Fresh) fresh |= uint8_t(1 << k), freshBytes = uint8_t(freshBytes + parts[k]);
        if (fresh && !mayEnter(s)) return putBack(), wait(np::Obstacle::Gate);
        if (fresh && suppressed(s, o)) return putBack(), standingNever(s, w, i) ? never() : wait(np::Obstacle::Device);
        for (int k = 0; k < 2; ++k) {
            if (!parts[k] || pl.step[k] == np::Step::Fresh) continue;
            const int at = pl.step[k] == np::Step::Exact ? findExact(s, k, int(parts[k])) : findLoan(s, k, int(parts[k]));
            EXPECT_GE(at, 0) << "a chunk the decision chose is not idle";
            if (at < 0) continue;
            o.took[k] = uint8_t(sizeOf(s.idle[at]));
            removeIdle(s, at);
        }
        s.held = uint8_t(s.held + freshBytes);
        chainCharge(s, sp.root, total);
        if (share) {
            if (c < 0) {
                c = newQueueChunk(s, more ? share : sizeOf(tookChunk));
                if (apart) {}
                else if (more) s.qm = uint8_t(i + 1);
                else s.qs = uint8_t(c + 1);
            }
            joinShare(s, w, i, c, share);
        }
        o.fresh = fresh;
        if (!fresh) {
            o.ph = Holding;
            a.r = RPub;
            return a;
        }
        o.ph = InCall, o.mk = (fresh & 1) ? 0 : (fresh & 2) ? 1 : 2;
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
    // A wait, or the stall's answer (form S): AHolderEnds while the scope is stalled, with this frame counted waiting.
    auto stallOr = [&](np::Obstacle x, bool cohort = false) {
        // placementAnswer judges before the exit, with the maker still counted. Keep its entry
        // intact for leaveCall; the exit converts this in-call record to the caller's waiting state.
        if (recheck) o.t.ob = ob(x), o.t.st = Answered;
        else wait(x);
        if (cohort) o.t.cohort = 1;
        const bool told = formS() && stalledWith(s, w, i, counted);
        if (told) a.bad = checkStallAnswer(s, w, i);
        if (recheck) wait(x);
        if (told) {
            o.ph = Told;
            a.r = RTold;
        }
        return a;
    };
    // The frame's own loan as the obstacle: the request fits with the loan not the frame's. Given back under this lock
    // while no block sits in it; else LoansEnd (its caller ends the frame and readmits it without loans).
    auto ownLoan = [&]() -> int {
        if (gForm != Form::Fourth || gMut == 28 || gMut == 29 || !sp.loan || o.noLoan || o.gaveBack) return 0;
        const int ex = extraWithoutChunk(sp);
        if ((ex && !chainFits(s, sp.root, ex)) || s.held - frameChunk(sp, o) + sp.sz[0] > s.L[kF]) return 0;
        return sp.blocked ? 2 : 1;
    };
    // What the queue's chunk is beyond its lone holder's share is as a loan with blocks in it (gpu.h): without it, and
    // without the frame's own loan, the request fits.
    auto queueLoan = [&]() -> int {
        const int beyond = loneBeyond(s, i), ex = extraOf(sp, o);
        if (gForm != Form::Fourth || gMut == 28 || gMut == 29 || gMut == 65 || !beyond) return 0;
        const int loan = o.gaveBack || o.noLoan ? 0 : sp.loan;
        return (ex && !chainFits(s, sp.root, ex)) || s.held - beyond - loan + sp.sz[0] > s.L[kF] ? 0 : 2;
    };
    auto loans = [&](np::Obstacle x) -> Asked {
        const int own = ownLoan(), l = own ? own : queueLoan();
        if (l == 1) {
            pushIdle(s, chunk(0, 0, frameChunk(sp, o)));
            o.gaveBack = 1;
            mark(s, w, kF);
            return ask(s, w, i);
        }
        if (l == 2 && gMut == 22) return never();
        if (l == 2 && gMut != 21) {
            unclaim();
            if (o.noLoan == 2) a.bad = who(i) + " told LoansEnd though it was admitted without loans";
            dropFrame(s, w, i);
            o = Own{};
            o.ph = Ended, o.noLoan = 2;
            a.r = RTold;
            return a;
        }
        return stallOr(x);
    };
    // The standing refusal's never, for a placement (ruled): never is judged only over a redo without loans. A frame
    // still holding its loan gives it back while no block sits in it, and the decision is made again; else LoansEnd
    // (28, 29: never with the loan held).
    auto standingNeverAnswer = [&]() -> Asked {
        const bool own = sp.loan && !o.noLoan && !o.gaveBack;
        if (gMut == 28 || gMut == 29 || (!own && (!beyondOf(s, i) || gMut == 65))) return never();
        if (own && !sp.blocked) {
            pushIdle(s, chunk(0, 0, frameChunk(sp, o)));
            o.gaveBack = 1;
            mark(s, w, kF);
            return ask(s, w, i);
        }
        if (o.noLoan == 2) a.bad = who(i) + " told LoansEnd though it was admitted without loans";
        dropFrame(s, w, i);
        o = Own{};
        o.ph = Ended, o.noLoan = 2;
        a.r = RTold;
        return a;
    };
    // Record-time device memory, no fresh make: a refusal with no maker exits gates the device all the same (31: it
    // does not); a Device token with a cohort only when exposed, E6 excluding what the frame holds for itself.
    if (sp.rec) {
        if (s.phys + sp.rec <= w.cap) {
            s.phys = uint8_t(s.phys + sp.rec);
            o.recHeld = 1, o.ph = Holding;
            a.r = RPub;
            return a;
        }
        if (gForm == Form::Fourth) {
            // Exposed (another maker or its speculative prefix holds room): one cleanup opportunity, its token in the
            // recovery that completes when they drain (39: none). Isolated: judged against E6.
            const bool exposed = np::exposedRefusal(pressureOf(s)) && gMut != 39;
            const bool wasGated = pressureOf(s).gated;  // finality reads the gate as it was before this refusal
            if (gMut != 31) {
                np::Pressure p = pressureOf(s);
                np::refusedWithoutMaker(p, exposed);
                setPressure(s, p);
            }
            s.refused = 1;
            // Finality only on a retry with nothing moved since its refusal (the standing refusal's), never on the
            // first refusal.
            if (np::lineageHeld(wasGated, o.gl, o.gm) && standingNever(s, w, i)) return standingNeverAnswer();
            o.gl = 1, o.gm = 0;
            return stallOr(np::Obstacle::Device, exposed);
        }
        return stallOr(np::Obstacle::Device);
    }
    const int extra = extraOf(sp, o);
    // Growths first (production's allocBlock and readback): a growth registered on its chain holds its credit back,
    // whether or not the credit fits, and no loan is given back for it.
    const bool behindGrowth = extra && heldBehindGrowth(s, w, -1, sp.root);
    if (extra && (behindGrowth || !chainFits(s, sp.root, extra))) {
        // A readback top-up is not waitable (its bytes are readable only inside the hook): ReadsInHook, served there
        // without the hold.
        if (!sp.sz[0] && gForm == Form::Fourth && gMut != 27) {
            // In a scope stalled with its frame counted waiting, AHolderEnds (production's holdReadback answers
            // through placementAnswer); else ReadsInHook.
            if (stallOr(behindGrowth ? np::Obstacle::Growth : np::Obstacle::Budget).r == RTold) return a;
            o.t = Tok{};  // ReadsInHook: nothing waits
            o.ph = Holding;
            a.r = RPub;
            return a;
        }
        if (gMut == 6) return wait(np::Obstacle::Frame);
        if (gForm != Form::Fourth) return wait(frameOr);
        if (behindGrowth) return stallOr(np::Obstacle::Growth);
        return loans(np::Obstacle::Budget);
    }
    if (recheck || !sp.sz[0]) {  // take our claim (or, for a top-up, the credit alone)
        if (recheck) {
            leaveCall(s, w, i, np::Exit::Published, 0);
            const uint8_t g = o.grown, c = o.charged, nl = o.noLoan, gb = o.gaveBack;
            o = Own{};
            o.grown = g, o.charged = c, o.noLoan = nl, o.gaveBack = gb;
        }
        chainCharge(s, sp.root, extra), o.charged = uint8_t(o.charged + extra);
        o.ph = Holding;
        a.r = RPub;
        return a;
    }
    uint64_t parts[4] = {};
    parts[sp.pk] = sp.sz[0];
    const std::vector<np::Idle> il = idleList(s);
    // A frame its caller readmitted without loans is lent no chunk here either (gpu.h, Reservation::noLoan: the rule
    // holds for the frame's life): its decision is the batch, or the wait.
    const np::Plan pl = np::decide(parts, np::IdleView{il}, s.held, s.retiring, s.L[kF], o.noLoan != 2);
    if (pl.outcome == np::Outcome::Batch) {
        for (size_t v : np::victims(pl, il)) retire(s, sizeOf(s.idle[v]), specOf(s.idle[v]), true), s.idle[v] = 0xff;
        for (int j = s.nIdle; j-- > 0;)
            if (s.idle[j] == 0xff) removeIdle(s, j);
        return wait(frameOrBound);
    }
    if (pl.outcome == np::Outcome::Wait) return gForm == Form::Fourth ? loans(np::Obstacle::Bound) : wait(frameOrBound);
    if (pl.step[sp.pk] != np::Step::Fresh) {
        const int at = pl.step[sp.pk] == np::Step::Exact ? findExact(s, sp.pk, sp.sz[0]) : findLoan(s, sp.pk, sp.sz[0]);
        EXPECT_GE(at, 0) << "a chunk the decision chose is not idle";
        if (at >= 0) o.took[0] = uint8_t(sizeOf(s.idle[at])), removeIdle(s, at);
        chainCharge(s, sp.root, extra), o.charged = uint8_t(o.charged + extra);
        o.ph = Holding;
        a.r = RPub;
        return a;
    }
    if (!mayEnter(s)) return wait(np::Obstacle::Gate);
    if (suppressed(s, o)) return standingNever(s, w, i) ? standingNeverAnswer() : stallOr(np::Obstacle::Device);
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
int makeSize(const World& w, int i, int mk) {
    const Spec& sp = w.o[i];
    return sp.kind == KPlc ? sp.sz[0] : sp.kind == KAdm ? (mk == 2 ? sp.share : sp.sz[mk]) : mk < 2 ? sp.sz[mk] : 0;
}
int nextMake(const Spec& sp, const Own& o) {
    if (sp.kind == KAdm) {  // its parts, then the queue's chunk
        for (int k = o.mk + 1; k < 3; ++k)
            if (o.fresh >> k & 1) return k;
        return -1;
    }
    if (sp.kind == KCre) return creMake(sp, o.placed, o.mk + 1);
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
            const int size = sp.sz[k];
            if (!size) continue;
            if (o.took[k]) {
                pushIdle(s, chunk(k, 0, o.took[k]));
                continue;
            }
            if (o.made & (1 << k)) retire(s, size, true, true), own += size, ++n;
            else s.held = uint8_t(s.held - size);  // its unmade reservation
        }
        if (o.fresh & 4) s.held = uint8_t(s.held - sp.share);  // the last make, so never made
        mark(s, w, kF);  // taken chunks idle again, a released reservation
        chainCharge(s, sp.root, -sp.total());
        leaveShare(s, w, i, true);
        if (s.qm == i + 1) s.qm = 0;
    } else if (sp.kind == KCre) {
        for (int k = 0; k < 2; ++k) {
            const int b = partBytes(sp, o, k);
            if (o.placed >> k & 1) (o.made >> (k + 2) & 1 ? s.ps : s.cg) += sp.sz[k];
            else if (o.made & (1 << k)) retire(s, b, true, false), own += b, ++n;
        }
        givePlaces(s, 0);
        if (sp.rsz) s.prodBusy = 0;
        if (sp.rsz && gMut == 32) s.used[sp.root] = uint8_t(s.used[sp.root] - sp.total());  // mark omitted
        else uncharge(s, w, sp.root, sp.total());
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
    // Never has one judgement, the standing refusal's finality at the gate after the call's own rollback is
    // acknowledged (ruled); the refusal itself answers Wait (10: the old judgement here, its own rollback left out, and
    // a placement's target frame, which holds its own memory for the waiting caller, as G2 has it).
    if (gMut == 10) {
        const np::Entry e{bool(was.gated), was.cohort ? 0 : np::kNoCohort};
        if (np::deviceNever(e, was.e2 || was.e3, !nothingBack(s, w, i, ownFrees, own))) return answerNever(s, w, i);
    }
    // The refusal answers a wait whatever loan the frame holds: the loan rule is the standing refusal's (ask).
    answerWait(o, np::Obstacle::Device);
    o.t.ret = gMut == 9 ? 0 : was.e2, o.t.cred = gMut == 9 ? 0 : was.e3, o.t.cohort = was.cohort ? 1 : 0;
    if (sp.kind == KPlc && formS() && stalledWith(s, w, i, false)) {
        const std::string bad = checkStallAnswer(s, w, i);
        o.ph = Told;
        return bad;
    }
    return {};
}

// ---- Transitions.
enum class T : uint8_t {
    Arrive, Retry, Register, Abandon, Cancel, Drive, Count, Sample, Lock, Recheck, Release, HolderRelease, Reclaim,
    Ack, Pressure, Cut, Restore, Grow, EndOwn, EndSelf, EndOther, Redo, RedoBatch, Rearrive, Drop, Unwind, Clear
};
const char* tName(T t) {
    static const char* n[] = {"arrive", "retry", "register", "abandon", "limit-cancels", "driver", "count", "sample",
                              "lock", "recheck", "release", "holder-releases", "reclaim", "ack", "pressure", "cut",
                              "restore", "grow", "ends-own", "ends-self", "ends-other", "readmits",
                              "readmit-retires", "rearrive", "hold-drops", "unwinds", "place-clears"};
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
    return t == T::Arrive || t == T::Release || t == T::HolderRelease || t == T::Cut || t == T::Restore || t == T::Grow ||
           t == T::Drop;
}
std::string gateCount(State& s, const World& w, const Asked& a) {
    if (!a.entered || gForm != Form::Fourth) return {};  // the bound is the fourth form's
    s.entries = uint8_t(s.entries + 1);
    if (s.entries > w.contenders())
        return std::to_string(s.entries) + " gate entries in one stable interval, with " +
               std::to_string(w.contenders()) + " contenders";
    return {};
}

std::string dump(const State& s);
std::vector<Next> successors(const State& s0, const World& w) {
    std::vector<Next> out;
    // The stall is judged after every hold; each trigger edge's mutation leaves it unjudged there.
    auto judged = [](T t) {
        switch (gMut) {
            case 15: return !(t == T::Register || t == T::Grow);  // a holder starts waiting
            case 16: return !(t == T::Lock || t == T::Recheck || t == T::Cancel);  // a maker in flight ends
            case 17: return !(t == T::Ack || t == T::Reclaim);  // a pending free completes
            case 18:  // a non-waiting holder released or ended
                return !(t == T::Release || t == T::HolderRelease || t == T::EndOwn || t == T::EndSelf ||
                         t == T::EndOther || t == T::Abandon || t == T::Drop || t == T::Unwind);
            case 19: return !(t == T::Cut || t == T::Restore);  // a limit changes
            default: return true;
        }
    };
    auto emit = [&](State s, T t, int who, bool pub, std::string bad = {}) {
        if (pub || t == T::Release || t == T::HolderRelease || t == T::Cut || t == T::Restore || t == T::Grow)
            s.entries = 0;
        // The waiting counter follows the transition's own changes (42: a retry that ends waiting and restarts it in
        // the same step is left uncounted, the counter stale).
        settleCount(s, waitingNow(s0, w), waitingNow(s, w));
        if (gMut == 42 && t == T::Retry && who >= 0 && holdsFrame(s0, w, who) && roomWait(s0.o[who]) &&
            holdsFrame(s, w, who) && roomWait(s.o[who]))
            --s.nw;
        decidePass(s, w, judged(t));
        if (gMut != 42 && s.nw != waitingNow(s, w) && bad.empty())
            bad = "the model's waiting counter drifted from the definition";
        // PALLADION_ROOM_MODEL_PROBE=1: under an edge's mutation, the first stalls its edge leaves unjudged, and what
        // follows each (a diagnostic for building an edge's world).
        if (!judged(t) && formS() && std::getenv("PALLADION_ROOM_MODEL_PROBE") && !stallGroups(s, w).empty()) {
            static std::atomic<int> shown{0};
            if (shown.fetch_add(1) < 4) {
                std::string nx;
                for (const Next& n : successors(s, w))
                    nx += std::string(" ") + tName(n.t) + (n.who >= 0 ? std::string("(") + char('A' + n.who) + ")" : std::string());
                std::printf("[room-model] probe: unjudged stall after %s; then:%s; at it:%s\n", tName(t), nx.c_str(),
                            dump(s).c_str());
            }
        }
        if (s.viol && bad.empty())
            bad = s.viol == 3 ? "a growth refused by the circle rule outside any closed set of waiting frames"
                  : s.viol == 2 ? "a second growth refused by the circle rule while a frame it refused still holds memory"
                              : "a growth refused by the circle rule while a holder in its stalled scope waits on other "
                                "than a growth";
        s.viol = 0;
        // The readmission contract: a frame its caller ended is readmitted only after a surviving waiter has retried
        // (or when no waiter survives).
        for (int j = 0; j < kN; ++j) {
            Own& e = s.o[j];
            if (e.ph != Ended || e.mayRedo) continue;
            bool survivor = false;
            for (int k = 0; k < kN; ++k) survivor |= k != j && holdsFrame(s, w, k);
            if (!survivor || gMut == 20 || (who >= 0 && who != j && (pub || (gMut == 30 && t == T::Retry))))
                e.mayRedo = 1;
        }
        out.push_back({s, t, who, frozenKind(t) || pub, std::move(bad)});
    };
    for (int i = 0; i < kN; ++i) {
        const Spec& sp = w.o[i];
        if (sp.kind == KNone) continue;
        const Own& o = s0.o[i];
        auto doAsk = [&](State s, T t) {
            if (t == T::Arrive || t == T::Rearrive) s.entries = 0;
            Asked a = ask(s, w, i);
            std::string bad = a.bad;
            if (bad.empty()) bad = gateCount(s, w, a);
            emit(s, t, i, a.r == RPub, bad);
        };
        switch (o.ph) {
            case Fresh: {
                State y = s0;
                // 45: another request's lineage value (a different shape or scope) accepted at the arrival.
                if (gMut == 45 && sp.borrow) y.o[i].gl = s0.o[sp.borrow - 1].gl, y.o[i].gm = s0.o[sp.borrow - 1].gm;
                doAsk(y, o.re ? T::Rearrive : T::Arrive);
                break;
            }
            case Waiting:
                if (sp.spin) {  // its every call an arrival, a few of them, whenever it likes; or it gives up
                    if (s0.spun < w.spins) {
                        State y = s0;
                        ++y.spun, y.o[i].gl = 0, y.o[i].gm = 0;
                        doAsk(y, T::Arrive);
                    }
                    State x = s0;
                    if (sp.kind == KPlc) dropFrame(x, w, i);
                    x.o[i] = Own{};
                    x.o[i].ph = Done;
                    emit(x, T::Abandon, i, false);
                    break;
                }
                if (o.t.st == Answered) {
                    State s = s0;
                    s.o[i].t.st = wakesNow(s, w, i) ? Called : Registered;
                    emit(s, T::Register, i, false,
                         sp.kind == KPlc && !sp.sz[0] && !sp.rec && gForm == Form::Fourth
                             ? who(i) + "'s readback top-up waits: its bytes are readable only inside the hook"
                             : std::string());
                    // The caller may end its frame instead of waiting (the loop's non-winner goes cold).
                    if (sp.kind == KPlc && gForm == Form::Fourth && w.endOwn) {
                        State x = s0;
                        endFrame(x, w, i, false);
                        emit(x, T::EndOwn, i, false);
                    }
                    if (w.abandon) {
                        State x = s0;
                        if (sp.kind == KPlc) dropFrame(x, w, i);
                        x.o[i] = Own{};
                        x.o[i].ph = Done;
                        emit(x, T::Abandon, i, false);
                    }
                }
                if (o.t.st == Called) doAsk(s0, T::Retry);
                // A caller may retry before its ticket is called, registered or not (gpu.h: it gets the same
                // answers); bounded by the world, so no run of them is a cycle.
                if (gForm == Form::Fourth && s0.early < w.early && (o.t.st == Answered || o.t.st == Registered)) {
                    State s = s0;
                    ++s.early;
                    doAsk(s, T::Retry);
                }
                if (sp.kind == KPlc && o.t.ob == ob(np::Obstacle::Frame) && sp.deficit && !o.grown && !o.growth &&
                    o.t.st != SNone) {
                    State s = s0;
                    Own& x = s.o[i];
                    if (!everFits(s, w, i)) {
                        x.t.frame = 1;  // refused at once (Grow::Refused): its owner retries, and is answered never
                    } else if (!growthOnChain(s, w, i) && chainFits(s, sp.root, sp.sz[0])) {
                        chainCharge(s, sp.root, sp.sz[0]);
                        x.charged = uint8_t(x.charged + sp.sz[0]), x.grown = 1, x.t.frame = 1;
                    } else {
                        x.growth = 1;
                    }
                    emit(s, T::Grow, i, false);
                }
                break;
            case InCall: {
                if (o.sub == 4) {
                    doAsk(s0, T::Recheck);
                    break;
                }
                const int size = makeSize(w, i, o.mk);
                if (o.sub == 0) {
                    // A limit cut since the commit: no new chunk until the pool is within it; the call is undone.
                    if (sp.kind != KCre && s0.held > s0.L[kF]) {
                        State s = s0;
                        const Own was = s.o[i];
                        const auto [own, n] = rollBack(s, w, i);
                        (void)n;
                        leaveCall(s, w, i, np::Exit::Undone, own);
                        if (gMut != 58) s.o[i].gl = 0;  // undone, not refused by the device: no lineage (ruled)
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
                    const int more = sp.kind == KCre && o.mk < 2 && !x.ex ? sp.cls : 0;
                    x.ok = sp.kind == KCre && o.mk >= 2 ? !imageRefused(s, w, o.mk - 2) : s.phys + size + more <= w.cap;
                    if (!x.ok && more && gMut != 67) {  // its bytes alone are asked for next
                        x.ex = 1;
                        emit(s, T::Drive, i, false);
                        break;
                    }
                    if (sp.kind == KCre && sp.thr) x.ok = 2;  // the driver throws: nothing made
                    if (x.ok == 1) s.phys = uint8_t(s.phys + size + more);
                    if (x.ok == 1 && more) x.big = uint8_t(x.big | 1 << o.mk);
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
                if (x.ok == 2) {  // a throw: the exit hold undoes the call, and the exception reaches its caller
                    const auto [own, n] = rollBack(s, w, i);
                    (void)n;
                    leaveCall(s, w, i, np::Exit::Undone, own);
                    x = Own{};
                    x.ph = Done;
                    emit(s, T::Lock, i, false);
                    break;
                }
                if (x.ok) {
                    x.made |= uint8_t(1 << (sp.kind == KPlc ? 0 : o.mk));
                    x.ok = 0, x.sub = 0, x.ex = 0;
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
                    if (sp.kind == KCre && sp.rsz) {  // resized: the old bytes to their free, the product its new size
                        retire(s, s.prod, false, false);
                        s.used[sp.root] = uint8_t(s.used[sp.root] - s.prod);
                        if (s.prod) creditRoot(s, w, sp.root);  // the old generation's charge comes back
                        s.prod = sp.sz[0], s.prodBusy = 0;
                        mark(s, w, sp.root);
                        x = Own{};
                        x.ph = Done;
                        emit(s, T::Lock, i, true);
                        break;
                    }
                    if (s.qm == i + 1) {  // the queue's chunk made: it stands, and who waited for the make is called
                        s.qs = s.qc[i], s.qm = 0;
                        if (gMut != 64) mark(s, w, kF);
                    }
                    const uint8_t t0 = x.took[0], t1 = x.took[1], m = x.made, pl = x.placed, bg = x.big;
                    x = Own{};
                    x.placed = pl, x.big = bg;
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
            case Told: {  // AHolderEnds: its caller ends a frame holding memory in the scope, its own or another's
                if (gMut != 33 && (wakesNow(s0, w, i) || !inStall(s0, w, i))) {
                    // Re-call when its record wakes, even if the survivors still cannot fit (S11); the refusal
                    // decides again. It also re-calls if another frame's end removed the stall.
                    doAsk(s0, T::Retry);
                    break;
                }
                // The caller's contract (i): it ends one or several frames holding memory in the scope, never all of
                // them (33: it may end all). The frames it ends together, in one step; this one retries if it survives.
                // The scope is its stalled group (33, its stall gone: any frame holding memory).
                unsigned holders = 0, endable = 0;
                for (const auto& [g, scope] : stallGroups(s0, w))
                    if ((g >> i & 1) && np::stalled(scope)) holders = g;
                for (int j = 0; j < kN; ++j)
                    if (!holders && holdsFrame(s0, w, j)) holders |= 1u << j;
                for (int j = 0; j < kN; ++j)
                    if (holders >> j & 1) endable |= s0.o[j].ph != InCall ? 1u << j : 0u;
                for (unsigned set = endable; set; set = (set - 1) & endable) {
                    if (set == holders && gMut != 33) continue;  // no survivor
                    State x = s0;
                    for (int j = 0; j < kN; ++j)
                        if (set >> j & 1) endFrame(x, w, j, true);
                    // A survivor stays told: its re-call follows, the stall gone.
                    emit(x, set == (1u << i) ? T::EndSelf : T::EndOther, i, false);
                }
                break;
            }
            case Unwinds: {  // its growth refused by the circle rule: its caller ends the frame (the cold unwind)
                State x = s0;
                endFrame(x, w, i, true);
                emit(x, T::Unwind, i, false);
                // A caller that does not end it but calls again (World::carryOn): its next call, a retry like any
                // other, which waits on its deficit again; what the others see is the rule's next report.
                if (w.carryOn) {
                    State y = s0;
                    Own& z = y.o[i];
                    z.ph = Waiting, z.t = Tok{}, z.t.ob = ob(np::Obstacle::Frame), z.t.st = Called;
                    doAsk(y, T::Retry);
                }
                break;
            }
            case Ended: {  // readmitted, under the contract: its frame's chunk (with its loan unless it ends them)
                if (sp.kind != KPlc || (!o.mayRedo && gMut != 20)) break;
                const int res = sp.reservation(), size = sp.frame + (o.noLoan ? 0 : sp.loan);
                if (!chainLimitsHold(s0, sp.root, res + sp.share) || sp.frame + sp.share > s0.L[kF] || sp.frame + sp.share > w.cap) {
                    State x = s0;
                    x.o[i] = Own{};
                    x.o[i].ph = Never;
                    emit(x, T::Redo, i, false, idealFits(s0, w, i) ? who(i) + " answered never though it fits" : "");
                    break;
                }
                // Its share, as its first admission took it; without loans, of a chunk of its size alone.
                const int stands = s0.qs ? s0.qb[s0.qs - 1] : 0;
                const bool apart = sp.share && o.noLoan == 2 && stands > sp.share && gMut != 66;
                if (sp.share && stands < sp.share && s0.qm) break;
                const int join = sp.share && stands >= sp.share && !apart ? s0.qs - 1 : -1;
                if (!shareFits(s0, w, sp.root, res, sp.share, join)) break;  // waits at admission, holding nothing
                State x = s0;
                Own& y = x.o[i];
                if (sp.share) {
                    int c = join;
                    const int at = c < 0 ? findExact(x, 0, sp.share) : -1;
                    if (at >= 0) {
                        removeIdle(x, at);
                    } else if (c < 0) {
                        if (x.held + sp.share > x.L[kF] || x.phys + sp.share > w.cap) {
                            if (!x.nIdle) break;
                            while (x.nIdle) retire(x, sizeOf(x.idle[0]), specOf(x.idle[0]), true), removeIdle(x, 0);
                            emit(x, T::RedoBatch, i, false);
                            break;
                        }
                        x.held = uint8_t(x.held + sp.share), x.phys = uint8_t(x.phys + sp.share);
                    }
                    if (c < 0) {
                        c = newQueueChunk(x, sp.share);
                        if (!apart) x.qs = uint8_t(c + 1);
                    }
                    joinShare(x, w, i, c, sp.share);
                }
                const int ex = findExact(x, 0, size), plain = o.noLoan ? -1 : findExact(x, 0, sp.frame);
                if (ex >= 0) {
                    removeIdle(x, ex);
                } else if (plain >= 0) {
                    removeIdle(x, plain), y.noLoan = 1;
                } else if (x.held + sp.frame <= x.L[kF] && x.phys + sp.frame <= w.cap) {
                    x.held = uint8_t(x.held + sp.frame), x.phys = uint8_t(x.phys + sp.frame);
                    y.noLoan = y.noLoan ? y.noLoan : 1;  // (no live count: today's sample, which the fourth form does not keep)
                } else {
                    x = s0;
                    if (!x.nIdle) break;
                    while (x.nIdle) retire(x, sizeOf(x.idle[0]), specOf(x.idle[0]), true), removeIdle(x, 0);
                    emit(x, T::RedoBatch, i, false);  // its decision retires the idle chunks first
                    break;
                }
                chainCharge(x, sp.root, res);
                const uint8_t nl = y.noLoan, re = y.re;
                y = Own{};
                y.ph = Fresh, y.noLoan = nl, y.re = re;
                readmitted(x, w, i);  // the youngest frame now
                emit(x, T::Redo, i, false);
                break;
            }
            case Holding: {
                State s = s0;
                Own& x = s.o[i];
                if (sp.kind == KAdm) {
                    const int size[2] = {sp.sz[0], sp.sz[1]};
                    for (int k = 0; k < 2; ++k)
                        if (size[k]) pushIdle(s, chunk(k, 0, x.took[k] ? x.took[k] : size[k]));
                    leaveShare(s, w, i, false);
                    if (size[0] + size[1]) {
                        mark(s, w, kF);
                        chainCharge(s, sp.root, -(size[0] + size[1]));
                        creditRoot(s, w, kF);
                    }
                } else if (sp.kind == KCre) {
                    for (int k = 0; k < 2; ++k)
                        if (x.placed >> k & 1) (sp.tex ? s.pp : s.cg) += sp.sz[k];
                        else retire(s, partBytes(sp, x, k), false, false);
                    givePlaces(s, 0);
                    s.used[sp.root] = uint8_t(s.used[sp.root] - sp.total());
                    creditRoot(s, w, sp.root);
                } else {
                    if (sp.sz[0]) pushIdle(s, chunk(sp.pk, 0, x.took[0] ? x.took[0] : sp.sz[0]));
                    if (x.recHeld) retire(s, sp.rec, false, false);
                    dropFrame(s, w, i);
                }
                x = Own{};
                x.ph = Done;
                emit(s, sp.stays ? T::HolderRelease : T::Release, i, false);
                break;
            }
            default: break;
        }
    }
    // The persistent holder's release (an event that may never come).
    // The readback hold's drop (its holder's act, eventually: the fairness clause).
    if (s0.rb) {
        State s = s0;
        s.rb = 0;
        emit(s, T::Drop, -1, false);
    }
    if (s0.holder == 1) {
        State s = s0;
        s.holder = 2;
        retire(s, w.holder, false, false);
        chainCharge(s, w.holderRoot, -int(w.holder));
        creditRoot(s, w, rootOfNode(w.holderRoot));
        emit(s, T::HolderRelease, -1, false);
    }
    // A second persistent range, and a frame under another node that holds memory and does not wait (another loop's):
    // each released, if ever, at once (events that may never come, as the holder's).
    if (s0.holder2 == 1) {
        State s = s0;
        s.holder2 = 2;
        retire(s, w.holder2, false, false);
        chainCharge(s, w.holder2Root, -int(w.holder2));
        creditRoot(s, w, rootOfNode(w.holder2Root));
        emit(s, T::HolderRelease, -1, false);
    }
    if (s0.fh == 1) {
        State s = s0;
        s.fh = 2;
        retire(s, w.fh, false, false);
        chainCharge(s, w.fhNode, -int(w.fh));
        creditRoot(s, w, rootOfNode(w.fhNode));
        emit(s, T::HolderRelease, -1, false);
    }
    if (s0.ch == 1) {  // the persistent product in the shared chunk
        State s = s0;
        s.ch = 2;
        s.used[kD] = uint8_t(s.used[kD] - w.chunkHeld);
        givePlaces(s, w.chunkHeld);
        creditRoot(s, w, kD);
        emit(s, T::HolderRelease, -1, false);
    }
    // The images of places nobody has any more, destroyed.
    if (s0.pp) {
        State s = s0;
        s.pp = 0;
        givePlaces(s, s0.pp);
        if (gMut != 68) creditRoot(s, w, kD);
        emit(s, T::Clear, -1, false);
    }
    if (s0.ps) {
        State s = s0;
        s.ps = 0;
        givePlaces(s, s0.ps);
        if (gMut == 69) creditRoot(s, w, kD);
        else markAll(s, w);  // the bytes were pendSpec's
        emit(s, T::Clear, -1, false);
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
    if (pressed(s0, w) && s0.nIdle && gMut != 54) {  // 54: the idle chunks never returned
        State s = s0;
        while (s.nIdle) retire(s, sizeOf(s.idle[0]), specOf(s.idle[0]), true), removeIdle(s, 0);
        emit(s, T::Pressure, -1, false);
    }
    // The limit.
    // The limit (of a root or a child; Budget::setLimit). Lowered: a marked change under its root, and every frame
    // under the node has its room changed (limitLowered: its local generation moves, which its placements' tickets
    // sample). Raised: a credit under its root.
    if (w.cut && s0.cut == 0) {
        State s = s0;
        s.L[w.cutRoot] = uint8_t(s.L[w.cutRoot] - 1), s.cut = 1;
        mark(s, w, rootOfNode(w.cutRoot));
        for (int i = 0; i < kN; ++i)
            if (w.o[i].kind == KPlc && onChain(nodeOf(w, i), w.cutRoot) && hasTok(s.o[i])) s.o[i].t.frame = 1;
        emit(s, T::Cut, -1, false);
    }
    if (w.cut == 2 && s0.cut == 1) {
        State s = s0;
        s.L[w.cutRoot] = uint8_t(s.L[w.cutRoot] + 1), s.cut = 2;
        creditRoot(s, w, rootOfNode(w.cutRoot));  // raised: a real return
        emit(s, T::Restore, -1, false);
    }
    return out;
}

State initial(const World& w) {
    State s;
    for (int r = 0; r < kNodes; ++r) s.L[r] = w.L[r];
    if (w.holder) s.holder = 1, s.phys = w.holder, s.live = w.holder, chainCharge(s, w.holderRoot, w.holder);
    if (w.holder2) {
        s.holder2 = 1, s.phys = uint8_t(s.phys + w.holder2), s.live = uint8_t(s.live + w.holder2);
        chainCharge(s, w.holder2Root, w.holder2);
    }
    if (w.fh) {
        s.fh = 1, s.phys = uint8_t(s.phys + w.fh), s.live = uint8_t(s.live + w.fh);
        chainCharge(s, w.fhNode, w.fh);
    }
    s.rb = w.rbHold;
    if (w.prod) {
        s.prod = w.prod, s.phys = uint8_t(s.phys + w.prod), s.live = uint8_t(s.live + w.prod);
        s.used[w.prodRoot] = uint8_t(s.used[w.prodRoot] + w.prod);
    }
    if (w.chunk) {
        s.cb = w.chunk, s.cg = uint8_t(w.chunk - w.chunkHeld), s.ch = 1;
        s.phys = uint8_t(s.phys + w.chunk), s.live = uint8_t(s.live + w.chunk);
        s.used[kD] = uint8_t(s.used[kD] + w.chunkHeld);
    }
    if (w.idle0) {
        pushIdle(s, chunk(w.idle0 >> 4, 0, w.idle0 & 7));
        s.phys = uint8_t(s.phys + (w.idle0 & 7)), s.live = uint8_t(s.live + (w.idle0 & 7));
        s.held = uint8_t(s.held + (w.idle0 & 7));
    }
    if (w.q0) {
        s.qb[0] = w.q0, s.qs = 1;
        s.phys = uint8_t(s.phys + w.q0), s.live = uint8_t(s.live + w.q0), s.held = uint8_t(s.held + w.q0);
        for (int i = 0; i < kN; ++i)
            if (w.o[i].kind == KPlc && w.o[i].share) joinShare(s, w, i, 0, w.o[i].share);
    }
    for (int i = 0; i < kN; ++i)
        if (w.o[i].kind == KPlc) {
            const uint8_t f = uint8_t(w.o[i].frame + w.o[i].loan);
            s.phys = uint8_t(s.phys + f), s.live = uint8_t(s.live + f), s.held = uint8_t(s.held + f);
            chainCharge(s, w.o[i].root, w.o[i].reservation());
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

// The completeness check's oracle, written apart from ask: whether an owner's request would be served by an attempt
// now, ungated (the gate, its lineage and its availability left out). Over the gate's decision: the device and what a
// fresh make needs before it (its credit, the pool's bound).
bool feasibleNow(const State& s, const World& w, int i) {
    const Spec& sp = w.o[i];
    const Own& o = s.o[i];
    auto device = [&](int b) { return int(s.phys) + b <= int(w.cap); };
    if (sp.kind == KPlc) {
        if (sp.rec) return device(sp.rec);
        if (sp.deficit && !o.grown) return false;  // frame-local: a grow answers it
        const int extra = extraOf(sp, o);
        if (extra && !chainFits(s, sp.root, extra)) return false;
        if (!sp.sz[0] || findExact(s, sp.pk, sp.sz[0]) >= 0) return true;
        return s.held + sp.sz[0] <= s.L[kF] && device(sp.sz[0]);
    }
    if (sp.kind == KAdm) {  // every part not taken whole from an idle chunk is made
        const int share = sp.share, stands = s.qs ? s.qb[s.qs - 1] : 0;
        const bool apart = share && sp.nol && stands > share, joins = share && stands >= share && !apart;
        int fresh = 0;
        if (!shareFits(s, w, sp.root, sp.total(), share, joins ? s.qs - 1 : -1)) return false;
        State t = s;  // the idle chunks, each taken once
        if (share && !joins) {
            if (s.qm && !apart) return false;
            int at = findExact(t, 0, share);
            if (at < 0 && !sp.nol && s.ql > share && s.ql <= 2 * share) at = findExact(t, 0, s.ql);
            if (at >= 0) removeIdle(t, at);
            else fresh += share;
        }
        const int size[2] = {sp.sz[0], sp.sz[1]};
        for (int k = 0; k < 2; ++k) {
            if (!size[k]) continue;
            const int at = findExact(t, k, size[k]);
            if (at >= 0) removeIdle(t, at);
            else fresh += size[k];
        }
        return s.held + fresh <= s.L[kF] && device(fresh);
    }
    if (sp.kind == KCre) {  // every make
        if (sp.rsz && (s.prodBusy || sp.total() > s.L[sp.root])) return false;
        const int need = sp.rsz ? resizeNeed(s, sp) : sp.total();
        int left = sp.inp ? s.cg : 0, fresh = 0;
        for (const uint8_t n : sp.sz) (n <= left ? left : fresh) += n <= left ? -int(n) : int(n);
        return (!need || s.used[sp.root] + need <= s.L[sp.root]) && device(fresh) && !(sp.tex && sp.sz[1] && imageRefused(s, w, 1));
    }
    return false;
}

// A wake already on its way to a parked token: its cohort's recovery pending (it completes when the makers and the
// speculative bytes drain), a non-speculative free pending (its acknowledgement is E2), or idle chunks beside a Device
// ticket (ruled (A)): the pressure step retires them, and their acknowledgement is E2. Production presses the device
// in every pass that leaves a Device ticket standing while a pool holds an idle chunk (decide(), pressDevice), so the
// step is due the moment a chunk goes idle; the delivery check below follows it to the waiter.
bool wakeDue(const State& s, const World& w, int i) {
    const Own& o = s.o[i];
    if (o.t.cohort == 1 && s.recovering) return true;
    if (s.nIdle && pressed(s, w) && gMut != 54) return true;
    for (int j = 0; j < s.nFree; ++j)
        if (!frSpec(s.fr[j])) return true;
    return s.pp && gMut != 68 && rootOf(w, i) == kD;  // a place about to be free: its root's credit
}

// "Due" means delivered: from a state the completeness check excuses for a due wake, the due events' owners alone (the
// driver's reclaim, acknowledgement and pressure steps; the makers in flight) reach the waiter on every path: it is
// called or its request re-judged, with no caller's act between. 0: a path ends with it still parked; 2: the search was
// cut (a finding too: the check could not decide).
int deliveredDue(const State& s0, const World& w, int i) {
    std::unordered_set<std::string> seen{key(s0)};
    std::vector<State> todo{s0};
    while (!todo.empty()) {
        const State s = todo.back();
        todo.pop_back();
        if (s.o[i].ph != Waiting || s.o[i].t.st != Registered) continue;  // called, or re-judged
        bool any = false;
        for (const Next& n : successors(s, w)) {
            const bool owner = n.who < 0 ? (n.t == T::Reclaim || n.t == T::Ack || n.t == T::Pressure || n.t == T::Clear)
                                         : (n.who != i && s.o[n.who].ph == InCall);
            if (!owner) continue;
            any = true;
            if (seen.insert(key(n.s)).second) {
                if (seen.size() > 20000) return 2;
                todo.push_back(n.s);
            }
        }
        if (!any) return 0;
    }
    return 1;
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
        if (x.kind == KAdm) std::snprintf(b, sizeof b, "adm %d+%d%s%s", x.sz[0], x.sz[1], x.nol ? " no loan" : "", x.stays ? " stays" : "");
        else if (x.kind == KCre && x.rsz)
            std::snprintf(b, sizeof b, "resize %c to %d%s", "FRD"[x.root], x.sz[0], x.thr ? " throws" : "");
        else if (x.kind == KCre) std::snprintf(b, sizeof b, "cre %c %d+%d", "FRD"[x.root], x.sz[0], x.sz[1]);
        else
            std::snprintf(b, sizeof b, "plc f%d c%d k%d x%d%s%s%s%s", x.frame, x.sz[0], x.pk, x.extra,
                          x.deficit ? " def" : "", x.unwind ? " unw" : "",
                          x.loan ? (" l" + std::to_string(x.loan)).c_str() : "",
                          x.blocked ? " blk" : x.rec ? (" rec" + std::to_string(x.rec)).c_str() : "");
        return std::string(b) + (x.cls ? " class+" + std::to_string(x.cls) : std::string()) + (x.inp ? " placed" : "") +
               (x.tex ? " tex" : "") + (x.share ? " shares " + std::to_string(x.share) : std::string()) + (x.spin ? " spins" : "") +
               (x.borrow ? " presenting " + who(x.borrow - 1) + "'s lineage" : std::string());
    };
    char b[256];
    std::string third = w.o[2].kind != KNone ? "; C " + sp(w.o[2]) : std::string();
    if (w.prod) third += "; product " + std::to_string(w.prod) + "FRD"[w.prodRoot];
    if (w.rbHold) third += "; a readback hold";
    std::snprintf(b, sizeof b, "%s%sA %s; B %s%s; cap %d holder %d%c L %d/%d/%d cut %d%c idle %d abandon %d",
                  w.name.c_str(), w.name.empty() ? "" : ": ", sp(w.o[0]).c_str(), sp(w.o[1]).c_str(), third.c_str(),
                  w.cap, w.holder, "FRD12"[w.holderRoot], w.L[0], w.L[1], w.L[2], w.cut, "FRD12"[w.cutRoot], w.idle0,
                  w.abandon);
    std::string out = b;
    if (w.L[kC1] || w.L[kC2]) out += "; children of F: L " + std::to_string(w.L[kC1]) + "/" + std::to_string(w.L[kC2]);
    if (w.holder2) out += "; a second range " + std::to_string(w.holder2) + "FRD12"[w.holder2Root];
    if (w.fh) out += "; another loop's frame " + std::to_string(w.fh) + "FRD12"[w.fhNode];
    for (int i = 0; i < kN; ++i)
        if ((w.o[i].kind == KPlc || w.o[i].kind == KAdm) && w.o[i].root != kF) out += "; " + who(i) + " under " + "FRD12"[w.o[i].root];
    if (w.chunk) out += "; a products' chunk of " + std::to_string(w.chunk) + " with " + std::to_string(w.chunkHeld) + " held";
    if (w.imageRefused) out += "; second images refused beside the holder";
    if (w.q0) out += "; the queue's chunk of " + std::to_string(w.q0) + " stands";
    return out;
}
// A state's owners and pressure, for a failure's report.
std::string dump(const State& s) {
    std::string out;
    for (int i = 0; i < kN; ++i) {
        const Own& o = s.o[i];
        char b[160];
        std::snprintf(b, sizeof b, " %c{ph %d sub %d gated %d cohort %d e2 %d e3 %d tok %d/%d m%d r%d c%d k%d f%d}", char('A' + i),
                      o.ph, o.sub, o.gated, o.cohort, o.e2, o.e3, o.t.ob, o.t.st, o.t.marks, o.t.ret, o.t.cred,
                      o.t.cohort, o.t.frame);
        out += b;
    }
    if (s.qs || s.qm) {
        out += " queue{stands " + std::to_string(s.qs ? s.qb[s.qs - 1] : 0) + (s.qm ? " made by " + who(s.qm - 1) : std::string());
        for (int i = 0; i < kN; ++i)
            if (s.qc[i]) out += " " + who(i) + ":" + std::to_string(s.qn[i]) + "/" + std::to_string(s.qb[s.qc[i] - 1]);
        out += "}";
    }
    if (s.cb || s.pp || s.ps)
        out += " products{chunk " + std::to_string(s.cb) + " free " + std::to_string(s.cg) + " pending " + std::to_string(s.pp) +
               "+" + std::to_string(s.ps) + "}";
    char b[160];
    std::snprintf(b, sizeof b, " dev{phys %d phase %d rec %d owed %d frees %d idle %d held %d L %d/%d/%d used %d/%d/%d}",
                  s.phys, s.phase, s.recovering, s.owed, s.nFree, s.nIdle, s.held, s.L[0], s.L[1], s.L[2], s.used[0],
                  s.used[1], s.used[2]);
    return out + b;
}
thread_local size_t gBound = 30000000;  // states per world (the probe's own, smaller: kProbeBound)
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
            std::string ann;
            if (std::getenv("PALLADION_ROOM_MODEL_TRAILX"))
            {
                ann = "[e" + std::to_string(states[x].entries) + " p" + std::to_string(states[x].phase);
                for (int i = 0; i < kN; ++i) {
                    const Own& o = states[x].o[i];
                    ann += " " + std::to_string(o.ph) + "/" + std::to_string(o.t.ob) + std::to_string(o.t.st) +
                           (o.t.stall ? "s" : "") + (o.gated ? "g" : "");
                }
                ann += " u" + std::to_string(states[x].used[0]) + " h" + std::to_string(states[x].held) + "]";
            }
            t = std::string(" ") + tName(T(tr >> 2)) + ((tr & 3) ? "(" + who((tr & 3) - 1) + ")" : std::string()) + ann + t;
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
        if (states.size() > gBound) {  // a modelling fault: stop it, named (a probe's world: skipped, counted)
            fail(KCycle, "the world passed the model's bound on states", at);
            c.states = states.size();
            return c;  // no cycle check over a graph not built whole
        }
        const State s = states[at];
        const std::vector<Next> next = successors(s, w);
        c.transitions += next.size();
        edgeAt.push_back(uint32_t(edges.size()));
        if (next.empty()) {
            ++c.quiescent;
            for (int i = 0; i < kN; ++i)
                if (w.o[i].kind != KNone && s.o[i].ph != Done && s.o[i].ph != Never)
                    fail(KTerminal, who(i) + " left unserved at quiescence", at);
        }
        // PALLADION_ROOM_MODEL_NEVERTRAIL=1: the first path to an owner answered never, printed (a diagnostic).
        if (std::getenv("PALLADION_ROOM_MODEL_NEVERTRAIL")) {
            static std::atomic<int> shown{0};
            for (int i = 0; i < kN; ++i)
                if (s.o[i].ph == Never && shown.fetch_add(1) < 2)
                    std::printf("[room-model] never-trail %s:%s; at it:%s\n", who(i).c_str(), trail(at).c_str(), dump(s).c_str());
        }
        // Token completeness over the gate's decision: no owner parked on a Device token that does not wake while its
        // request would be served now (the oracle), with no stall edge due to reach it.
        if (gForm == Form::Fourth)
            for (int i = 0; i < kN; ++i) {
                const Own& o = s.o[i];
                if (w.o[i].kind == KNone || o.ph != Waiting || o.t.st != Registered) continue;
                if (o.t.ob != ob(np::Obstacle::Device) || wakesNow(s, w, i) || !feasibleNow(s, w, i)) continue;
                if (!wakeDue(s, w, i)) {
                    fail(KStrand, who(i) + " parked on a Device token that does not wake while its request would be served now", at);
                    continue;
                }
                const int d = deliveredDue(s, w, i);
                if (d != 1)
                    fail(KStrand, who(i) + (d == 0 ? "'s due wake (a pending free or its cohort's recovery) is not delivered by its owners' steps"
                                                   : "'s due wake: the delivery check was cut"), at);
            }
        bool onlyMayNever = true;
        for (const Next& n : next) onlyMayNever &= n.t == T::HolderRelease || n.t == T::Restore;
        if (onlyMayNever) {
            ++c.sleepers;
            // Form S: a stalled scope whose waiters are still registered (a growth's included: it waits on its grow's
            // callback, which the circle rule answers), with only events that may never come left, is a stall the
            // layer did not report. Use the independent subset check here too: a missing obstacle must not
            // make both the decision and the check blind to the same stall.
            if (formS())
                for (int i = 0; i < kN; ++i)
                    if (((s.o[i].ph == Waiting && s.o[i].t.st == Registered) || s.o[i].growth) &&
                        checkStallAnswer(s, w, i).empty())
                        fail(KTerminal, who(i) + " registered in a stall not reported (with only events that may never come left)", at);
            for (int i = 0; i < kN; ++i) {
                if (w.o[i].kind == KNone || s.o[i].ph != Waiting || s.o[i].t.st != Registered) continue;
                const Res r = retryAlone(s, w, i);
                const std::string whoName = who(i);
                if (r == RPub)
                    fail(KStrand, whoName + " asleep while its retry alone would be served (with only events that may never come left)", at);
                if (r == RNever)
                    fail(KTerminal, whoName + " asleep while its retry would be answered never (with only events that may never come left)", at);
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
                                   (n.who >= 0 ? "(" + who(n.who) + ")" : std::string()) + "; before it:" + dump(s);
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
            cyc += std::string(cyc.empty() ? "" : " ") + tName(T(tr >> 2)) + ((tr & 3) ? "(" + who((tr & 3) - 1) + ")" : std::string());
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
Spec plcL(int frame, int chunk, int loan, int blocked) {
    Spec x = plc(frame, chunk, chunk);  // its one arena fills the reservation; a loan costs no extra credit
    x.loan = uint8_t(loan), x.blocked = uint8_t(blocked);
    return x;
}
// `x` with a share of the queue's memory: an admission asks it, a placement's frame holds it (World::q0).
Spec sharing(Spec x, int share, int node = kF, bool nol = false, bool stays = false) {
    x.share = uint8_t(share), x.root = uint8_t(node), x.nol = nol, x.stays = stays;
    return x;
}
// `x` with a class one larger than each of its makes; one whose parts may lie in the shared chunk, textures or buffers.
Spec classed(Spec x) {
    x.cls = 1;
    return x;
}
Spec inChunk(Spec x, bool tex) {
    x.inp = 1, x.tex = tex;
    return x;
}
World world(std::string name, Spec a, Spec b, int cap, int lf, int lr = 8, int ld = 8) {
    World w;
    w.name = std::move(name), w.o[0] = a, w.o[1] = b, w.cap = uint8_t(cap);
    w.L[kF] = uint8_t(lf), w.L[kR] = uint8_t(lr), w.L[kD] = uint8_t(ld);
    return w;
}
// The whole loan goes idle, but only its charge held reservation space. In S5 the batch must retire all 4,
// not just the 3 bytes lent over the charge. The credit stays with the frame until it ends.
TEST(FramePool, TheRoomModelReturnsALoanWhole) {
    const Spec a = plcL(1, 1, 3, 0);
    const World w = world("S5", a, Spec{}, 8, 4);
    State s = initial(w);
    EXPECT_EQ(ask(s, w, 0).r, RWait);
    EXPECT_EQ(s.retiring, 4);
    EXPECT_EQ(s.used[kF], 1);
    EXPECT_EQ(frameChunk(a, s.o[0]), 0);
    EXPECT_EQ(extraOf(a, s.o[0]), 0);
}
// Walk one schedule in a named world when liveness alone would not tell us which action served the caller.
bool takeStep(State& s, const World& w, T t, int i = -1, unsigned ends = 0) {
    for (const Next& n : successors(s, w)) {
        if (n.t != t || n.who != i) continue;
        if (ends) {
            unsigned ended = 0;
            for (int j = 0; j < kN; ++j)
                if (n.s.o[j].ph == Ended) ended |= 1u << j;
            if (ended != ends) continue;
        }
        s = n.s;
        return true;
    }
    return false;
}
World s11() {
    World w = world("S11 three frames, one end leaves the rest stalled", plc(1, 2), plc(1, 2), 3, 9);
    w.o[2] = plc(1, 2), w.endOwn = 0;
    return w;
}
TEST(FramePool, TheRoomModelReportsTheStallAgainAfterTheSurvivorsRecall) {
    const World w = s11();
    State s = initial(w);
    auto step = [&](T t, int i = -1) { return takeStep(s, w, t, i); };
    auto refuse = [&](T t, int i) { return step(t, i) && step(T::Drive, i) && step(T::Lock, i); };
    ASSERT_TRUE(refuse(T::Arrive, 0) && step(T::Register, 0) && refuse(T::Retry, 0) && step(T::Register, 0));
    ASSERT_TRUE(refuse(T::Arrive, 1) && step(T::Register, 1) && refuse(T::Arrive, 2));
    ASSERT_EQ(s.o[2].ph, Told);
    ASSERT_TRUE(takeStep(s, w, T::EndOther, 2, 1u << 0));
    // B has re-called. C's told record alone now presses for A's idle chunk. Even once the step finishes,
    // two holders on a device of three still cannot place two more: both re-call, and the second stall is reported.
    ASSERT_TRUE(step(T::Retry, 1));
    ASSERT_TRUE(step(T::Pressure) && step(T::Reclaim) && step(T::Ack));
    ASSERT_TRUE(step(T::Retry, 2));
    ASSERT_TRUE(step(T::Drive, 1) && step(T::Lock, 1) && step(T::Drive, 2) && step(T::Lock, 2));
    // B sampled before the acknowledgement; both Normal calls get their cohort wake. No outside lift:
    // the two gated refusals must report the surviving circle, by the answer and by the other frame's call.
    ASSERT_TRUE(step(T::Register, 1) && step(T::Register, 2));
    ASSERT_TRUE(refuse(T::Retry, 1) && step(T::Register, 1) && refuse(T::Retry, 2));
    EXPECT_EQ(s.o[2].ph, Told);
    EXPECT_TRUE(s.o[1].t.stall);
}
TEST(FramePool, TheRoomModelRechecksCreditBeforeClaimingAMadeChunk) {
    for (int blocked : {0, 1}) {
        Spec a = plcL(1, 1, 1, blocked), b = plc(1, 1, 0, 1);
        a.root = b.root = kC1;
        World w = world("P1a", a, b, 4, 4);
        w.L[kC1] = 3;
        State s = initial(w);
        auto step = [&](T t, int i) { return takeStep(s, w, t, i); };
        ASSERT_TRUE(step(T::Arrive, 0) && step(T::Drive, 0) && step(T::Lock, 0));
        ASSERT_TRUE(step(T::Arrive, 1) && step(T::Grow, 1) && step(T::Recheck, 0));
        EXPECT_EQ(s.o[0].ph, blocked ? Ended : Holding);
        EXPECT_EQ(pendSpec(s), blocked ? 1u : 0u);
        EXPECT_GE(findExact(s, 0, 2), 0);
    }
}
// The placement samples before its own exit releases the claim. Both refusals get one call before
// reclamation; retrying unchanged encounters the same obstacle without entering another make.
TEST(FramePool, TheRoomModelCallsTheUnclaimedPlacementBeforeItsFree) {
    for (const bool growth : {false, true}) {
        SCOPED_TRACE(growth ? "Growth" : "Budget");
        World w = world("unclaimed", plc(1, 1, 1), plc(1, 1, 0, 1), 5, growth ? 4 : 3);
        if (growth) {  // B registers behind its child's last credit; otherwise its grow takes the root's.
            w.o[1].root = kC1, w.L[kC1] = 2, w.holder = 1, w.holderRoot = kC1;
        }
        State s = initial(w);
        auto step = [&](T t, int i = 0) { return takeStep(s, w, t, i); };
        ASSERT_TRUE(step(T::Arrive) && step(T::Drive) && step(T::Lock));
        ASSERT_TRUE(step(T::Arrive, 1) && step(T::Grow, 1) && step(T::Recheck));
        const auto obstacle = ob(growth ? np::Obstacle::Growth : np::Obstacle::Budget);
        ASSERT_EQ(s.o[0].t.ob, obstacle);
        ASSERT_EQ(pendSpec(s), 1u);
        ASSERT_TRUE(step(T::Register));
        ASSERT_EQ(s.o[0].t.st, Called);
        ASSERT_FALSE(s.o[0].t.stall);
        ASSERT_TRUE(step(T::Retry));
        ASSERT_EQ(s.o[0].ph, Waiting);
        EXPECT_EQ(s.o[0].t.ob, obstacle);
        EXPECT_EQ(pendSpec(s), 1u);
        ASSERT_TRUE(step(T::Register));
        EXPECT_EQ(s.o[0].t.st, Registered);
    }
}
TEST(FramePool, TheRoomModelReservesBothGenerationsDuringResize) {
    Spec a = cre(kR, 1), b = cre(kR, 3);
    a.rsz = b.rsz = 1;
    World w = world("busy resize", a, b, 4, 4, 2);
    w.prod = 1, w.o[2] = cre(kR, 1);
    State s = initial(w);
    ASSERT_EQ(ask(s, w, 0).r, RCommit);
    EXPECT_EQ(ask(s, w, 1).r, RNever);  // impossible even when A has finished
    EXPECT_EQ(ask(s, w, 2).r, RWait);   // possible only once A has finished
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
    // The queue's memory (gpu.h). Two frames that share one chunk: the second waits for the make and is called as it ends.
    // A's frame stays, so that its end is not what calls.
    v.push_back({world("Q1 two share one chunk", sharing(adm(1, 0), 2, kF, false, true), sharing(adm(1, 0), 2), 4, 4), Form::Fourth, KStrand, 64});
    // A share that grows while two frames hold the smaller chunk: beside it where both fit; at the bound (and on a device
    // of the same size) once they have ended and that chunk has gone to its free.
    for (int room : {3, 2}) {
        World w = world(room == 3 ? "Q2 a share grows beside the chunk that stands" : "Q3 a share grows at the bound",
                        sharing(adm(0, 0), 1), sharing(adm(0, 0), 1), room, room);
        w.o[2] = sharing(adm(0, 0), 2);
        v.push_back({w, Form::Fourth, KStrand, -1});
    }
    // Under a child: A's end leaves the chunk to B, whose frame may stay for good, and the charge falls to B's share, which
    // leaves C room.
    {
        World w = world("Q4 the largest holder's end leaves room", sharing(adm(0, 0), 2, kC1), sharing(adm(0, 0), 1, kC1, false, true), 4, 6);
        w.o[2] = adm(1, 0), w.o[2].root = kC1, w.L[kC1] = 2;
        v.push_back({w, Form::Fourth, KStrand, 63});
    }
    // The same where only the child's charge falls: a frame under the other child has as large a share, for good.
    {
        World w = world("Q5 a child's charge falls and the root's does not", sharing(adm(0, 0), 2, kC2, false, true), sharing(adm(0, 0), 2, kC1), 4, 6);
        w.o[2] = adm(1, 0), w.o[2].root = kC1, w.L[kC1] = 2, w.L[kC2] = 2;
        v.push_back({w, Form::Fourth, KStrand, 63});
    }
    // Two rivals of different sizes where nothing stands, one made at a time, with a limit cut under the make.
    for (int cut : {0, 1, 2}) {
        World w = world("Q6 rivals of two sizes, cut " + std::to_string(cut), sharing(adm(1, 0), 1), sharing(adm(0, 1), 2), 5, 5);
        w.cut = uint8_t(cut);
        v.push_back({w, Form::Fourth, KStrand, -1});
    }
    // Without loans: beside a larger chunk that may stand for good it has one of its own size, so both stand; else its own stands.
    {
        World w = world("Q7 without loans beside a larger chunk", sharing(adm(0, 0), 2, kF, false, true), sharing(adm(1, 0), 1, kF, true), 4, 4);
        v.push_back({w, Form::Fourth, KStrand, -1});
        w.o[0].stays = 0, w.o[2] = sharing(adm(1, 0), 1, kF, true), w.name = "Q8 two without loans";
        v.push_back({w, Form::Fourth, KStrand, -1});
    }
    // The device refuses a make beside a share: what the undone commit charged for it is no credit to its own retry.
    v.push_back({world("Q9 a refused admission's own share", sharing(adm(1, 0), 1), Spec{}, 1, 4), Form::Fourth, KCycle, 62});
    v.push_back({world("Q10 two share on a small device", sharing(adm(1, 0), 1), sharing(adm(1, 0), 1), 2, 4), Form::Fourth, KCycle, -1});
    // A frame alone on a chunk larger than its share, which keeps the pool from its own next request: LoansEnd.
    {
        World w = world("Q11 a lone holder of a larger chunk", sharing(plc(1, 1, 1), 1), Spec{}, 4, 3);
        w.q0 = 2;
        v.push_back({w, Form::Fourth, KTerminal, 65});
        // And with another holder, whose end may be what makes the room: a wait, then the same.
        w.name = "Q12 two holders of a larger chunk", w.o[1] = sharing(plc(0, 0), 2);
        v.push_back({w, Form::Fourth, KTerminal, -1});
    }
    // The same frame readmitted without loans, while another has the larger chunk: it takes one of its own size, and is told
    // LoansEnd no more.
    {
        World w = world("Q14 readmitted without loans beside a larger chunk", sharing(plc(1, 1, 1), 1), sharing(adm(0, 0), 2), 4, 3);
        w.q0 = 2;
        v.push_back({w, Form::Fourth, KNever, 66});
    }
    // A frame that holds nothing but a share holds memory: it and another wait for each other's, and a stall is told.
    {
        World w = world("Q13 a share alone closes a stall", sharing(plc(0, 1, 1), 2), plc(1, 1, 1), 5, 3);
        w.q0 = 2;
        v.push_back({w, Form::Fourth, KTerminal, 14});
    }
    // Form S. Each red under the section before form S (mutation 14: no stall detection) or under the mutation named.
    // S1: two frames, each holding 1 of a device of 2, each placing 1 more: both wait on the device the other holds.
    v.push_back({world("S1 two frames wait on the device each other holds", plc(1, 1), plc(1, 1), 2, 4), Form::Fourth,
                 KTerminal, 14});
    // S1 after two early ends and a readmission: a free is still pending on the device (25: ignored).
    v.push_back({world("S1f device wait with a free pending", plc(1, 1), plc(1, 1), 2, 4), Form::Fourth, KNever, 25});
    // S1 again, readmitting an ended frame at once (the contract dropped): the reader's livelock.
    v.push_back({world("S1' readmitted at once", plc(1, 1), plc(1, 1), 2, 4), Form::Fourth, KCycle, 20});
    // S2: two frames, each placing a chunk that needs extra credit the other frame's reservation holds.
    v.push_back({world("S2 two frames wait on credit each other holds", plc(1, 1, 1), plc(1, 1, 1), 4, 2),
                 Form::Fourth, KTerminal, 14});
    // S2 after two early ends. A's batch completes before B is readmitted. B meets A's credit, but A
    // already has its call for room, not a stall call (36: counting A as waiting gives a spurious AHolderEnds).
    v.push_back({world("S2w a frame woken at the bound before a credit refusal", plc(1, 1, 1), plc(1, 1, 1), 4, 2),
                 Form::Fourth, KNever, 36});
    // S3: the reader's loan circle: the pool's limit 4; each frame borrowed an idle 2 for its 1, then streams 1 (extra
    // 1: credit passes, the pool is at its bound with nothing idle). Without the stall and the loan rules it hangs.
    v.push_back({world("S3 the loan circle, loans unused", plcL(1, 1, 1, 0), plcL(1, 1, 1, 0), 6, 4),
                 Form::Fourth, KTerminal, 29});
    v.push_back({world("S3' the loan circle, blocks in the loans", plcL(1, 1, 1, 1), plcL(1, 1, 1, 1), 6, 4),
                 Form::Fourth, KTerminal, 29});
    // S4: a frame whose loan is the whole pool, a block in it, then a stream: its own loan blocks it. LoansEnd; as Wait
    // it hangs (21), as Never the redo without loans placing shows it wrong (22).
    v.push_back({world("S4 self-block, a block in the loan", plcL(1, 1, 3, 1), Spec{}, 8, 4), Form::Fourth,
                 KTerminal, 21});
    v.push_back({world("S4' self-block answered never", plcL(1, 1, 3, 1), Spec{}, 8, 4), Form::Fourth, KNever, 22});
    // S5: the same with nothing in the loan: the layer gives it back under the same lock.
    v.push_back({world("S5 self-block, the loan unused", plcL(1, 1, 3, 0), Spec{}, 8, 4), Form::Fourth, KTerminal,
                 28});
    // S6: one frame blocked by a non-frame holder (the persistent range fills the device): no stall; a stall answer
    // there is a victim without benefit (26: fired with one frame).
    {
        World w = world("S6 one frame beside a non-frame holder", plc(1, 1), Spec{}, 2, 4);
        w.holder = 1, w.holderRoot = kR;
        v.push_back({w, Form::Fourth, KNever, 26});
    }
    // S7: two frames beside a non-frame holder, the device full.
    {
        World w = world("S7 two frames beside a non-frame holder", plc(1, 1), plc(1, 1), 3, 4);
        w.holder = 1, w.holderRoot = kR, w.endOwn = 0;  // ends at a Wait are S1's
        v.push_back({w, Form::Fourth, KCycle, 33});
    }
    // S8: three frames, each waiting on another kind: A on the device, B on a growth (its local deficit), C on extra
    // credit; the frame root's credit is full. AHolderEnds to A and C; B's growth stays registered. Both answers
    // firing (23) refuses B's growth too.
    {
        World w = world("S8 device, growth and credit", plc(1, 1), plc(1, 1, 0, 1), 3, 4);
        w.o[2] = plc(1, 1, 1), w.endOwn = 0;  // three owners: ends at a Wait left to the pairs
        v.push_back({w, Form::Fourth, KNever, 23});
    }
    // S9: three frames in a device circle (each holds 1 of a device of 3, each places 1 more): the caller may end two
    // at once and readmits them after the survivor is served. 33: it ends all three.
    {
        World w = world("S9 three frames, two ended at once", plc(1, 1), plc(1, 1), 3, 6);
        w.o[2] = plc(1, 1), w.endOwn = 0;
        v.push_back({w, Form::Fourth, KCycle, 33});
    }
    // S11: three frames in a device circle (each holds 1 of a device of 3, each places 2 more): one end leaves the other
    // two stalled, so a second stall follows the first; a counter left stale by the first episode's retries hides the
    // second (42).
    v.push_back({s11(), Form::Fourth, KTerminal, 42});
    // N: Never is reachable without the own-rollback exclusion, for each kind of isolated loser: Wait at the refusal,
    // its token called once its own rollback is acknowledged (E6), and the standing refusal's finality on the retry
    // answers never (an admission: "cap-1 speculative never").
    v.push_back({world("N2 a frame placement alone on a device it cannot fit", plc(1, 2), Spec{}, 2, 4), Form::Fourth,
                 KTerminal, -1});
    v.push_back({world("N3 a creation alone, its second make refused", cre(kR, 1, 2), Spec{}, 2, 4, 4, 4), Form::Fourth,
                 KTerminal, -1});
    {
        Spec r = plc(1, 0);
        r.rec = 2;
        v.push_back({world("N4 a record-time refusal alone", r, Spec{}, 2, 4), Form::Fourth, KTerminal, -1});
    }
    // E43: a caller retries before its ticket is called, while the release that would serve it is pending: the
    // standing refusal counts the pending free as able to come back and answers Wait (43: pending frees left out, a
    // premature never), for an admission and a frame placement.
    for (const Spec& a : {adm(2, 0), plc(1, 1)}) {
        World w = world(std::string("E43 a retry before the release it waits on is acknowledged, ") +
                            (a.kind == KAdm ? "an admission" : "a frame placement"),
                        a, adm(1, 0), 2, 4);
        w.early = 1;
        v.push_back({w, Form::Fourth, KNever, 43});
    }
    // L1, L2: a spinner (it never presents its lineage: its every call an arrival, a few of them, then it gives up)
    // beside a contender that presents its own. Attribution holds (each of the spinner's gated entries is its own
    // arrival's), and the contender is served (L1) or answered never (L2) all the same: the spinner starves nobody but
    // itself.
    {
        Spec sp = adm(2, 1);
        sp.spin = 1;
        v.push_back(
            {world("L1 a spinner beside a contender that fits", adm(1, 1), sp, 2, 4), Form::Fourth, KTerminal, -1});
        sp = adm(1, 0), sp.spin = 1;
        v.push_back({world("L2 a spinner beside a contender that never fits", adm(2, 1), sp, 2, 4), Form::Fourth,
                     KTerminal, -1});
    }
    // L3, L4: a caller presents another request's lineage value at its arrival, of a different shape (L3) or scope
    // (L4): it does not match the call, so the call is an arrival and is served (45: the value accepted, a wrong
    // standing refusal).
    {
        Spec b = adm(1, 0);
        b.borrow = 1;
        v.push_back({world("L3 a lineage presented across a different shape", adm(3, 0), b, 2, 4), Form::Fourth, KNever,
                     45});
        b = cre(kR, 1), b.borrow = 1;
        v.push_back({world("L4 a lineage presented across a different scope", cre(kD, 3), b, 2, 4, 4, 4), Form::Fourth,
                     KNever, 45});
    }
    // X1: a device refusal under one root, room from a free under another. A's creation under the resident root is
    // refused by the device while B's range under the derived root holds it; A's gated retry is refused too and
    // answered Wait. B is released: the credit under B's root returns the device to Normal (np::credited, device-wide),
    // and the free's acknowledgement is E2 (the return generation, device-wide), a mark A's value carries; either
    // lets A's next retry make a fresh entry, and A is served.
    v.push_back({world("X1 a device refusal under one root, a free under another", cre(kR, 2), cre(kD, 1), 2, 4, 4, 4),
                 Form::Fourth, KTerminal, -1});
    // X2: the same shapes, the room from a free that carries no credit: the pool's trim of an idle chunk (published
    // once, its credit long given) under the frame root. A's creation is refused by the device, its gated retry too;
    // the trim's free is acknowledged (E2, the device Normal again); B's refusal gates the device again before A's
    // next retry, which must make a fresh entry: E2 is the mark that lets it (46: E2 left out, A held back and answered
    // never though it fits).
    {
        World w = world("X2 a device refusal under one root, a free with no credit under another", cre(kR, 2),
                        adm(3, 0), 2, 4, 4, 4);
        w.idle0 = 1 << 4 | 1;
        v.push_back({w, Form::Fourth, KNever, 46});
    }
    // Y1-Y6: the stall's closure over exact obstacles (ruled), frames under children of the frame root and another
    // loop's frame under another root. Y1, the crossing circle: A waits on the device, B's grow on the frame root's
    // credit that A holds; each obstacle has one waiter of two holders, so the fast path counts holders waiting on
    // anything (53: waiters per obstacle, the circle never judged).
    v.push_back({world("Y1 the crossing circle, the device and the root's credit", plc(1, 1), plc(1, 1, 0, 1), 2, 3),
                 Form::Fourth, KTerminal, 53});
    // Y2: a circle on the frame root's credit beside another loop's frame under the derived root, which holds device
    // memory and never waits (49: one scope for the device, which that frame keeps open: the circle never reported).
    {
        World w =
            world("Y2 a circle on the root's credit beside another root's loop", plc(1, 1, 1), plc(1, 1, 1), 4, 2);
        w.fh = 1, w.fhNode = kD;
        v.push_back({w, Form::Fourth, KTerminal, 49});
    }
    // Y3: no stall: A waits on device memory that another root's frame holds, B's grow on the credit A holds; that
    // frame's end makes the room (50: a frame's scope its root's, whatever it waits on: AHolderEnds for nothing).
    {
        World w = world("Y3 a device wait beside another root's loop is no stall", plc(1, 1), plc(1, 1, 0, 1), 3, 3);
        w.fh = 1, w.fhNode = kD;
        v.push_back({w, Form::Fourth, KNever, 50});
    }
    // Y4: a circle on a child's limit beside another loop's frame under its sibling, which the root's scope holds
    // (51: a node's scope taken at its root, the circle never reported).
    {
        Spec a = plc(1, 1, 1), b = plc(1, 1, 1);
        a.root = b.root = kC1;
        World w = world("Y4 a circle on a child's limit beside a loop under its sibling", a, b, 8, 8);
        w.L[kC1] = 2, w.L[kC2] = 2, w.fh = 1, w.fhNode = kC2;
        v.push_back({w, Form::Fourth, KTerminal, 51});
    }
    // Y5: two frames, each waiting on its own child's limit where a persistent range holds the rest: neither is linked
    // to the other, so no stall (52: the remainder counted as one group: AHolderEnds for nothing).
    {
        Spec a = plc(1, 1, 1), b = plc(1, 1, 1);
        a.root = kC1, b.root = kC2;
        World w = world("Y5 two frames each waiting alone under its own child", a, b, 8, 8);
        w.L[kC1] = 2, w.L[kC2] = 2, w.holder = 1, w.holderRoot = kC1, w.holder2 = 1, w.holder2Root = kC2;
        v.push_back({w, Form::Fourth, KNever, 52});
    }
    // Y6: a growth circle across two nodes: A's grow is refused by the root's limit, B's by the child's and the
    // root's, each holding where the other is refused; the circle rule reads the same group (44: a second refusal
    // while the first frame still holds memory). A grow charges a chain and makes nothing, so no grow waits on the
    // device: the crossing is between nodes.
    {
        Spec a = plc(1, 1, 0, 1), b = plc(1, 2, 0, 1);
        a.root = b.root = kC1;
        World w = world("Y6 a growth circle across a child's limit and its root's", a, b, 8, 3);
        w.L[kC1] = 3, w.holder = 1, w.holderRoot = kF;
        v.push_back({w, Form::Fourth, KNever, 44});
    }
    // Y7: two frames under a child wait on the device beside another loop's frame (outside the device's scope, not the
    // child's); a cut of the child's limit leaves neither's extra credit room there, closing a stall at the cut. The
    // cut moves the local generation of every frame under the child (limitLowered), which their tickets sample: both
    // are woken, and their retries' own answers report the stall (19 tried: green; without the generation's move,
    // only the cut's own judgement would reach them).
    {
        Spec a = plc(1, 1, 1), b = plc(1, 1, 1);
        a.root = b.root = kC1;
        World w = world("Y7 a cut on a child's limit closes a stall among device waiters", a, b, 3, 8);
        w.L[kC1] = 3, w.fh = 1, w.fhNode = kD, w.cut = 1, w.cutRoot = kC1;
        v.push_back({w, Form::Fourth, KTerminal, -1});
    }
    // Y8 (after the medium read's): A's and B's growths of 1 under their child (limit 3) wait on the frame root (3),
    // which another loop's frame under the sibling fills and keeps open. The child's cut to 2 refuses both there too, a
    // scope only they hold: a circle the cut closes. Each growth here came from its deficit's Frame ticket, which the
    // cut wakes (its frame's room changed), so its retry's own answer reaches it even with the cut unjudged (19: green).
    // A growth registered by a direct grow holds no ticket: production's cut judges that one at once.
    {
        Spec a = plc(1, 1, 0, 1), b = plc(1, 1, 0, 1);
        a.root = b.root = kC1;
        World w = world("Y8 a cut on a child's limit closes a growth circle", a, b, 8, 3);
        w.L[kC1] = 3, w.L[kC2] = 2, w.fh = 1, w.fhNode = kC2, w.cut = 1, w.cutRoot = kC1, w.endOwn = 0;
        v.push_back({w, Form::Fourth, KTerminal, -1});
    }
    // P1: A enters gated (its first driver refusal delivered after a holder's release). Before the claim,
    // B's growth registers, blocked by a range under its child. A leaves its served make unclaimed on Growth.
    // A cut of B's child refuses the growth without E2 or E3. Once A's speculative free is acknowledged the
    // retry has room: 58 keeps its entry as if the device refused it and strands A on a Device ticket.
    {
        Spec b = plc(1, 1, 0, 1);
        b.root = kC1;
        World w = world("P1 an unclaimed gated make behind a growth refused by a cut", plc(1, 1, 1), b, 4, 4);
        w.L[kC1] = 2, w.cut = 1, w.cutRoot = kC1, w.endOwn = 0;
        w.holder = 1, w.holderRoot = kD, w.holder2 = 1, w.holder2Root = kC1;
        v.push_back({w, Form::Fourth, KStrand, 58});
        // P1a: B takes A's last credit instead. At the recheck A gives its loan back and claims the chunk.
        Spec a = plcL(1, 1, 1, 0);
        a.root = kC1;
        World x = world("P1a the recheck gives back a loan and claims the chunk", a, b, 4, 4);
        x.L[kC1] = 3;
        v.push_back({x, Form::Fourth, KStrand, -1});
    }
    // I1: two frames wait on the device beside an idle chunk neither can take: nothing but the idle chunk is outside
    // their set, so no stall; the pressure step returns it, and both are served (54: the idle chunks never returned,
    // the closure still counting them outside: unserved at quiescence).
    {
        World w = world("I1 two frames on the device beside an idle chunk only the pressure step returns", plc(1, 1),
                        plc(1, 1), 3, 8);
        w.idle0 = 2 << 4 | 1;
        v.push_back({w, Form::Fourth, KTerminal, 54});
    }
    // I2: two frames wait at the pool's bound beside an idle chunk too small to cover either's shortfall (the shape of
    // the family's class plc12100+plc12100, with a device large enough that only the pool's bound refuses): no Device
    // ticket, so nothing returns it; their stall is reported, and one end serves the other (55: the pool's idle chunks
    // counted outside, the stall never reported: unserved at quiescence).
    {
        World w = world("I2 two frames at the pool's bound beside an idle chunk too small to cover it", plc(1, 2, 1),
                        plc(1, 2, 1), 8, 3, 2, 2);
        w.idle0 = 1 << 4 | 1;
        v.push_back({w, Form::Fourth, KTerminal, 55});
    }
    // S13: two frames' local deficits in a growth circle (each holds 1 of a frame root of 2 and needs 1 more). A grows
    // and waits; B's deficit is answered and B grows: every frame waits on a growth, so the circle rule refuses the
    // youngest registered growth (B's) and B stops waiting; B's caller ends B, and that end's own pass serves A's
    // growth (no second pass in the refusing hold; the family's plc11011 pair). If A's growth is the only one
    // registered when the circle closes, A's is refused and B's grow is served once A ends. 44: the refused frame still
    // counts as waiting on its growth, and the rule refuses a second growth while the first frame still holds memory.
    v.push_back({world("S13 two deficits in a growth circle", plc(1, 1, 0, 1, 1), plc(1, 1, 0, 1, 1), 2, 2, 2, 2),
                 Form::Fourth, KNever, 44});
    // O1: two growths under the frame root, the older (A's) larger than the credit left and the younger (B's) within
    // it. Production's order holds B's back (serveGrowths and grow: no growth overtakes an older one on a chain meeting
    // its own), and A's needs the credit B's frame holds: a circle through the order. B's growth takes A's refusing
    // node as its obstacle, so the stall is reported, the circle rule refuses the youngest registered growth (B's), and
    // B's end serves A's (57: B's growth has no obstacle, so no stall: unserved at quiescence). With B's grow first, it
    // is served at once.
    v.push_back({world("O1 a younger growth that fits held behind an older one that does not", plc(1, 2, 0, 1),
                       plc(1, 1, 0, 1), 8, 3, 2, 2),
                 Form::Fourth, KTerminal, 57});
    // O2 (the medium read's): A and B each hold 2 under a child of 5. A's grow of 2 does not fit the child and
    // registers; B's placement asks a credit of 1, which fits, but growths first holds it back (Growth). B is served
    // only after A's growth, so A's refusing node (the child) is B's obstacle too: both stay in the closure, the stall
    // is reported, B is told AHolderEnds, and its end serves A's growth (59: B's credit has no obstacle, so no stall).
    {
        Spec a = plc(2, 2, 0, 1), b = plc(2, 1, 1);
        a.root = b.root = kC1;
        World w = world("O2 a placement whose credit fits held behind a growth under their child", a, b, 8, 8);
        w.L[kC1] = 5, w.endOwn = 0;
        v.push_back({w, Form::Fourth, KTerminal, 59});
    }
    // O3: the inherited obstacles lifted from outside the scope, and no growth refused. A's growth under C2 (the oldest)
    // waits on C2, which another loop's frame there keeps open; M's under the root waits behind it (their chains meet
    // at the root), and B's under C1 behind both (it too shares the root). B and M
    // inherit C2, which is not closed, so there is no stall and none is refused; when the other frame ends, A's growth
    // is served, then M's, then B's. 60 (the circle rule without the closure) refuses one: the check of a spurious
    // refusal, which fails as a missed one does.
    {
        Spec a = plc(1, 1, 0, 1), m = plc(1, 1, 0, 1), b = plc(1, 1, 0, 1);
        a.root = kC2, b.root = kC1;
        World w = world("O3 inherited obstacles lifted from outside the scope, none refused", a, m, 8, 8);
        w.o[2] = b, w.L[kC1] = 3, w.L[kC2] = 2, w.fh = 1, w.fhNode = kC2, w.endOwn = 0;
        v.push_back({w, Form::Fourth, KNever, 60});
    }
    // S13': the caller of the refused frame calls again instead of ending it. The others see the rule's next report,
    // not silence: its retry waits on its deficit again, it grows, and the circle rule refuses again (14: no stall
    // detection, and nothing reports the circle).
    {
        World w =
            world("S13' a refused frame's caller calls again", plc(1, 1, 0, 1, 1), plc(1, 1, 0, 1, 1), 2, 2, 2, 2);
        w.carryOn = 1;
        v.push_back({w, Form::Fourth, KTerminal, 14});
    }
    // S12: the frame's own loan holds the device room its chunk needs, a block in it. The refusal answers a wait; its
    // retry meets the standing refusal with nothing outside the frame's own chunk able to come back, and the frame
    // holds its loan: LoansEnd (28: no loan rule; the standing refusal counts the loan as the frame's own and answers
    // never, though a redo without loans fits).
    v.push_back({world("S12 a blocked loan holds the device", plcL(1, 1, 1, 1), Spec{}, 2, 3, 2, 2), Form::Fourth,
                 KNever, 28});
    // S10: two frames waiting on the device beside a resident range that is released: its return wakes them for real
    // room. No Device evidence survives that wake; even counting a woken frame as waiting (36) no longer
    // invents an obstacle. S2w tests the waiting rule where the credit obstacle remains.
    {
        World w = world("S10 a frame woken for room has not retried yet", plc(1, 1), plc(1, 1), 3, 4, 4, 4);
        w.o[2] = cre(kR, 1), w.endOwn = 0;
        v.push_back({w, Form::Fourth, KNever, -1});
    }
    // The trigger edges, each a world where the stall's only judgement is on that edge (every waiter on a Device
    // ticket, which no root mark wakes).
    // E16: a persistent derived range leaves 1 of the device's 4 free, which neither frame's chunk of 2 fits: both are
    // refused, the first in Normal (its recovery completes at once and calls it), then gated without a cohort. The last
    // maker in flight, a resize that creates the product (1, nothing freed), enters the gate between a refusal and its
    // late registration and publishes. A Normal cohort owes its recovery, so its Device tickets no longer
    // supply the obstacles that exposed 24 here. E16c isolates a maker's credit instead.
    {
        Spec c = cre(kR, 1);
        c.rsz = 1;
        World w = world("E16 the last maker's exit closes the stall", plc(1, 2), plc(1, 2), 4, 6, 4, 4);
        w.o[2] = c, w.endOwn = 0, w.holder = 1, w.holderRoot = kD;
        v.push_back({w, Form::Fourth, KTerminal, -1});  // 16 tried: green (the frames' own refusals judge it)
    }
    // E16c: C takes the last credit in its admission's commit. While its make is out, A and B both need
    // that credit. The maker can still release it; 24 ignores that and tells a frame to end.
    {
        World w = world("E16c two credit refusals beside a maker", plc(1, 1, 1), plc(1, 1, 1), 5, 3);
        w.o[2] = adm(1, 0), w.endOwn = 0;
        v.push_back({w, Form::Fourth, KNever, 24});
    }
    // E17: C makes one of two parts; its rollback leaves that speculative free pending. The holder
    // releases and its acknowledgement brings the device back to Normal. A and B both meet C's prefix;
    // it is freed before the last exit. They now fit one at a time. That exit owes both their recovery
    // wake (61: premature AHolderEnds, before the very pass that would deliver it).
    {
        World w = world("E17 a speculative free's completion closes the stall", plc(1, 2), plc(1, 2), 4, 8, 4, 4);
        w.o[2] = adm(1, 1), w.endOwn = 0, w.abandon = 1, w.holder = 1, w.holderRoot = kD;
        v.push_back({w, Form::Fourth, KNever, 61});  // 17 tried: green; 61: a pending recovery ignored
    }
    // E17': as E17's device, an admission of one part that the device refuses outright enters the gate between the
    // frames' refusals and their late registrations: its exit frees nothing and moves nothing they sampled, so only
    // the stall's judgement at the maker's exit reaches them (16: none there).
    {
        World w = world("E17' a maker's exit that frees nothing closes the stall", plc(1, 2), plc(1, 2), 4, 8, 4, 4);
        w.o[2] = adm(2, 0), w.endOwn = 0, w.abandon = 1, w.holder = 1, w.holderRoot = kD;
        v.push_back({w, Form::Fourth, KTerminal, -1});  // 16 tried: green (C's late registration judges it)
    }
    // B3: a claim handed back idle, then trimmed. A's retry makes its chunk and finds its extra credit taken at the
    // recheck (C's admission, from an idle chunk, without the gate): the chunk goes idle still carrying the bit, and
    // the exit retires nothing speculative. B, refused for the room that chunk holds, waits on the device beside a
    // persistent holder (E6 false); the pressure step retires the chunk to a speculative free (no E2).
    {
        for (int lf : {5, 6}) {
            World w = world("B3 a claim handed back idle, then trimmed, L" + std::to_string(lf), plc(1, 1, 1), plc(1, 2), 6, lf, 8, 8);
            w.o[2] = adm(1, 0), w.idle0 = uint8_t(0 << 4 | 1), w.endOwn = 0, w.holder = 1, w.holderRoot = kD;
            v.push_back({w, Form::Fourth, KStrand, -1});
        }
        // The same with the loser outside the pool's bound (a creation under the resident root, the device alone) and
        // the credit taken by a readback top-up of a third frame.
        World x = world("B3' a claim handed back idle, then trimmed, a creation the loser", plc(1, 1, 1), cre(kR, 2), 5, 3, 8, 8);
        x.o[2] = plc(1, 0, 1), x.endOwn = 0, x.holder = 1, x.holderRoot = kD;
        v.push_back({x, Form::Fourth, KStrand, 40});
    }
    // E16'': a frame refused for credit while a maker is in flight. B waits on the device (refused gated, alone in
    // the gate); C, a creation under the resident root, enters the gate; A is refused its extra credit while C is in
    // flight (no stall: a maker). C is refused outright: its exit frees nothing and marks no frame-root mark, so only
    // the judgement at the maker's exit reaches A and B (16: none there).
    {
        World w = world("E16'' a frame refused for credit while a maker is in flight", plc(1, 1, 1), plc(1, 1), 3, 3, 8, 8);
        w.o[2] = cre(kR, 1), w.endOwn = 0, w.holder = 1, w.holderRoot = kD;
        v.push_back({w, Form::Fourth, KTerminal, -1});  // 16 tried: green (C's late registration judges it)
    }
    // E17'': as E16'', C makes a first part and is refused its second: its prefix's free is speculative and pending
    // when A is refused. Its acknowledgement marks A's root but is no E2 for B.
    {
        World w = world("E17'' a speculative free's completion, a frame on credit", plc(1, 1, 1), plc(1, 2), 4, 4, 8, 8);
        w.o[2] = cre(kR, 1, 1), w.endOwn = 0, w.holder = 1, w.holderRoot = kD;
        v.push_back({w, Form::Fourth, KTerminal, -1});  // 17 tried: green (the acknowledgement marks every root)
    }
    // E17s: A and B each hold 1 and wait on the device for 2 more (cap 3), and the readback hold keeps every scope
    // open. C's admission is a gated maker: it makes its first part into the headroom, is refused its second and rolls
    // back, so the part's free is speculative and pending. The hold drops (a judged hold; the pending free keeps the
    // scope open), and the free's acknowledgement then closes it: it is no E2 and no cohort wake, so only the
    // judgement at that completion reaches A and B (17: none). The readback hold plays the medium read's frame on
    // credit under another root, which a three-owner world has no owner left for.
    {
        World w = world("E17s a speculative free's completion closes a stall after a hold's drop", plc(1, 2), plc(1, 2),
                        3, 8, 8, 8);
        w.o[2] = adm(1, 1), w.endOwn = 0, w.rbHold = 1;
        v.push_back({w, Form::Fourth, KTerminal, 17});
    }
    // E18': a readback hold (memory in the scope that is no frame's and does not wait) beside A on credit and B on
    // the device: its drop frees nothing they sample, so only the judgement at the drop reaches them (18: none).
    {
        World w = world("E18' a readback hold dropped beside two waiting frames", plc(1, 1, 1), plc(1, 1), 3, 3, 8, 8);
        w.endOwn = 0, w.holder = 1, w.holderRoot = kD, w.rbHold = 1;
        v.push_back({w, Form::Fourth, KTerminal, 18});
    }
    // E16b: as E16'', C a resize under the resident root that publishes (its life ends there): its publication is the
    // last hold, after A's and B's registrations.
    {
        Spec c = cre(kR, 1);
        c.rsz = 1;
        World w = world("E16b a resize publishes beside a frame on credit", plc(1, 1, 1), plc(1, 2), 4, 4, 8, 8);
        w.o[2] = c, w.endOwn = 0, w.holder = 1, w.holderRoot = kD;
        v.push_back({w, Form::Fourth, KTerminal, 16});
    }
    // Tried for 18 and 19, kept green only: a third frame's release, and a limit raised on another root, with both
    // frames waiting on the device. The release credits the frame root, which calls the frames' Device tokens (E3); the
    // raise changes nothing the stall reads.
    {
        World w = world("E18 tried: a non-waiting frame's release", plc(1, 1), plc(1, 1), 3, 6);
        w.o[2] = adm(1, 0), w.endOwn = 0;
        v.push_back({w, Form::Fourth, KTerminal, -1});
        World r = world("E19 tried: a limit raised on another root", plc(1, 1), plc(1, 1), 2, 4, 2, 2);
        r.cut = 2, r.cutRoot = kR;
        v.push_back({r, Form::Fourth, KTerminal, -1});
    }
    // Record time: a frame's texture placed in an existing arena (no fresh make) refused by the device, beside an
    // admission of two parts. The refusal gates the device with an empty cohort; the admission then enters gated, and
    // the device returns to Normal at E2 or E3. 31: the refusal does not gate.
    {
        Spec r = plc(1, 0);
        r.rec = 1;
        v.push_back({world("R1 a record-time refusal gates the device", r, adm(1, 1), 2, 4), Form::Fourth, KNever, 31});
        // R2: the same refusal exposed: an admission's first part (its speculative prefix) holds the room the texture
        // needs, beside a persistent holder (E6 false); the admission is refused its second part and its rollback's
        // free is speculative (no E2). The refusal must be reached once the prefix drains (39: it is not).
        World r2 = world("R2 an exposed record-time refusal", r, adm(1, 1), 3, 4, 4, 4);
        r2.holder = 1, r2.holderRoot = kD;
        v.push_back({r2, Form::Fourth, KStrand, 39});
    }
    // Two resizes of one product (1 under the resident root): A's refused by the device beside a persistent derived
    // range (A may leave its refusal unregistered), or A's make throws. B waits on the root's marks, which A's exit
    // moves on every exit; 32 drops that mark on the refused or thrown exit.
    {
        Spec a = cre(kR, 1), b = cre(kR, 1);
        a.rsz = b.rsz = 1;
        World w = world("Z1 two resizes, the first refused", a, b, 2, 4, 4, 4);
        w.prod = 1, w.prodRoot = kR, w.holder = 1, w.holderRoot = kD, w.abandon = 1;
        v.push_back({w, Form::Fourth, KTerminal, 32});
        a.thr = 1;
        World t = world("Z2 two resizes, the first throws", a, b, 3, 4, 4, 4);
        t.prod = 1, t.prodRoot = kR;
        v.push_back({t, Form::Fourth, KTerminal, 32});
    }
    // Products' memory. K1: the device has room for A's bytes and not for its class. K2: two textures and one place beside the
    // persistent product; B waits on the device, and A's image goes after A's credit. K3: A's second image is refused
    // for as long as the holder stays, so its call comes to nothing with an image in a place (69: its own undoing calls it again
    // and again); B needs that place and the other. K4: B, of another root, has room once the chunk goes with its last product.
    {
        World w = world("K1 a refused class", classed(cre(kD, 2)), Spec{}, 3, 2);
        w.holder = 1;
        v.push_back({w, Form::Fourth, KStrand, 67});
        w = world("K2 a place clears after its credit", inChunk(cre(kD, 1), true), inChunk(cre(kD, 1), true), 2, 2);
        w.chunk = 2, w.chunkHeld = 1;
        v.push_back({w, Form::Fourth, KStrand, 68});
        w = world("K3 an undone place", inChunk(cre(kD, 1, 1), true), inChunk(cre(kD, 2), true), 4, 2);
        w.chunk = 3, w.chunkHeld = 1, w.holder = 1, w.imageRefused = 1, w.abandon = 1;
        v.push_back({w, Form::Fourth, KCycle, 69});
        v.push_back({w, Form::Fourth, KStrand, 70});
        w = world("K4 a chunk goes with its last product", inChunk(cre(kD, 1), false), cre(kR, 2), 3, 2);
        w.chunk = 2, w.chunkHeld = 1;
        v.push_back({w, Form::Fourth, KTerminal, 71});
    }
    return v;
}

// The family: every unordered pair of the programs (and each alone), each class's worlds over the device's capacity, a
// persistent holder, the frame root's limit, the other roots' limits, a limit cut, an idle chunk and optional tickets.
std::vector<Spec> programs() {
    return {adm(1, 0), adm(2, 0), adm(1, 1), adm(2, 1), adm(1, 2), cre(kR, 1), cre(kD, 1), cre(kR, 1, 1),
            cre(kD, 2), cre(kD, 1, 1), plc(1, 1), plc(1, 1, 1), plc(1, 0, 1), plc(1, 1, 0, 1, 1), plc(2, 1),
            plcL(1, 1, 1, 1),
            plc(1, 2, 1), classed(cre(kD, 1)), inChunk(cre(kD, 1), true)};
}
std::string specName(const Spec& x) {
    char b[48];
    if (x.kind == KNone) return "none";
    if (x.kind == KAdm) std::snprintf(b, sizeof b, "adm%d%d", x.sz[0], x.sz[1]);
    else if (x.kind == KCre) std::snprintf(b, sizeof b, "cre%c%d%d%s%s", "FRD"[x.root], x.sz[0], x.sz[1], x.cls ? "c" : "", x.inp ? "p" : "");
    else std::snprintf(b, sizeof b, "plc%d%d%d%d%d%s", x.frame, x.sz[0], x.extra, x.deficit, x.unwind,
                       x.loan ? ("L" + std::to_string(x.loan) + (x.blocked ? "b" : "")).c_str() : "");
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
int devNeed(const Spec& x) { return x.kind == KPlc ? x.frame + x.loan + x.sz[0] : x.total(); }
int creditOn(const Spec& x, int r) {
    if (x.kind == KNone) return 0;
    if (x.kind == KCre) return x.root == r ? x.total() : 0;
    if (r != kF) return 0;
    return x.kind == KAdm ? x.total() : x.reservation() + x.extra + (x.deficit ? x.sz[0] : 0);
}
// Whether the world starts admissibly: what is held at the start fits the device and the limits.
bool admissible(const World& w) {
    const State s = initial(w);
    for (int n = 0; n < kNodes; ++n)
        if (s.used[n] > w.L[n]) return false;
    return s.phys <= w.cap && s.held <= w.L[kF];
}
int poolOn(const Spec& x) { return x.kind == KAdm ? x.total() : x.kind == KPlc ? x.frame + x.loan + x.sz[0] : 0; }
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
        const int inUse = a.inp || b.inp ? 2 : 0;  // the products' chunk, half of it a persistent one's
        std::set<int> caps;
        for (int cap : {big - 1, big, sum - 1, sum})
            if (cap >= 0) caps.insert(cap + h + inUse);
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
                                        const int mine = (h && w.holderRoot == r ? h : 0) + (r == kD ? inUse / 2 : 0);
                                        const int need = creditOn(a, r) + creditOn(b, r) + mine;
                                        const int one = std::max(creditOn(a, r), creditOn(b, r)) + mine;
                                        w.L[r] = uint8_t(std::max(2, tight ? one : need));
                                    }
                                    w.chunk = uint8_t(inUse), w.chunkHeld = uint8_t(inUse / 2);
                                    if (cut && w.L[cr] < 2) continue;
                                    w.cut = uint8_t(cut), w.cutRoot = uint8_t(cr);
                                    w.idle0 = uint8_t(idle ? (0 << 4 | 1) : 0), w.abandon = uint8_t(abandon);
                                    if (admissible(w)) out.push_back(w);
                                }
    }
    return out;
}


// ---- The probe (ruled permanent): seeded random worlds of three owners, the check for the multi-owner interleavings
// the hand-built worlds and the pair family do not enumerate (P1 was found this way). Two frames of eight programs,
// under the frame root or one or two of its children; a third owner of ten (none, admissions, creations, a resize, a
// third frame, a record-time placement); the device, the limits, another loop's frame, a persistent holder, a readback
// hold, an idle chunk and a cut (of a root or a child) drawn at random. A seed gives the same worlds on every host
// (std::mt19937_64 is specified). A world past the idle or free slots the state keeps, or past kProbeBound states, is
// skipped, counted and printed by reason; a unit with more than a third skipped is a smaller probe, and the stamp says
// so. It runs with the family (its units, kProbeUnits seeds from kProbeSeed0, kProbeWorlds worlds each, at most
// kProbeSlots at once: sized for an engineering host's memory) and alone (PALLADION_ROOM_MODEL=probe, or
// probe:<seed>:<count>), under a mutation too.
constexpr uint64_t kProbeSeed0 = 1;
constexpr int kProbeUnits = 12, kProbeWorlds = 250, kProbeSlots = 6;
constexpr size_t kProbeBound = 3000000;
std::vector<World> probeWorlds(uint64_t seed, size_t count) {
    std::mt19937_64 rng(seed);
    auto pick = [&](int n) { return int(rng() % uint64_t(n)); };
    const std::vector<Spec> frames = {plc(1, 1), plc(1, 2), plc(1, 1, 1), plc(1, 2, 1), plc(1, 1, 0, 1),
                                      plcL(1, 1, 1, 0), plcL(1, 1, 1, 1), plc(2, 1)};
    std::vector<Spec> thirds = {Spec{}, adm(1, 1), adm(1, 0), adm(2, 0), cre(kR, 1), cre(kD, 1), plc(1, 1), plc(1, 1, 1)};
    {
        Spec r = cre(kR, 1);
        r.rsz = 1;
        thirds.push_back(r);
        Spec t = plc(1, 0);
        t.rec = 1;
        thirds.push_back(t);
    }
    std::vector<World> out;
    for (size_t tries = 0; out.size() < count && tries < count * 50; ++tries) {
        World w;
        w.name = "probe seed " + std::to_string(seed) + " #" + std::to_string(out.size());
        w.o[0] = frames[pick(int(frames.size()))], w.o[1] = frames[pick(int(frames.size()))];
        w.o[2] = thirds[pick(int(thirds.size()))];
        const int roots = pick(3);  // 0 both under F, 1 both under C1, 2 C1 and C2
        if (roots) w.o[0].root = kC1, w.o[1].root = roots == 1 ? kC1 : kC2;
        if (w.o[2].kind == KPlc && roots && pick(2)) w.o[2].root = kC1;
        int dev = 0, cred = 0;
        for (const Spec& x : w.o) dev += devNeed(x), cred += creditOn(x, kF);
        w.fh = uint8_t(pick(2)), w.fhNode = uint8_t(roots == 2 && pick(2) ? kC2 : kD);
        w.holder = uint8_t(pick(3) == 0), w.holderRoot = kD;
        w.rbHold = uint8_t(pick(4) == 0);
        // One draw per statement, or comma-sequenced: an operator's operands are unsequenced, so two draws in one
        // expression could take the engine's outputs in either order on another compiler.
        w.idle0 = 0;
        if (pick(3) == 0) {
            const int kind = pick(2);
            const int size = 1 + pick(2);
            w.idle0 = uint8_t(kind << 4 | size);
        }
        w.cap = uint8_t(std::max(1, dev - 2 + pick(4) + w.fh + w.holder));
        const int lf = pick(3);
        const int roomy = pick(4) == 0 ? 4 : 0;
        w.L[kF] = uint8_t(std::max(2, cred - 1 + lf + roomy));
        w.L[kR] = uint8_t(2 + pick(3)), w.L[kD] = uint8_t(2 + pick(3) + w.holder + (w.fhNode == kD ? w.fh : 0));
        if (roots) w.L[kC1] = uint8_t(1 + pick(4)), w.L[kC2] = uint8_t(1 + pick(4));
        const int c = pick(5);
        if (c) {
            w.cut = uint8_t(1 + (c % 2));
            const int r = pick(3);
            w.cutRoot = uint8_t(r == 0 ? kF : r == 1 && roots ? kC1 : w.o[2].kind == KCre ? w.o[2].root : kF);
            if (w.L[w.cutRoot] < 2) continue;
        }
        w.endOwn = uint8_t(pick(4) != 0);
        w.abandon = uint8_t((w.o[2].kind == KAdm || w.o[2].kind == KCre) && pick(2));
        if (!admissible(w)) continue;
        out.push_back(w);
    }
    return out;
}
// ---- Running it.
struct ClassResult {
    std::string name;
    uint64_t worlds = 0, states = 0, transitions = 0, quiescent = 0, sleepers = 0, publications = 0, maxStates = 0;
    uint64_t maxEntries = 0;
    uint64_t skipBound = 0, skipSlots = 0;  // the probe's skipped worlds: past kProbeBound states, past the slots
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
// A probe unit: its seed's worlds in turn, at most kProbeSlots units at once (each world's graph is held whole).
ClassResult runProbe(uint64_t seed, size_t count) {
    static std::mutex m;
    static std::condition_variable cv;
    static int running = 0;
    {
        std::unique_lock<std::mutex> l(m);
        cv.wait(l, [] { return running < kProbeSlots; });
        ++running;
    }
    gForm = Form::Fourth, gMut = gMutBase, gProbe = true, gBound = kProbeBound;
    ClassResult r;
    r.name = "probe seed " + std::to_string(seed);
    const auto t0 = std::chrono::steady_clock::now();
    for (const World& w : probeWorlds(seed, count)) {
        gOverflow = false;
        const Counts c = explore(w);
        // Skipped only when nothing but a stop failed: the bound's (reported as a cycle failure) or none, past the
        // slots. Any other failure, a genuine cycle included, counts red even in a world that overflowed its slots.
        const bool bound = c.failure[KCycle].find("the model's bound on states") != std::string::npos;
        bool other = false;
        for (int k = 0; k < KKinds; ++k) other |= !c.failure[k].empty() && !(k == KCycle && bound);
        if (!other && (gOverflow || bound)) {
            ++(gOverflow ? r.skipSlots : r.skipBound);
            continue;
        }
        add(r, c);
        if (c.red()) {
            r.failure = c.first();
            break;
        }
    }
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    gProbe = false, gBound = 30000000;
    {
        std::lock_guard<std::mutex> l(m);
        --running;
    }
    cv.notify_one();
    return r;
}
// The named worlds: each green under the fourth form, and red under its named form with its named kind.
ClassResult runNamed(int threads = 1) {
    gForm = Form::Fourth, gMut = gMutBase;
    ClassResult r;
    r.name = "named";
    const auto t0 = std::chrono::steady_clock::now();
    if (gMutBase && threads > 1) {  // a mutation: each named world under it, in parallel; red if any is
        const std::vector<Named> ns = namedWorlds();
        std::vector<Counts> cs(ns.size());
        std::atomic<size_t> next{0};
        std::vector<std::thread> ts;
        for (int t = 0; t < threads; ++t)
            ts.emplace_back([&] {
                gForm = Form::Fourth, gMut = gMutBase;
                for (size_t j; (j = next.fetch_add(1)) < ns.size();) cs[j] = explore(ns[j].w);
            });
        for (auto& t : ts) t.join();
        // A world stopped at the model's bound decides nothing: a red elsewhere names the mutation.
        std::string bound;
        for (size_t j = 0; j < ns.size(); ++j) {
            add(r, cs[j]);
            if (!cs[j].red()) continue;
            const std::string f = cs[j].first();
            if (f.find("the model's bound on states") != std::string::npos) {
                if (bound.empty()) bound = ns[j].w.name;
                continue;
            }
            if (r.failure.empty()) r.failure = ns[j].w.name + " is red under the fourth form: " + f;
        }
        if (r.failure.empty() && !bound.empty())
            r.failure = "undecided: only the model's bound on states was met (" + bound + "), no world red";
        r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        return r;
    }
    for (const Named& n : namedWorlds()) {
        gForm = Form::Fourth;
        const Counts g = explore(n.w);
        add(r, g);
        std::printf("[room-model] named %s: fourth %s, %llu states, %llu transitions, at most %llu gate entries%s%s\n",
                    n.w.name.c_str(), g.red() ? "RED" : "green", (unsigned long long)g.states,
                    (unsigned long long)g.transitions, (unsigned long long)g.maxEntries, g.red() ? ": " : "",
                    g.red() ? g.first().substr(0, 600).c_str() : "");
        std::fflush(stdout);
        if (g.red() && r.failure.empty()) r.failure = n.w.name + " is red under the fourth form: " + g.first();
        if (gMutBase || n.redMut < 0) continue;  // a world kept green only (no red arm)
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
    for (int k = 0; k < kProbeUnits; ++k) {
        const uint64_t seed = kProbeSeed0 + uint64_t(k);
        us.push_back({"probe-" + std::to_string(seed) + ".done", "probe seed " + std::to_string(seed), 1000,
                      [seed] { return runProbe(seed, kProbeWorlds); }});
    }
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
                  "sleepers %llu\npublications %llu\nlargest %llu\nentries %llu\ncpu %.1f\nskipbound %llu\nskipslots %llu\n",
                  digest.c_str(), unit.c_str(), r.failure.empty() ? "green" : "red", (unsigned long long)r.worlds,
                  (unsigned long long)r.states, (unsigned long long)r.transitions, (unsigned long long)r.quiescent,
                  (unsigned long long)r.sleepers, (unsigned long long)r.publications, (unsigned long long)r.maxStates,
                  (unsigned long long)r.maxEntries, r.seconds, (unsigned long long)r.skipBound,
                  (unsigned long long)r.skipSlots);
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
        r.skipBound = n("skipbound"), r.skipSlots = n("skipslots");
        if (u.name == "named") named = r;
        else cls.push_back({u.name, r});
    }
    // The probe's record: its seed window, the worlds run and skipped by reason, and its smaller units.
    uint64_t pWorlds = 0, pBound = 0, pSlots = 0;
    std::string smaller;
    for (const auto& [name, r] : cls) {
        if (name.rfind("probe seed ", 0) != 0) continue;
        pWorlds += r.worlds, pBound += r.skipBound, pSlots += r.skipSlots;
        if (3 * (r.skipBound + r.skipSlots) > r.worlds + r.skipBound + r.skipSlots)
            smaller += (smaller.empty() ? "" : ", ") + name.substr(11);
    }
    const uint64_t pAll = pWorlds + pBound + pSlots;
    size_t nClasses = 0;
    for (const auto& c : cls) nClasses += c.first.rfind("probe seed ", 0) != 0;
    char probe[512];
    std::snprintf(probe, sizeof probe,
                  "probe: seeds %llu-%llu, %d worlds each: %llu run, %llu skipped (%llu past %zu states, %llu past the "
                  "slots), %.1f%% skipped; smaller probes (over a third skipped): %s\n",
                  (unsigned long long)kProbeSeed0, (unsigned long long)(kProbeSeed0 + kProbeUnits - 1), kProbeWorlds,
                  (unsigned long long)pWorlds, (unsigned long long)(pBound + pSlots), (unsigned long long)pBound,
                  kProbeBound, (unsigned long long)pSlots, pAll ? 100.0 * double(pBound + pSlots) / double(pAll) : 0.0,
                  smaller.empty() ? "none" : smaller.c_str());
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
        char tail[200];
        std::snprintf(tail, sizeof tail, " quiescent %llu sleepers %llu publications %llu largest %llu entries %llu cpu %.1f%s\n",
                      (unsigned long long)r.quiescent, (unsigned long long)r.sleepers,
                      (unsigned long long)r.publications, (unsigned long long)r.maxStates,
                      (unsigned long long)r.maxEntries, r.seconds,
                      r.skipBound + r.skipSlots
                          ? (" skipped " + std::to_string(r.skipBound) + " bound " + std::to_string(r.skipSlots) + " slots").c_str()
                          : "");
        lines += line + tail;
    }
    char head[1024];
    std::snprintf(head, sizeof head,
                  "fnv1a64 %s classes %zu worlds %llu states %llu transitions %llu perclass %016llx\n"
                  "named: %llu worlds (fourth and their red forms), %llu states\n"
                  "checks: sound never, gate entries at most k (most seen %llu), quiescent feasibility and terminality, "
                  "acyclic with arrivals, releases, publications, grows and limit changes frozen\n"
                  "cpu-s: classes %.0f, named %.0f; largest world %llu states\n",
                  digest.c_str(), nClasses, (unsigned long long)worlds, (unsigned long long)states,
                  (unsigned long long)transitions, (unsigned long long)perClass, (unsigned long long)named.worlds,
                  (unsigned long long)named.states, (unsigned long long)maxEntries, cpu, named.seconds,
                  (unsigned long long)maxStates);
    const std::string text = head + std::string(probe) + lines;
    if (!writeWhole(dir + "/need_model.stamp", text))
        return *refused = "cannot write " + dir + "/need_model.stamp", std::string();
    return text;
}
}  // namespace roommodel
}  // namespace
// PALLADION_ROOM_MODEL: "gate" (the default: the named worlds, green under the fourth form and red under their named
// forms, and the gate's classes), "smoke" (B1 alone), "named" (the named worlds alone), "family" (every unit not yet
// marked in PALLADION_ROOM_MODEL_DIR at these sources' digest), "stamp" (the stamp from that directory's markers),
// "sample:<n>" (every n-th class, with its time and size: the family's cost), "probe" (the probe's seed window) or
// "probe:<seed>:<count>"; PALLADION_ROOM_MODEL_MUT: a mutation
// of the fourth form, expected red on the chosen worlds; PALLADION_ROOM_MODEL_THREADS: the threads (8).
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
        results.push_back(runNamed(threads));
    } else if (mode.rfind("world:", 0) == 0) {  // one named world under the fourth form (and the mutation), whole
        for (const Named& n : namedWorlds())
            if (n.w.name.rfind(mode.substr(6), 0) == 0) {
                const Counts c = explore(n.w);
                ClassResult r;
                r.name = n.w.name;
                add(r, c);
                for (int k = 0; k < KKinds; ++k)
                    if (!c.failure[k].empty()) std::printf("[room-model] %s: %s: %s\n", n.w.name.c_str(), kindName(k), c.failure[k].c_str());
                r.failure = c.first();
                results.push_back(r);
            }
    } else if (mode == "probe" || mode.rfind("probe:", 0) == 0) {  // the window, or probe:<seed>:<count>
        std::vector<std::pair<uint64_t, size_t>> seeds;
        if (mode == "probe") {
            for (int k = 0; k < kProbeUnits; ++k) seeds.push_back({kProbeSeed0 + uint64_t(k), size_t(kProbeWorlds)});
        } else {
            const char* at = mode.c_str() + 6;
            const char* colon = std::strchr(at, ':');
            seeds.push_back({std::strtoull(at, nullptr, 10), colon ? std::strtoul(colon + 1, nullptr, 10) : size_t(kProbeWorlds)});
        }
        parallel(seeds.size(), [&](size_t j) {
            ClassResult r = runProbe(seeds[j].first, seeds[j].second);
            r.name += " (skipped " + std::to_string(r.skipBound) + " past the bound, " + std::to_string(r.skipSlots) +
                      " past the slots)";
            return r;
        });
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
