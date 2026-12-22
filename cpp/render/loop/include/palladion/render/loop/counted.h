// A container that counts the entries every walk over it steps past. A sequence's access by index counts too, since a
// walk may be written so; a map's lookup does not. The core keeps in these what it holds of its past (its jobs, streams,
// attempts' records, claims, ranges), which only grows, or shrinks later than the work it is about ends: a step must
// reach those by key and never by a walk. The tests hold the count flat from a short job to a long one, whoever wrote
// the walk, on any host.
#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <type_traits>
#include <utility>

namespace palladion::render::loop {

template <class C, class = void>
struct KeyOf {
  using type = typename C::size_type;
};
template <class C>
struct KeyOf<C, std::void_t<typename C::key_type>> {
  using type = typename C::key_type;
};

template <class C>
class Counted {
  using Key = typename KeyOf<C>::type;
  template <class It>
  class Walk {
   public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename std::iterator_traits<It>::value_type;
    using difference_type = typename std::iterator_traits<It>::difference_type;
    using reference = typename std::iterator_traits<It>::reference;
    using pointer = typename std::iterator_traits<It>::pointer;

    Walk() = default;
    Walk(It at, std::uint64_t* visited) : at_(at), visited_(visited) {}
    template <class Other>
      requires std::convertible_to<Other, It>
    Walk(const Walk<Other>& o) : at_(o.at_), visited_(o.visited_) {}
    reference operator*() const { return *at_; }
    pointer operator->() const { return std::to_address(at_); }
    Walk& operator++() {
      ++*visited_;
      ++at_;
      return *this;
    }
    Walk operator++(int) {
      Walk was = *this;
      ++*this;
      return was;
    }
    friend bool operator==(const Walk& a, const Walk& b) { return a.at_ == b.at_; }

   private:
    friend class Counted;
    template <class>
    friend class Walk;
    It at_{};
    std::uint64_t* visited_ = nullptr;
  };

 public:
  using value_type = typename C::value_type;
  using iterator = Walk<typename C::iterator>;
  using const_iterator = Walk<typename C::const_iterator>;

  iterator begin() { return {c_.begin(), &visited_}; }
  iterator end() { return {c_.end(), &visited_}; }
  const_iterator begin() const { return {c_.begin(), &visited_}; }
  const_iterator end() const { return {c_.end(), &visited_}; }
  std::size_t size() const { return c_.size(); }
  bool empty() const { return c_.empty(); }

  template <class K = Key>
  iterator find(const K& k) { return {c_.find(k), &visited_}; }
  template <class K = Key>
  const_iterator find(const K& k) const { return {c_.find(k), &visited_}; }
  template <class K = Key>
  std::size_t count(const K& k) const { return c_.count(k); }
  template <class K = Key>
  bool contains(const K& k) const { return c_.contains(k); }
  template <class K = Key>
  auto& at(const K& k) { return c_.at(k); }
  template <class K = Key>
  const auto& at(const K& k) const { return c_.at(k); }
  template <class K = Key>
  auto& operator[](const K& k) {
    if constexpr (!requires { typename C::key_type; }) ++visited_;
    return c_[k];
  }
  template <class K = Key>
  const auto& operator[](const K& k) const {
    if constexpr (!requires { typename C::key_type; }) ++visited_;
    return c_[k];
  }
  template <class... A>
  auto try_emplace(A&&... a) {
    auto [it, fresh] = c_.try_emplace(std::forward<A>(a)...);
    return std::pair{iterator{it, &visited_}, fresh};
  }
  void erase(iterator it) { c_.erase(it.at_); }
  template <class K = Key>
  std::size_t erase(const K& k) { return c_.erase(k); }
  void push_back(value_type v) { c_.push_back(std::move(v)); }
  void resize(std::size_t n) { c_.resize(n); }

  std::uint64_t visited() const { return visited_; }
  const C& uncounted() const { return c_; }  // for what reads the counts

 private:
  C c_;
  mutable std::uint64_t visited_ = 0;  // copied with it: a copy's count goes on from the original's
};

}  // namespace palladion::render::loop
