// Something in space that a shader draws: `import palladion.space;`, which brings palladion.shader with it. C12 N6
// (docs/doperpowers/specs/2026-12-25-shader-in-space.md).
//
// An author says what a ray meets: a gas, a fire, the air round a planet, a few waves of light. Camera, solids in front and
// behind, glass, exposure, look, bloom and the shutter are the engine's.
module space;
__exported import palladion.shader;
#include "body.slang"
#include "palladion/light_colour.slang"

// A ray in the thing's own space, whose units are those of its `size`: a place on it is from + s * towards. It may be a
// pixel's, a mirror's or a shadow's, so nothing in it tells of a picture.
public struct Ray {
    public float3 from, towards;   // `towards` has length 1
    public float near, far;        // what is asked for lies between these two distances. `far` may be infinite where the thing has no size: a formula takes it so, and march() to 1000
    public float width, spread;    // how wide a pixel is at the distance s: width + spread * s; both may be 0
    public float opening, sharp;   // and what the lens makes of a point there: opening * abs(1 - s / sharp); 0 for a closed one
    internal float first;          // where in its step a march begins, 0 to 1
    internal float unit;           // the engine's distances to one of these

    public float3 at(float s) { return from + s * towards; }
    public float pixel(float s) { return width + spread * s; }
    public float lens(float s) { return opening * abs(1.0 - s / sharp); }
    public property bool empty { get { return !(near < far); } }

    // The part of it between two distances, in a ball, in a box: to march through what is there and through nothing else. One that
    // misses is `empty`, and a march along it goes nowhere.
    public Ray within(float near, float far) {
        Ray r = this;
        r.near = max(this.near, near), r.far = min(this.far, far);
        return r;
    }
    public Ray inBall(float3 middle, float radius) {
        const float3 to = middle - from;
        const float along = dot(to, towards);
        const float3 aside = to - along * towards;
        const float h2 = radius * radius - dot(aside, aside);
        const float h = sqrt(max(h2, 0.0));
        return h2 > 0.0 ? within(along - h, along + h) : within(1.0, 0.0);
    }
    public Ray inBox(float3 low, float3 high) {
        const float3 d = select(abs(towards) < 1e-20, float3(1e-20), towards);
        const float3 a = (low - from) / d, b = (high - from) / d, lo = min(a, b), hi = max(a, b);
        return within(max(lo.x, max(lo.y, lo.z)), min(hi.x, min(hi.y, hi.z)));
    }
}

// What a stretch of it holds.
public struct Along {
    public float3 light;    // sent towards the eye, in cd/m2, what stands in front of it within the thing counted in; of an unlit
                            // thing the colour that is shown
    public float3 through;  // the share of what lies behind that comes through: 1 for nothing there, 0 for a wall
    public __init(float3 light, float3 through) { this.light = light, this.through = through; }
    public __init() { light = float3(0.0), through = float3(1.0); }
    // This in front of another.
    public Along over(Along behind) { return Along(light + through * behind.light, through * behind.through); }
}

// `seed` is the same for every ray, as everywhere. Asked for two stretches one after another it gives what it gives for both
// at once, a march as nearly as its steps are short.
public interface IAlongRay {
    associatedtype Params;
    static Along eval(Params p, Ray ray, uint seed);
}

