// A package's generated clips as whoever draws them needs them (C7 D10; package.fbs GeneratedClip): where each stands, which
// of its frames an output frame shows, and the identity of that picture, all without opening a file; then the colour match,
// which reads the clip's ends.
#pragma once

#include "palladion/ir/footage.h"
#include "palladion/ir/hash.h"
#include "palladion/media/clip.h"
#include "palladion/media/conform.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace palladion::schema {
struct ScenePackage;
}

namespace palladion::media {

struct PlacedClip {
    std::string key;    // the asset's id
    int64_t first = 0;  // the output frame its slot starts at; timing.slot frames of it
    ClipTiming timing;  // of the file that is shown: the interpolated one where there is one
    ClipColour colour;
    uint32_t width = 0, height = 0;  // as its picture lies in the file
    uint8_t turned = 0;              // quarter turns clockwise after which it is upright
    bool uneven = false;             // a frame of `timing` is the file's nearest to its time
    bool alpha = false;              // its own alpha is read, or its matte's
    bool premultiplied = false;      // its colours are multiplied by it
    std::shared_ptr<const PlacedClip> matte;  // the file whose brightness is the alpha; of it only what a file is counts
    std::string blob;             // that file's SHA-256, 64 hex digits
    std::string opening, ending;  // of the pictures its ends were conditioned on; empty for none

    // What output frame `frame` of the scene shows: one of the shown file's frames, or nothing outside the slot.
    std::optional<int64_t> sourceAt(int64_t frame) const;
    // The identity of that picture: the same for equal pixels of one engine, so a run of output frames that show one
    // source frame is a run of equal values. What the match is made from stands in it for the match.
    ir::Hash picture(int64_t source) const;
    ir::Hash name;  // of its pictures together (ir/footage.h FootageClip)
};

// The clips that are bound and take up a frame, in declaration order. The package is a built one (its times solved, its
// clips validated).
std::vector<PlacedClip> placedClips(const schema::ScenePackage&);
// One Footage of it, a generated clip's or a file's, whose slot is then 0.
PlacedClip placedClip(const schema::ScenePackage&, const ir::FootageClip&);

// Which of the file's frames is frame `n` of the clip's.
int64_t fileFrame(const PlacedClip&, const ClipFile&, int64_t n);
// Which frame of a matte's file goes with frame `k` of the file `of`: the nearest in time, each from its own first; a tie to the earlier.
int64_t matteFrame(const ClipFile& matte, const ClipFile& of, int64_t k);

// The clip's file in a blob store (<blobs>/sha256/<2 hex>/<64 hex>), opened and held to what the package says of it.
std::optional<ClipFile> openClip(const PlacedClip&, const std::filesystem::path& blobs, std::string* error);

// The one correction of the whole clip, for toRgb and the GPU's conversion: fitted on its first and last frames against the
// pictures they were conditioned on, those there are. kNoMatch for a clip with neither. A picture of another size is
// scaled to the clip's. Nothing, with the reason, when a file cannot be read.
std::optional<ColourMatch> colourMatch(const PlacedClip&, const ClipFile&, const std::filesystem::path& blobs,
                                       std::string* error);

}  // namespace palladion::media
