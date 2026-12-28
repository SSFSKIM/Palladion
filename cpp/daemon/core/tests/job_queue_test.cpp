// Whose turn it is in palladiond's queue (job_queue.h, Turns): a master's jobs give way to an edit's, and go on. The
// queue and its workers in process, with this test in the server loop's place; as a process it is tested in tests/py/
// (test_daemon.py, and test_lanes.py for the lanes alone).
#include "../src/job_queue.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pd = palladion::daemon;
using namespace std::chrono_literals;

namespace {

constexpr auto kNever = 10min;  // a bound the test must not reach
constexpr auto kLong = 60s;     // for what must happen, on a busy machine

// The queue with its workers, two of them for the processor's lane, and a loop that answers it. A job is a name: it runs
// until the test ends it.
class Queue {
 public:
  explicit Queue(pd::Turns turns) : queue_("build", [this] { woken(); }, 2, turns, [this] { return beside.load(); }) {
    const auto run = [this](const pd::JobRequest& q) { return this->run(q); };
    registry_.add("edit", pd::Replay::Yes, pd::any_payload, run);
    registry_.add("chunk", pd::Replay::Yes, pd::any_payload, run, pd::Calls::No, pd::Patient::Yes);
    registry_.add("film", pd::Replay::Yes, pd::any_payload, run, pd::Calls::No, pd::Patient::BesidePictures);
    registry_.add("text", pd::Replay::Yes, pd::any_payload, run, pd::Calls::No, pd::Patient::No, pd::Lane::Processor);
    registry_.add("picture", pd::Replay::Yes, pd::any_payload, run, pd::Calls::No, pd::Patient::No, pd::Lane::Picture);
    registry_.add("alone", pd::Replay::Yes, pd::any_payload, run, pd::Calls::No, pd::Patient::No, pd::Lane::Alone);
    registry_.add("session", pd::Replay::No, pd::any_payload, [this](const pd::JobRequest& q) {
      begin(name_of(q));
      q.session->call({}, [](const pd::SessionQuery&) { return pd::Bytes{}; });  // parks; the test ends the session
      return pd::JobReply{};
    }, pd::Calls::Yes);
    for (std::size_t i = 0; i < queue_.workers(); ++i) workers_.emplace_back([this, i] { queue_.work(i); });
    loop_ = std::thread([this] { answer(); });
  }

  ~Queue() {
    for (const auto& s : sessions_) s->end("the test is over");
    {
      std::lock_guard lock(m_);
      over_ = true;
    }
    cv_.notify_all();
    while (!queue_.stop(1s)) {}
    for (std::thread& t : workers_) t.join();
    loop_.join();
  }

  // Client `conn` asks for `job`, which the test knows as `name`.
  std::uint32_t ask(std::uint64_t conn, const std::string& job, const std::string& name, bool no_edit = false) {
    pd::QueuedJob q;
    q.no_edit = no_edit, q.conn = conn, q.request = ++request_, q.name = job, q.job = registry_.find(job);
    q.payload.assign(name.begin(), name.end());
    if (job == "session") sessions_.push_back(q.session = std::make_shared<pd::SessionChannel>(conn, q.request, [] {}));
    return queue_.push(std::move(q));
  }
  void end(const std::string& name) {
    {
      std::lock_guard lock(m_);
      ended_[name] = true;
    }
    cv_.notify_all();
  }
  // One that ends by itself.
  void do_at_once(std::uint64_t conn, const std::string& job, const std::string& name) {
    end(name);
    ask(conn, job, name);
    wait_done(name);
  }
  void hang_up(std::uint64_t conn) { queue_.drop(conn); }

  bool started(const std::string& name) {
    std::lock_guard lock(m_);
    return at_.contains(name);
  }
  void wait_started(const std::string& name) {
    std::unique_lock lock(m_);
    ASSERT_TRUE(cv_.wait_for(lock, kLong, [&] { return at_.contains(name); })) << name << " never started";
  }
  void wait_done(const std::string& name) {
    std::unique_lock lock(m_);
    ASSERT_TRUE(cv_.wait_for(lock, kLong, [&] { return done_.contains(name); })) << name << " never ended";
  }
  pd::SteadyClock::time_point started_at(const std::string& name) {
    std::lock_guard lock(m_);
    return at_.at(name);
  }
  // In the order they started.
  std::vector<std::string> order() {
    std::lock_guard lock(m_);
    return order_;
  }
  // Who waits, as the device's running job sees it.
  pd::Waiting waiting() {
    std::lock_guard lock(m_);
    return (*waiting_)();
  }
  pd::JobQueue& queue() { return queue_; }
  std::atomic<pd::Beside> beside{pd::Beside::No};