// What a march has come to by a distance, for whoever asks what lies before a thing. A solid that stands in a gas is told so from
// the steps of one walk, and no part of it is asked for twice. So are marches one behind another, taken as laid over each other.
static BodyWalk<10> gWalk;
static float gUnit = 1.0, gLight = 1.0, gCover = 1.0;
static bool gTurns = false;  // its colours become light, and are not shown as written
static uint gTold = 0u;    // 0: nobody listens; 1: the walk; 2: whoever asks how it is made (cpp/shaderc, asked_whole)
static uint gMarches = 0u;
static bool gApart = true; // no march began before the one before it had come
static float gAt = 0.0;    // the last told of, and what had been met by then,
static Along gNow = {float3(0.0), float3(1.0)}, gBefore = {float3(0.0), float3(1.0)};  // the marches before this one with it
void tell(float s, float3 light, float3 through) {
    __target_switch {
    case cpp: break;  // a function called from outside has no such variable on a processor
    default:
        if (gTold == 0u) return;
        gAt = s, gNow = gBefore.over(Along(light, through));
        if (gTold == 1u) walkMet(s * gUnit, grownOf(gNow));
    }
}
// Apart, so that an author's code, which has a march in several places, has the walk of it once. A kernel that leaves the walk to another says
// so (cpp/shaderc/src/wrapper.cpp), and then the walk, by far the most of what a march is compiled to, isn't in it.
public extern static const bool kWalksHere = true;
[noinline] void walkMet(float s, float4 grown) {
    if (kWalksHere) gWalk.met(s, grown);
    else gWalk.begin(s + grown.x);
}
float4 grownOf(Along a) { return float4((gTurns ? toLight(a.light) : a.light) * gLight, gCover * (1.0 - coverOf(a.through))); }
float coverOf(float3 through) { return dot(through, float3(0.2126, 0.7152, 0.0722)); }

// A walk along a ray in even steps, through what has no formula of its own:
//
//     March m = march(ray, 96);
//     for (int i = 0; i < 96 && m.goes; ++i) {
//         const float dust = p.gas.at(m.place).x;
//         m.add(dust * p.glow, dust * p.thickness);
//     }
//     return m.along;
//
// Along a ray without an end (of a thing without a size, before the sky) the steps grow with the distance from the eye, a unit of the
// thing's own the first of its measure, and go 1000 of them far: fine at hand and coarse far off, as it is seen. `m.width` grows with
// them, so noise fades there. To go no farther, march through ray.within(ray.near, 60.0), whose steps are even.
//
// What is made of its result afterwards (a fade, half its light) goes for all of its steps alike. Of two marches the second may
// begin where the first ends: `return near.along.over(far.along);`. Of anything else the engine finds out by asking for parts of the
// ray where it is, about 15 times.
public struct March {
    public float3 place;      // the middle of what this step stands for
    public float distance;    // along the ray
    public float width;       // the wider of a pixel, the lens' blur and a step there: detail finer than it should fade
    internal Ray ray;
    internal float pace, begun;  // of even steps their length; of growing ones the share by which a step takes one farther from the eye, below 0
    internal property float step { get { return pace > 0.0 ? pace : -pace * (begun + 1.0); } }
    internal float3 light, through;

    // Whether anything is left to see, and to walk through.
    public property bool goes { get { return begun < ray.far && any(through > 0.002); } }
    // What this step holds, for each unit of the way: the light it sends, and how much it takes of what lies behind, which may
    // differ by colour. Then on to the next.
    [mutating] public void add(float3 light, float3 takes) {
        const float size = min(step, ray.far - begun);
        const float3 thick = max(takes, 0.0) * size, left = exp(-thick);
        // The light of a stretch that dims itself; its series where that is thin.
        this.light += through * light * size * select(thick > 1e-3, (1.0 - left) / max(thick, 1e-3), 1.0 - 0.5 * thick);
        through *= left;
        begun += size;
        tell(begun, this.light, through);
        move();
    }
    [mutating] public void add(float3 light, float takes) { add(light, float3(takes)); }
    // Over so much in which nothing is, one step at the least.
    [mutating] public void skip(float way) {
        begun += max(way, step);
        tell(min(begun, ray.far), light, through);
        move();
    }
    [mutating] internal void move() {
        distance = begun + ray.first * min(step, ray.far - begun);
        place = ray.at(distance);
        width = max(max(ray.pixel(distance), ray.lens(distance)), step);
    }
    // The steps from here on, `steps` of them to the end of the ray: finer where it matters.
    [mutating] public void divide(int steps) {
        const float each = 1.0 / float(max(steps, 1));
        pace = pace > 0.0 ? max((ray.far - begun) * each, 1e-20) : min(1.0 - exp(log((ray.far + 1.0) / (begun + 1.0)) * each), -1e-20);
        move();
    }
    // What it has met.
    public property Along along { get { return Along(light, select(through > 0.002, through, 0.0)); } }
}
static const float kNoEnd = 1e30;
public March march(Ray ray, int steps) {
    March m;
    m.ray = ray, m.begun = ray.near;
    m.light = float3(0.0), m.through = float3(1.0);
    m.pace = ray.far < kNoEnd ? 1.0 : -1.0, m.ray.far = min(ray.far, max(1000.0, 2.0 * ray.near));
    m.distance = m.width = 0.0, m.place = float3(0.0);
    m.divide(steps);
    begin(ray);
    return m;
}
void begin(Ray ray) {
    __target_switch {
    case cpp: break;
    default:
        if (gTold == 0u) return;
        if (gTold == 1u && ray.empty) return;
        ++gMarches;
        if (gMarches > 1u) {
            gApart = gApart && ray.near >= gAt;
            gBefore = gNow, gAt = ray.near;
            if (gTold == 1u) walkMet(ray.near * gUnit, grownOf(gNow));
        } else if (gTold == 1u) gWalk.begin(ray.near * gUnit);
    }
}

