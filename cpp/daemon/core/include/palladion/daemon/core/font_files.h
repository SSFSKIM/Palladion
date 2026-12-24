// An author's font files, which a text's `font` names by their SHA-256 (palladion_typeset.h, Fonts). The typesetting
// library reads no file, so what sends it a text gives it the text's files first, from the blob store.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace palladion::daemon {

/// Why a text's font file is not to be had.
struct FontFault {
  enum class Kind { Missing, Mismatch, Unreadable };
  Kind kind;
  std::string message;  // one line, naming the file by its author's name, its digest and the store
};

/// Whether `font` names a file, which the library must have been given.
bool names_font_files(std::string_view font);

/// Gives the library each file that `font` names and it has not been given, from the store at `blobs` (C6's layout:
/// `<root>/sha256/<2 hex>/<64 hex>`), its digest checked. True when it has them all, else `fault` says why not.
/// A process reads a file once.
bool give_font_files(std::string_view font, const std::filesystem::path& blobs, FontFault& fault);

}  // namespace palladion::daemon