 private:
  static std::string name_of(const pd::JobRequest& q) { return {q.payload.begin(), q.payload.end()}; }
  void begin(const std::string& name) {
    {
      std::lock_guard lock(m_);
      at_[name] = pd::SteadyClock::now();
      order_.push_back(name);
    }
    cv_.notify_all();
  }
  pd::JobReply run(const pd::JobRequest& q) {
    const std::string name = name_of(q);
    {
      std::lock_guard lock(m_);
      if (q.job != "text" && q.job != "picture") waiting_ = q.waiting;
    }
    begin(name);
    std::unique_lock lock(m_);
    cv_.wait(lock, [&] { return over_ || ended_[name]; });
    pd::JobReply reply;
    reply.payload = pd::Bytes(name.begin(), name.end());
    return reply;
  }
  void woken() {
    {
      std::lock_guard lock(m_);
      events_ = true;
    }
    cv_.notify_all();
  }
  void answer() {
    for (;;) {
      {
        std::unique_lock lock(m_);
        cv_.wait(lock, [&] { return events_ || over_; });
        if (over_ && !events_) return;
        events_ = false;
      }
      for (const pd::JobEvent& e : queue_.take_events()) {
        if (e.started) {
          queue_.announced(e.worker, true);
          continue;
        }
        if (!e.parked) queue_.handed_off(e.worker);
        {
          std::lock_guard lock(m_);
          done_[std::string(e.reply.payload.begin(), e.reply.payload.end())] = true;
        }
        cv_.notify_all();
      }
    }
  }

  std::mutex m_;
  std::condition_variable cv_;
  std::map<std::string, pd::SteadyClock::time_point> at_;
  std::map<std::string, bool> ended_, done_;
  std::vector<std::string> order_;
  const std::function<pd::Waiting()>* waiting_ = nullptr;
  bool over_ = false, events_ = false;
  std::uint64_t request_ = 0;
  std::vector<std::shared_ptr<pd::SessionChannel>> sessions_;
  pd::JobRegistry registry_;
  pd::JobQueue queue_;
  std::vector<std::thread> workers_;
  std::thread loop_;
};

using Order = std::vector<std::string>;
constexpr std::uint64_t kMaster = 1, kEditor = 2, kOther = 3;

TEST(Turns, AnEditGoesBeforeTheChunksThatWait) {
  Queue q({.quiet = 0ms, .grace = 0ms, .bound = kNever});
  q.ask(kMaster, "chunk", "a1");
  q.wait_started("a1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  EXPECT_EQ(q.ask(kOther, "chunk", "b1"), 1u);
  EXPECT_EQ(q.waiting(), pd::Waiting::PatientJob);
  EXPECT_EQ(q.ask(kEditor, "edit", "e1"), 1u) << "the chunk that waits is not ahead of an edit";
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  EXPECT_EQ(q.ask(4, "edit", "f1"), 2u);
  for (const char* n : {"e1", "f1", "b1", "a1"}) q.end(n);
  q.wait_done("b1");
  EXPECT_EQ(q.order(), (Order{"a1", "e1", "f1", "b1"}));
}

// The author's client computes between two requests: a chunk that started then would hold up the second.
TEST(Turns, AChunkWaitsBetweenTwoRequestsOfAnEdit) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.ask(kMaster, "chunk", "a1");
  q.wait_started("a1");
  q.ask(kEditor, "edit", "e1");
  q.end("a1");
  q.wait_done("a1");
  q.end("a2");
  q.ask(kMaster, "chunk", "a2");
  q.end("e1");
  q.wait_done("e1");
  std::this_thread::sleep_for(50ms);  // the client's own work: a2 would have started in it
  q.do_at_once(kEditor, "edit", "e2");
  std::this_thread::sleep_for(50ms);
  EXPECT_EQ(q.order(), (Order{"a1", "e1", "e2"}));
  EXPECT_FALSE(q.queue().idle()) << "a chunk waits";
  q.hang_up(kEditor);
  q.wait_done("a2");
}

// A film's scenes that did not change are built beside its master: the present renderer's, or the loop's, whether pictures
// go beside it or not.
TEST(Turns, AClientThatIsNoEditHoldsNoMasterUp) {
  for (const auto& [master, beside] : {std::pair{"chunk", pd::Beside::No}, {"film", pd::Beside::No}, {"film", pd::Beside::Soon},
                                       {"film", pd::Beside::Now}}) {
    Queue q({.quiet = kNever, .grace = kNever, .bound = kNever, .work = kNever});
    q.beside = beside;
    q.ask(kEditor, "text", "t1", true);
    q.wait_started("t1");
    q.ask(kMaster, master, "a1");
    q.wait_started("a1");
    EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
    q.end("t1");
    q.wait_done("t1");
    q.do_at_once(kMaster, "text", "own");
    q.end("a1");
    q.wait_done("a1");
    q.do_at_once(kMaster, master, "a2");  // between two of its requests
    // Its picture is one that somebody waits for: it goes like any other's.
    q.ask(kMaster, master, "a3");
    q.wait_started("a3");
    q.ask(kEditor, "edit", "sheet", true);
    EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
    q.end("a3"), q.end("sheet");
    q.wait_done("sheet");
    q.hang_up(kEditor);
    q.do_at_once(kMaster, master, "a4");
  }
}

// An edit under way when the master asks for its first chunk is no other than one that comes later.
TEST(Turns, AnEditUnderWayWhenTheMasterComesIsWaitedFor) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.ask(kEditor, "edit", "e1");
  q.wait_started("e1");
  q.end("a1");
  q.ask(kMaster, "chunk", "a1");
  q.end("e1");
  q.wait_done("e1");
  std::this_thread::sleep_for(50ms);
  q.do_at_once(kEditor, "edit", "e2");
  q.hang_up(kEditor);
  q.wait_done("a1");
  EXPECT_EQ(q.order(), (Order{"e1", "e2", "a1"}));
}