// ---- The engine's -------------------------------------------------------------------------------------------------

public Ray rayOf(float3 from, float3 towards, float near, float far, float width, float spread, float opening, float sharp, float first, float unit) {
    Ray r;
    r.from = from, r.towards = towards, r.near = near, r.far = far, r.width = width, r.spread = spread, r.opening = opening, r.sharp = sharp;
    r.first = first, r.unit = unit;
    return r;
}

// What a march tells, by a type that stands for an author's (cpp/shaderc/src/wrapper.cpp, stand_in).
public void toldOf(Ray ray, uint* from) {
    begin(ray);
    tell(asfloat(from[0]), ((float3*)from)[1], ((float3*)from)[2]);
}
// And round the author's code where it is compiled alone: that what its marches tell comes from somewhere, and goes somewhere.
public struct Heard { float unit, light, cover, at; uint turns, told, marches, apart; Along now, before; BodyWalk<10> walk; };
public void hear(Heard* from) {
    gUnit = from.unit, gLight = from.light, gCover = from.cover, gAt = from.at, gTurns = from.turns != 0u, gTold = from.told, gMarches = from.marches, gApart = from.apart != 0u;
    gNow = from.now, gBefore = from.before, gWalk = from.walk;
}
public void heard(Heard* to) {
    to.unit = gUnit, to.light = gLight, to.cover = gCover, to.at = gAt, to.turns = gTurns ? 1u : 0u, to.told = gTold, to.marches = gMarches, to.apart = gApart ? 1u : 0u;
    to.now = gNow, to.before = gBefore, to.walk = gWalk;
}

