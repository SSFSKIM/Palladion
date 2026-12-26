// How a renderer gets the content that a frame's description names by hash: the bytes of the package's resources, which
// stay as long as the function does, and pictures that lie in no resource and are made when they are wanted (footage).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::ir {

/// Pictures by name, each made when it is asked for. Thread-safe: a renderer asks on several threads at once, mostly for
/// neighbours, and out of their order.
class PictureSource {
 public:
  virtual ~PictureSource() = default;
  struct Extent {
    std::uint32_t width = 0, height = 0;
    bool opaque = true;
  };
  /// Known without making it; none where `name` is no picture of this source.
  virtual std::optional<Extent> extent(const Hash& name) const = 0;
  /// Its pixels as an ImageData has them (resources.fbs): rows from the top, sRGB-encoded with straight alpha, 8 bits each.
  /// Throws std::runtime_error, saying what could not be read.
  virtual std::shared_ptr<const std::vector<std::uint8_t>> pixels(const Hash& name) const = 0;
};

class ResourceFn {
 public:
  using Bytes = std::span<const std::uint8_t>;
  ResourceFn() = default;
  ResourceFn(std::nullptr_t) {}
  template <class F>
    requires(!std::is_same_v<std::remove_cvref_t<F>, ResourceFn> && std::is_invocable_r_v<Bytes, F&, const Hash&>)
  ResourceFn(F&& bytes, std::shared_ptr<const PictureSource> pictures = nullptr) : bytes_(std::forward<F>(bytes)), pictures_(std::move(pictures)) {}

  Bytes operator()(const Hash& id) const { return bytes_(id); }
  explicit operator bool() const { return bool(bytes_); }
  /// The same pictures beside bytes that `bytes` looks up: for whoever hands on more resources than it was given.
  template <class F>
  ResourceFn with_bytes(F&& bytes) const { return {std::forward<F>(bytes), pictures_}; }
  /// As a plain function it would lose its pictures, so it becomes one only for whoever asks for the bytes alone.
  using Plain = std::function<Bytes(const Hash&)>;
  const Plain& bytes() const { return bytes_; }
  operator Plain() & = delete;
  operator Plain() const& = delete;
  operator Plain() && = delete;
  operator Plain() const&& = delete;
  /// The picture's size where `id` is one that is made.
  std::optional<PictureSource::Extent> made(const Hash& id) const { return pictures_ ? pictures_->extent(id) : std::nullopt; }
  std::shared_ptr<const std::vector<std::uint8_t>> pixels(const Hash& id) const { return pictures_->pixels(id); }

 private:
  Plain bytes_;
  std::shared_ptr<const PictureSource> pictures_;
};

}  // namespace palladion::ir