// A client that keeps its connection and asks for nothing holds the master up for `quiet`, no longer.
TEST(Turns, AClientThatAsksForNothingIsWaitedForOnlySoLong) {
  Queue q({.quiet = 100ms, .grace = 0ms, .bound = kNever});
  q.ask(kEditor, "edit", "e1");
  q.wait_started("e1");
  q.end("a1");
  q.ask(kMaster, "chunk", "a1");
  const auto ended = pd::SteadyClock::now();
  q.end("e1");
  q.wait_done("a1");
  EXPECT_GE(q.started_at("a1") - ended, 100ms);
}

// The next process of the same preview has not connected yet when the one before it hangs up.
TEST(Turns, AfterAHangUpAShortGrace) {
  Queue q({.quiet = kNever, .grace = 300ms, .bound = kNever});
  q.ask(kEditor, "edit", "e1");
  q.wait_started("e1");
  q.end("a1");
  q.ask(kMaster, "chunk", "a1");
  q.end("e1");
  q.wait_done("e1");
  const auto left = pd::SteadyClock::now();
  q.hang_up(kEditor);
  q.wait_done("a1");
  EXPECT_GE(q.started_at("a1") - left, 300ms);
}

// Editors who never stop: the master still gets a turn each time it has waited for `bound`.
TEST(Turns, AChunkIsNotHeldUpForEver) {
  Queue q({.quiet = kNever, .grace = kNever, .bound = 200ms});
  const auto began = pd::SteadyClock::now();
  q.do_at_once(kMaster, "chunk", "a1");
  const auto owed = pd::SteadyClock::now() - began;  // what a1 waited for a thread, which a2 is still owed
  q.ask(kEditor, "edit", "e1");
  q.wait_started("e1");
  q.end("a2");
  const auto asked = pd::SteadyClock::now();
  q.ask(kMaster, "chunk", "a2");
  std::string running = "e1";
  for (int i = 2; !q.started("a2"); ++i) {  // always one edit behind the running one
    ASSERT_LT(pd::SteadyClock::now() - asked, kLong);
    const std::string next = "e" + std::to_string(i);
    q.ask(kEditor + std::uint64_t(i % 2), "edit", next);
    std::this_thread::sleep_for(10ms);
    q.end(running);
    running = next;
  }
  q.end(running);
  EXPECT_GE(q.started_at("a2") - asked, 200ms - owed);
}

