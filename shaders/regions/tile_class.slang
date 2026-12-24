// What a tile of a blurred frame is drawn by, decided from what is known of it before its picture is drawn. Only numbers go
// in, so that a test compiles this very text for a processor (cpp/render/view3d/tests/tile_class_test.cpp).
//
// The kinds of tile. One view of the frame, at some instant of the shutter, is enough for the first three.
static const uint STILL = 0u;        // nothing it shows moves: the view's samples as they are
static const uint ALONG = 1u;        // all it shows moves as one: the view read along that one way
static const uint ALONG_GLASS = 2u;  // the same with something transparent, which moves so too
static const uint GENERAL = 3u;      // things that move apart: at each moment what is seen is searched for
static const uint GLASS = 4u;        // the same with something transparent, or that stands still in front of it
// Only where a second view is drawn, at another instant, for the tiles that the last two are:
static const uint PLAIN = 5u;        // in each of two views all of it moves as one, by itself and wherever its reads go
static const uint kKinds = 6u;

// A tile's word: the instants of each view in the first two bytes; for each view that its solid light moves as one (1) and
// that its transparent light does (2), from bit 16; what follows here; and its kind.
static const uint kSees = 1u << 20u;      // something transparent reaches it within the shutter
static const uint kOne = 1u << 21u;       // the first view is enough, and all of it moves as one
static const uint kHeld = 1u << 22u;      // the first view is enough, and nothing of it moves
static const uint kSecond = 1u << 23u;    // the second view is drawn there, since some tile reads it
static const uint kKindAt = 24u;          // four bits
static const uint kFinished = 1u << 28u;  // some ALONG_GLASS tile reads it: its finished pixels are stored
static const uint kOpened = 1u << 31u;    // what lies under the nearest surfaces is drawn there
uint kindIn(uint word) { return word >> kKindAt & 0xfu; }

// px that a thing may move over the whole shutter in a tile that is copied, and px between two motions that count as one.
static const float kHolds = 0.125, kAlike = 1.0;
// Whether one view is enough for a tile: kHeld, kOne or 0. Of all that its reads meet in it at every moment of the shutter:
// the longest motion and how far two of them are apart, px over all of it; and whether a read goes past the view's edge.
uint enoughIn(float longest, float apart, bool leaves) {
    if (longest < kHolds) return kHeld;
    return !leaves && apart < kAlike ? kOne : 0u;
}
// The kind of a tile by its word so far. Asked only where one view is not enough: that nothing moves after all, and, with a
// second view, that each has one motion there, whose reads stay inside it.
uint kindOf(uint word, bool still, bool alike) {
    const bool sees = (word & kSees) != 0u;
    if ((word & kHeld) != 0u) return STILL;
    if ((word & kOne) != 0u) return sees ? ALONG_GLASS : ALONG;
    if (still && !sees) return STILL;
    return alike ? PLAIN : sees ? GLASS : GENERAL;
}
// Its list, and so its kernel: the kinds once more for the tiles that no overlay has anything in at any moment. A kernel that
// merely contains the code for an overlay takes 1.4 to 1.9 times as long (L4) where there is none.
static const uint kTileLists = 12u;  // 2 kKinds
uint listOf(uint kind, bool bare) { return bare ? kKinds + kind : kind; }
