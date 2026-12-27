// Which frames of a finished video stand alone, and whose they are (cpp/daemon/lint, alone.h).
#pragma once

#include <string>
#include <vector>

#include "chunks.h"
#include "palladion/daemon/cli/client.h"
#include "palladion/daemon/cli/film.h"
#include "palladion/daemon/lint/alone.h"
#include "palladion/media/video.h"

namespace palladion::daemon::cli {

/// From what is kept beside its chunks; those that nothing is kept of (another renderer's, the lossless sink's) are not
/// judged. `pictures`: of the film's parts, in order. It asks nobody.
std::vector<lint::Alone> alone_in(const Film& film, const std::vector<Picture>& pictures);

/// What the daemon finds of them in the scenes that show them, as diagnostics (JSON objects). `one`: the film is one scene,
/// whose frames are the video's. `rate`: the video's.
std::vector<std::string> whose_alone(Client& client, const Film& film, bool one, media::Rate rate, const std::vector<lint::Alone>& alone);

}  // namespace palladion::daemon::cli