// An editor who never pauses, with work that needs no device: a master's chunks, one after another on one connection,
// have the device about half of the time, and none of them waits longer than `bound`.
TEST(Turns, BesideWorkInTheOtherLaneAMasterHasHalfOfTheDevice) {
  Queue q({.quiet = kNever, .grace = kNever, .bound = 500ms});
  q.do_at_once(kMaster, "chunk", "a0");
  q.do_at_once(kEditor, "text", "t");
  const auto began = pd::SteadyClock::now();
  pd::SteadyClock::duration ran{}, longest{};
  int chunks = 0;
  while (pd::SteadyClock::now() - began < 4s) {
    const std::string name = "a" + std::to_string(++chunks);
    const auto asked = pd::SteadyClock::now();
    q.ask(kMaster, "chunk", name);
    q.wait_started(name);
    longest = std::max(longest, q.started_at(name) - asked);
    while (pd::SteadyClock::now() - q.started_at(name) < 50ms && q.waiting() == pd::Waiting::Nobody)
      std::this_thread::sleep_for(1ms);
    q.end(name);
    q.wait_done(name);
    ran += pd::SteadyClock::now() - q.started_at(name);
  }
  const auto share = std::chrono::duration<double>(ran) / (pd::SteadyClock::now() - began);
  EXPECT_GT(share, 0.35) << chunks << " chunks";
  EXPECT_LT(share, 0.65) << "the editor has the other half";
  EXPECT_LT(longest, 1s);
}

// In that turn a picture still goes before every chunk, and the turn goes on after it.
TEST(Turns, InAMastersTurnAPictureWaitsForOneChunkAndTheTurnGoesOn) {
  Queue q({.quiet = kNever, .grace = kNever, .bound = 2s});
  q.do_at_once(kMaster, "chunk", "a1");
  q.do_at_once(kEditor, "text", "t1");
  q.ask(kMaster, "chunk", "a2");
  q.wait_started("a2");
  q.do_at_once(kEditor, "text", "t2");
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody) << "the turn is the master's: a text needs no device";
  q.ask(kEditor, "edit", "picture");
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  q.ask(kOther, "chunk", "b1");
  q.end("a2");
  q.wait_started("picture");
  q.ask(kMaster, "chunk", "a3");
  for (const char* n : {"b1", "a3"}) q.end(n);
  const auto drawn = pd::SteadyClock::now();
  q.end("picture");
  q.wait_done("a3");
  EXPECT_LT(q.started_at("a3") - drawn, 1s) << "a new wait";
  EXPECT_EQ(q.order(), (Order{"a1", "t1", "a2", "t2", "picture", "b1", "a3"}));
  q.hang_up(kMaster), q.hang_up(kOther);
  q.do_at_once(4, "text", "t3");
  q.ask(5, "chunk", "c1");
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(q.started("c1")) << "a turn ends with the masters it was for";
  q.end("c1");
}

// As long as the masters were held up, and no longer: the chunk that runs then hears of the edits again, and the next
// one waits as before.
TEST(Turns, AMastersTurnEndsWhenItIsPaid) {
  Queue q({.quiet = kNever, .grace = kNever, .bound = 300ms});
  q.do_at_once(kMaster, "chunk", "a1");
  q.do_at_once(kEditor, "text", "t1");
  q.ask(kMaster, "chunk", "a2");
  q.wait_started("a2");
  std::this_thread::sleep_for(310ms);
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  q.end("a2");
  q.wait_done("a2");
  const auto asked = pd::SteadyClock::now();
  q.ask(kMaster, "chunk", "a3");
  q.wait_started("a3");
  EXPECT_GE(q.started_at("a3") - asked, 290ms);
  q.end("a3");
}

