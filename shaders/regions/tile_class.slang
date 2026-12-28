// What a tile of a blurred frame is drawn by, decided from what is known of it before its picture is drawn. Only numbers go
// in, so that a test compiles this very text for a processor (cpp/render/view3d/tests/tile_class_test.cpp).
//
// The kinds of tile. Where light can change without motion, even a STILL tile can read both views.
static const uint STILL = 0u;        // nothing it shows moves: the view's samples as they are
static const uint ALONG = 1u;        // all it shows moves as one: the view read along that one way
static const uint ALONG_GLASS = 2u;  // the same with something transparent, which moves so too
static const uint GENERAL = 3u;      // things that move apart: at each moment what is seen is searched for
static const uint GLASS = 4u;        // the same with something transparent, or that stands still in front of it
// Only where a second view is drawn, at another instant, for the tiles that the last two are:
static const uint PLAIN = 5u;        // in each of two views all of it moves as one, by itself and wherever its reads go
// Only where cards are read as pictures, which are in no view (view3d/moment_cards.slang):
static const uint COVERED = 6u;      // nothing but cards is seen
static const uint AMONG_CARDS = 7u;  // something of the views may lie before one of them
static const uint AMONG_STILL = 8u;  // the same where neither they nor the views' things move
static const uint kKinds = 9u;

// A tile's word: the instants of each view in the first two bytes; for each view that its solid light moves as one (1) and
// that its transparent light does (2), from bit 16; what follows here; and its kind.
static const uint kSees = 1u << 20u;      // something transparent reaches it within the shutter
static const uint kOne = 1u << 21u;       // the first view is enough, and all of it moves as one
static const uint kHeld = 1u << 22u;      // the first view is enough, and nothing of it moves
static const uint kSecond = 1u << 23u;    // the second view is drawn there, since some tile reads it
static const uint kKindAt = 24u;          // four bits
static const uint kFinished = 1u << 28u;  // some ALONG_GLASS tile reads it: its finished pixels are stored
static const uint kOverCards = 1u << 29u;  // cards lie over all that the views show there
static const uint kOpened = 1u << 31u;    // what lies under the nearest surfaces is drawn there
uint kindIn(uint word) { return word >> kKindAt & 0xfu; }

// What an eye can't tell, by the picture's shorter side, as px of one that is 1080 high: how far a thing may move over the whole shutter in a tile
// that is copied, and how far two motions may be apart that count as one.
static const float kHolds = 0.125, kAlike = 1.0;
// The longest way over the whole shutter, px of the picture itself, that one read goes along: it takes each column of texels on the way.
static const float kFarthest = 500.0;
// Whether one view is enough for a tile: kHeld, kOne or 0. Of all that its reads meet in it at every moment of the shutter:
// the longest motion and how far two of them are apart, px over all of it; and whether a read goes past the view's edge. `unit`: the
// picture's px in one of those (shutter_push.slang's).
uint enoughIn(float longest, float apart, bool leaves, bool changing = false, float unit = 1.0) {
    // A surface can change its paint or turn towards a lamp without travelling on screen.
    if (changing) return 0u;
    if (longest < kHolds * unit) return kHeld;
    return !leaves && apart < kAlike * unit && longest <= kFarthest ? kOne : 0u;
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
// The same with what the tile has of the cards that are read as pictures: nothing (0), some over all that the views show there
// (1), so many that nothing of that is seen (2), or some that it may lie before (3; 4 where nothing moves there). What lies over a tile at each moment is
// laid on that moment's light, so that one which is else read as a whole along its way is read at moments again.
uint withCards(uint kind, uint cards) {
    if (cards == 2u) return COVERED;
    if (cards == 3u) return AMONG_CARDS;
    if (cards == 4u) return AMONG_STILL;
    if (cards == 0u) return kind;
    return kind == ALONG ? PLAIN : kind == ALONG_GLASS ? GLASS : kind;
}
// The same word in a frame with something in its air, whether what is read has to be seen through that one by one (AIR_EACH, view3d/air_knots.slang). A read along
// the way does so column by column. Not where something transparent moves too, whose pixels are whole: there it is read moment by moment, as close together as for
// the places of a pixel, since a thin thing that is alone in its moment shows as often as it is read.
uint inAir(uint word, bool each) {
    if (!each || kindIn(word) != ALONG_GLASS) return word;
    uint reads = 4u * (word & 0xffu);
    return (word & ~(0xfu << kKindAt | 0xffu)) | GLASS << kKindAt | (reads < 255u ? reads : 255u);
}
// Its list, and so its kernel: the kinds once more for the tiles that no overlay has anything in at any moment. A kernel that
// merely contains the code for an overlay takes 1.4 to 1.9 times as long (L4) where there is none. A tile with cards is never
// one of those (`word` has kOverCards then).
static const uint kTileLists = 18u;  // 2 kKinds
uint listOf(uint word, uint kind, bool bare) { return bare && (word & kOverCards) == 0u && kind < COVERED ? kKinds + kind : kind; }