// What it is along a ray; and, where that is asked, whether marches alone, each behind the one before it, tell where along a ray it is what it is: such a type is asked once.
public Along alongOf<T : IAlongRay>(T.Params p, Ray ray, uint seed, bool asked, out bool once) {
    gTold = asked ? 2u : 0u;
    const Along whole = T.eval(p, ray, seed);
    gTold = 0u;
    once = gMarches > 0u && gApart && !any(isnan(whole.light));  // (it is read, or it would not be worked out)
    return whole;
}
// How a kernel hands on what T draws along a ray, as body.slang has it: how light and cover have grown at eight places. A march
// has told of its steps; what T made of its result since then goes for each of them alike. What is a formula is asked again for
// halves of the ray, where the most of it is.
// `light`: what its light is multiplied by, `turns`: whether that is light in the scene, `cover`: how much of it there is. False: nothing is there, and nothing written.
static const uint kPieces = 8u, kEndAsks = 6u;
struct Piece { float to; Along is; };
public bool drawAlong<T : IAlongRay>(T.Params p, Ray ray, uint seed, float light, bool turns, float cover, float least, float per, uint* record, out float4 end) {
    end = float4(0.0);
    if (ray.empty || !(cover > 0.0)) return false;
    gUnit = ray.unit, gLight = light * cover, gTurns = turns, gCover = cover, gTold = 1u;
    const Along whole = T.eval(p, ray, seed);
    gTold = 0u;
    const BodyRange range = {least, per};
    if (!any(whole.light > 0.0) && all(whole.through >= 1.0)) return false;
    if (gMarches > 0u && gApart && any(grownOf(gNow) > 0.0)) {
        gWalk.ends(grownOf(whole));
        end = gWalk.end(range, record);
        return true;
    }
    // The asking of its parts, all in one loop: each place where a kernel calls the author's code is a copy of that code, which the
    // compiler takes its time for, and here there were eight. First where to stop: a ray without an end stops for this where nearly all of
    // it has been met, in a power of two. Then halves, two askings each.
    float stop = ray.far;
    int few = -11, enough = 30;
    const bool endless = stop > 1e29;
    Piece piece[kPieces];
    [ForceUnroll] for (uint k = 0u; k < kPieces; ++k) piece[k].to = stop, piece[k].is = whole;
    uint which = 0u;
    float low = 0.0, middle = 0.0, high = 0.0;
    [loop] for (uint ask = 0u; ask < kEndAsks + 2u * (kPieces - 1u); ++ask) {
        const bool ends = ask < kEndAsks, front = ((ask - kEndAsks) & 1u) == 0u;
        const uint many = 1u + (ask - kEndAsks) / 2u;
        const int at = (few + enough) / 2;
        float from = ray.near, to = 0.0;
        if (ends) {
            if (!endless || enough - few < 2) continue;
            to = exp2(float(at));
        } else if (front) {
            if (many == 1u && endless) {
                stop = exp2(float(enough));
                [ForceUnroll] for (uint k = 0u; k < kPieces; ++k) piece[k].to = stop;
            }
            // The one with the most in it that is seen, light and cover each as a share of all.
            const float sum = max(whole.light.r + whole.light.g + whole.light.b, 1e-30);
            float most = -1.0, before = ray.near, seen = 1.0;
            [ForceUnroll] for (uint k = 0u; k < kPieces; ++k) {
                const Along a = piece[k].is;
                const float share = seen * max((a.light.r + a.light.g + a.light.b) / sum, 1.0 - coverOf(a.through));
                if (k < many) seen *= coverOf(a.through);
                const bool wide = k < many && piece[k].to - before > 1e-4 * max(abs(before), 1e-6);
                if (wide && share > most) most = share, which = k, low = before, high = piece[k].to;
                before = piece[k].to;
            }
            if (most <= 0.0) break;
            middle = 0.5 * (low + high);
            from = low, to = middle;
        } else {
            from = middle, to = high;
        }
        const Along part = T.eval(p, ray.within(from, to), seed);
        if (ends) {
            const bool most = coverOf(part.through) - coverOf(whole.through) < 0.002 && dot(part.light, float3(1.0)) >= 0.998 * dot(whole.light, float3(1.0));
            if (most) enough = at;
            else few = at;
        } else if (front) {
            [ForceUnroll] for (uint k = kPieces - 1u; k > 0u; --k)
                if (k > which) piece[k] = piece[k - 1u];
            [ForceUnroll] for (uint k = 0u; k < kPieces; ++k)
                if (k == which) piece[k].to = middle, piece[k].is = part;
        } else {
            [ForceUnroll] for (uint k = 1u; k < kPieces; ++k)
                if (k == which + 1u) piece[k].is = part;
        }
    }
    BodyWalk<10> walk;
    walk.begin(ray.near * ray.unit);
    Along sofar = Along();
    float last = ray.near;
    // Unrolled, so that a piece is let go of as it is met: all of them beside all of the walk are more than a thread has registers for.
    [ForceUnroll] for (uint k = 0u; k < kPieces; ++k) {
        if (!(piece[k].to > last)) continue;
        sofar = sofar.over(piece[k].is), last = piece[k].to;
        if (last >= stop) sofar = whole;
        walk.met(last * ray.unit, grownOf(sofar));
    }
    end = walk.end(range, record);
    return true;
}