// Many short waits hold a master up as one long one does.
TEST(Turns, WhatAMasterIsOwedAddsUpOverItsChunks) {
  Queue q({.quiet = 200ms, .grace = 0ms, .bound = 700ms});
  q.do_at_once(kMaster, "chunk", "a0");
  int rounds = 0;
  for (bool turn = false; !turn; ++rounds) {
    ASSERT_LT(rounds, 20);
    const std::string n = std::to_string(rounds + 1);
    q.do_at_once(kEditor, "text", "t" + n);
    q.ask(kMaster, "chunk", "a" + n);
    q.wait_started("a" + n);
    q.do_at_once(kEditor, "text", "u" + n);
    turn = q.waiting() == pd::Waiting::Nobody;
    q.end("a" + n);
    q.wait_done("a" + n);
  }
  EXPECT_GE(rounds, 3);
}

// Masters that wait for each other are held up by no edit.
TEST(Turns, AWaitForAnotherMastersChunkIsOwedToNobody) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = 300ms});
  q.ask(kMaster, "chunk", "a1");
  q.wait_started("a1");
  q.ask(kOther, "chunk", "b1");
  std::this_thread::sleep_for(400ms);
  q.end("a1");
  q.wait_started("b1");
  q.do_at_once(kEditor, "text", "t1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  q.end("b1");
}

// `scene.py --encode` alone: its build's connection stays open while its master is made.
TEST(Turns, ABuildThatEndedBeforeAnyMasterCameHoldsNoneUp) {
  Queue q({.quiet = kNever, .grace = kNever, .bound = kNever});
  q.do_at_once(kEditor, "edit", "build");
  q.do_at_once(kMaster, "chunk", "a1");
  q.do_at_once(kMaster, "chunk", "a2");
}

// What a master asks for besides its chunks is no edit.
TEST(Turns, AMastersOwnRequestsDoNotHoldItUp) {
  Queue q({.quiet = kNever, .grace = kNever, .bound = kNever});
  q.do_at_once(kMaster, "chunk", "a1");
  q.do_at_once(kMaster, "edit", "its own");
  q.do_at_once(kMaster, "chunk", "a2");
}

// An author's client that hung up while its job ran asks for nothing more.
TEST(Turns, AClientGoneBeforeItsJobEndedHoldsNoneUp) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.do_at_once(kMaster, "chunk", "a1");
  q.ask(kEditor, "edit", "e1");
  q.wait_started("e1");
  q.hang_up(kEditor);
  q.end("e1");
  q.do_at_once(kMaster, "chunk", "a2");
}

// A master whose client hung up hears of it, also where others wait, and leaves.
TEST(Turns, AChunkHearsThatItsOwnClientHungUp) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.ask(kMaster, "chunk", "a1");
  q.wait_started("a1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  q.ask(kEditor, "edit", "e1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  q.hang_up(kMaster);
  EXPECT_EQ(q.waiting(), pd::Waiting::Gone);
  q.end("a1");
  q.wait_started("e1");
  q.end("e1");
}

// A session's client computes for as long as it likes beside the worker, which is free meanwhile.
TEST(Turns, AParkedSessionHoldsAChunkUpOnlyAsAQuietClientDoes) {
  Queue q({.quiet = 100ms, .grace = 0ms, .bound = kNever});
  q.do_at_once(kMaster, "chunk", "a1");
  q.ask(kEditor, "session", "s1");
  q.wait_started("s1");
  q.do_at_once(kMaster, "chunk", "a2");
  EXPECT_GE(q.started_at("a2") - q.started_at("s1"), 100ms);
  EXPECT_EQ(q.queue().parked(), 1u);
}

// The parts of an edit that need no device run beside a chunk. It hears of them, so the device is free for the picture.
TEST(Turns, AnEditInTheOtherLaneKeepsTheDeviceForItsPicture) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever, .work = kNever});
  q.ask(kMaster, "chunk", "a1");
  q.wait_started("a1");
  EXPECT_EQ(q.ask(kEditor, "text", "t1"), 0u);
  q.wait_started("t1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  q.end("a1");
  q.wait_done("a1");
  q.end("a2");
  q.ask(kMaster, "chunk", "a2");
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(q.started("a2")) << "the text is still being measured";
  q.end("t1");
  q.wait_done("t1");
  std::this_thread::sleep_for(50ms);  // the client's own work
  q.do_at_once(kEditor, "edit", "picture");
  q.hang_up(kEditor);
  q.wait_done("a2");
  EXPECT_EQ(q.order(), (Order{"a1", "t1", "picture", "a2"}));
}

