// Per-invocation CPU preparation scratch, not part of a frame or a recording.
#pragma once

namespace palladion::render {
namespace tier0 { class StripBuilder; }
namespace view3d { class ShapeCache; }
namespace coverage2d { class CpuExecutor; }

namespace regions {

// Stack scope on the executing worker, around frame preparation, including
// graph instantiation and retry. The worker owns all three; any may be
// absent. Do not carry a scope or a lease across a thread switch.
class WorkerScope final {
 public:
  WorkerScope(tier0::StripBuilder* strips, view3d::ShapeCache* shapes,
              coverage2d::CpuExecutor* coverage = nullptr) noexcept
      : strips_(strips), shapes_(shapes), coverage_(coverage), previous_(current_) { current_ = this; }
  ~WorkerScope() { current_ = previous_; }
  WorkerScope(const WorkerScope&) = delete;
  WorkerScope& operator=(const WorkerScope&) = delete;

 private:
  friend class WorkerLease;
  inline static thread_local const WorkerScope* current_ = nullptr;
  tier0::StripBuilder* strips_;
  view3d::ShapeCache* shapes_;
  coverage2d::CpuExecutor* coverage_;
  const WorkerScope* previous_;
};

// Acquire inside the producer's preparation call. No scope or reentry:
// use fresh scratch. Publish only owned data; neither a pointer nor a span
// into a builder may escape the lease.
class WorkerLease final {
 public:
  WorkerLease() noexcept : scope_(busy_ ? nullptr : WorkerScope::current_) {
    if (scope_) busy_ = true;
  }
  ~WorkerLease() { if (scope_) busy_ = false; }
  WorkerLease(const WorkerLease&) = delete;
  WorkerLease& operator=(const WorkerLease&) = delete;

  tier0::StripBuilder* strips() const { return scope_ ? scope_->strips_ : nullptr; }
  view3d::ShapeCache* shapes() const { return scope_ ? scope_->shapes_ : nullptr; }
  coverage2d::CpuExecutor* coverage() const { return scope_ ? scope_->coverage_ : nullptr; }

 private:
  inline static thread_local bool busy_ = false;
  const WorkerScope* scope_;
};

}  // namespace regions
}  // namespace palladion::render