TEST(Turns, AChunkHearsOfAnEditThatIsBetweenTwoRequests) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.ask(kMaster, "chunk", "a1");
  q.wait_started("a1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  q.do_at_once(kEditor, "text", "t1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  q.hang_up(kEditor);
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  q.end("a1");
}

// A lint of a whole film, say, takes long and asks for no picture.
TEST(Turns, ALongJobInTheOtherLaneIsNoEdit) {
  Queue q({.quiet = 0ms, .grace = 0ms, .bound = kNever, .work = 200ms});
  q.do_at_once(kMaster, "chunk", "a1");
  q.ask(kEditor, "text", "lint");
  q.wait_started("lint");
  const auto began = q.started_at("lint");
  q.ask(kMaster, "chunk", "a2");
  q.wait_started("a2");
  EXPECT_GE(q.started_at("a2") - began, 150ms);
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  q.end("a2");
  q.end("lint");
}

// An edit's text that waits for the lane's workers is as much of an edit as one that has them.
TEST(Turns, AnEditThatWaitsInTheOtherLaneIsOneToo) {
  Queue q({.quiet = 0ms, .grace = 0ms, .bound = kNever, .work = 200ms});
  q.do_at_once(kMaster, "chunk", "a1");
  q.ask(kOther, "text", "lint");
  q.ask(kOther + 1, "text", "another");
  q.wait_started("lint");
  q.wait_started("another");
  std::this_thread::sleep_for(210ms);
  const auto asked = pd::SteadyClock::now();
  EXPECT_EQ(q.ask(kEditor, "text", "t1"), 2u);
  q.end("a2");
  q.ask(kMaster, "chunk", "a2");
  q.wait_done("a2");
  EXPECT_GE(q.started_at("a2") - asked, 200ms);
  for (const char* n : {"lint", "another", "t1"}) q.end(n);
}

// The moment between two jobs of a lane, when no worker has work, is not the shutdown's.
TEST(Turns, AJobAloneWaitsForWhatIsQueuedBeforeIt) {
  for (int i = 0; i < 40; ++i) {
    Queue q({});
    q.ask(kEditor, "edit", "e1");
    q.wait_started("e1");
    q.end("e2");
    q.ask(kOther, "edit", "e2");
    q.end("down");
    q.ask(4, "alone", "down");
    q.end("e1");
    q.wait_done("down");
    EXPECT_EQ(q.order(), (Order{"e1", "e2", "down"}));
  }
}

// The daemon's shutdown: after what is not patient, before what is.
TEST(Turns, AJobAloneGoesBeforeTheChunksThatWait) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.do_at_once(kMaster, "chunk", "a1");
  q.do_at_once(kEditor, "edit", "e1");
  q.ask(kEditor, "text", "t1");
  q.wait_started("t1");
  q.end("a2");
  q.ask(kMaster, "chunk", "a2");
  EXPECT_EQ(q.ask(kOther, "alone", "down"), 1u);
  q.ask(4, "text", "t2");  // a worker of its lane is free, but it came after
  std::this_thread::sleep_for(50ms);
  EXPECT_EQ(q.order(), (Order{"a1", "e1", "t1"}));
  q.end("t1");
  q.wait_started("down");
  std::this_thread::sleep_for(50ms);
  EXPECT_EQ(q.order(), (Order{"a1", "e1", "t1", "down"}));
  q.end("down");
  q.wait_started("t2");
  q.end("t2");
}

// Beside a master whose renderer draws pictures ahead of its own frames, nobody gives way to anybody but another master.
TEST(Turns, PicturesGoBesideAMasterThatAllowsThem) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.ask(kMaster, "film", "a1");
  q.wait_started("a1");
  EXPECT_EQ(q.ask(kEditor, "picture", "p1"), 1u);  // not yet: it waits as any job of the device's
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(q.started("p1"));
  q.beside = pd::Beside::Now;
  q.wait_started("p1");
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  EXPECT_EQ(q.ask(kOther, "picture", "p2"), 1u);  // one after another among themselves
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  q.end("p1");
  q.wait_started("p2");
  q.ask(4, "film", "b1");
  EXPECT_EQ(q.waiting(), pd::Waiting::PatientJob);
  q.end("a1");
  q.wait_started("b1");  // with an edit under way, and its picture not done
  EXPECT_EQ(q.waiting(), pd::Waiting::Nobody);
  q.beside = pd::Beside::No;  // the next master's renderer lets none beside it
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  q.ask(kEditor, "picture", "p3");
  q.end("p2");
  q.wait_done("p2");
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(q.started("p3"));
  q.end("b1");
  q.wait_started("p3");
  q.end("p3");
  q.wait_done("p3");
  EXPECT_EQ(q.order(), (Order{"a1", "p1", "p2", "b1", "p3"}));
}

// Such a master starts at once, whatever an author does. Any other gives way as ever, and lets no picture beside it.
TEST(Turns, AMasterThatAllowsPicturesWaitsForNoEdit) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.beside = pd::Beside::Now;
  q.ask(kMaster, "film", "a1");
  q.wait_started("a1");
  q.do_at_once(kEditor, "picture", "p1");  // and is in the middle of an edit from here on
  q.beside = pd::Beside::Soon;
  q.end("a1");
  q.wait_done("a1");
  q.ask(kMaster, "film", "a2");
  q.wait_started("a2");
  EXPECT_EQ(q.waiting(), pd::Waiting::Edit);
  EXPECT_EQ(q.ask(kEditor, "picture", "p2"), 1u);
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(q.started("p2"));
  q.ask(kMaster, "film", "a3");
  q.end("a2");
  q.wait_started("p2");  // before a3: it takes the device's own turn
  q.end("p2");
  q.wait_started("a3");
  q.end("a3");
  q.wait_done("a3");
  q.ask(kMaster, "chunk", "a4");
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(q.started("a4"));
  q.do_at_once(6, "film", "a6");  // which does not hold up the one behind it
  EXPECT_FALSE(q.started("a4"));
  q.beside = pd::Beside::No;
  q.ask(5, "film", "a5");
  std::this_thread::sleep_for(50ms);
  EXPECT_FALSE(q.started("a5"));
  q.hang_up(kEditor);
  q.wait_started("a4");
  q.end("a4");
  q.wait_started("a5");
  q.end("a5");
}

// A master that waits for an edit lets those past it that need not, for as long as an edit may hold it up.
TEST(Turns, AMasterIsNotPassedForEver) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = 300ms});
  q.beside = pd::Beside::Soon;
  q.do_at_once(kMaster, "film", "a0");
  q.do_at_once(kEditor, "text", "t");
  const auto asked = pd::SteadyClock::now();
  q.ask(kOther, "chunk", "b1");
  for (int k = 1; !q.started("b1"); ++k) {
    ASSERT_LT(k, 1000);
    const std::string name = "a" + std::to_string(k);
    q.end(name);
    q.ask(kMaster, "film", name);
    std::this_thread::sleep_for(20ms);
  }
  EXPECT_GE(q.started_at("b1") - asked, 300ms);
  EXPECT_LT(q.started_at("b1") - asked, 5s);
  EXPECT_GT(q.order().size(), 4u) << "none went past it";
  q.end("b1");
}

// Nor does what went past it count against it once nobody does any more.
TEST(Turns, AMasterThatWasPassedWaitsNoLonger) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = 1s});
  q.beside = pd::Beside::Soon;
  q.do_at_once(kMaster, "film", "a0");
  q.do_at_once(kEditor, "text", "t");
  const auto asked = pd::SteadyClock::now();
  q.ask(kOther, "chunk", "b1");
  std::this_thread::sleep_for(700ms);
  ASSERT_FALSE(q.started("b1"));
  q.do_at_once(kMaster, "film", "a1");
  q.wait_started("b1");
  EXPECT_GE(q.started_at("b1") - asked, 1s);
  EXPECT_LT(q.started_at("b1") - asked, 1500ms);
  q.end("b1");
}

TEST(Turns, AStopDoesNotWaitForAChunksTurn) {
  Queue q({.quiet = kNever, .grace = 0ms, .bound = kNever});
  q.do_at_once(kMaster, "chunk", "a1");
  q.do_at_once(kEditor, "edit", "e1");
  q.ask(kMaster, "chunk", "a2");
  std::this_thread::sleep_for(20ms);
  EXPECT_TRUE(q.queue().stop(kLong));
}

}  // namespace
