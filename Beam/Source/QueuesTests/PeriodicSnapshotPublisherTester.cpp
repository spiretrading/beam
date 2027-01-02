#include <latch>
#include <memory>
#include <stdexcept>
#include <vector>
#include <doctest/doctest.h>
#include "Beam/Queues/CallbackQueueWriter.hpp"
#include "Beam/Queues/PeriodicSnapshotPublisher.hpp"
#include "Beam/Queues/Queue.hpp"
#include "Beam/Routines/Async.hpp"
#include "Beam/Routines/RoutineHandler.hpp"
#include "Beam/TimeService/TriggerTimer.hpp"

using namespace Beam;
using namespace boost;

TEST_SUITE("PeriodicSnapshotPublisher") {
  TEST_CASE("snapshot_and_updates") {
    auto timer = TriggerTimer();
    auto queue = std::make_shared<Queue<int>>();
    auto subscriber = std::make_shared<Queue<int>>();
    auto events = std::make_shared<Queue<Timer::Result>>();
    {
      auto value = 5;
      auto publisher = PeriodicSnapshotPublisher([&] {
        return value;
      }, &timer);
      auto snapshot = optional<int>();
      publisher.monitor(queue, out(snapshot));
      REQUIRE(snapshot.value() == 5);
      REQUIRE(!queue->try_pop());
      timer.trigger();
      flush_pending_routines();
      REQUIRE(!queue->try_pop());
      value = 7;
      timer.trigger();
      flush_pending_routines();
      REQUIRE(queue->try_pop().value() == 7);
      REQUIRE(publisher.get_snapshot().value() == 7);
      publisher.monitor(subscriber);
      REQUIRE(subscriber->try_pop().value() == 7);
      timer.get_publisher().monitor(events);
    }
    REQUIRE(events->try_pop().value() == Timer::Result::CANCELED);
    REQUIRE(queue->is_broken());
    REQUIRE(subscriber->is_broken());
  }

  TEST_CASE("snapshot_during_restart") {
    struct RestartTimer : TriggerTimer {
      std::latch m_starts = std::latch(2);

      void start() {
        m_starts.count_down();
        TriggerTimer::start();
      }
    };
    auto timer = RestartTimer();
    auto publisher = PeriodicSnapshotPublisher([count = 0] () mutable {
      return ++count;
    }, &timer);
    auto snapshot = optional<int>();
    timer.get_publisher().monitor(callback<Timer::Result>([&] (auto result) {
      if(result == Timer::Result::EXPIRED) {
        timer.m_starts.wait();
        snapshot = publisher.get_snapshot();
      }
    }));
    timer.trigger();
    REQUIRE(snapshot.value() == 2);
  }

  TEST_CASE("destruction_during_reload") {
    auto timer = TriggerTimer();
    auto events = std::make_shared<Queue<Timer::Result>>();
    timer.get_publisher().monitor(events);
    auto queue = std::make_shared<Queue<int>>();
    auto publisher = std::unique_ptr<SnapshotPublisher<int, int>>();
    auto load = [&] {
      if(publisher) {
        publisher.reset();
        return 2;
      }
      return 1;
    };
    publisher = std::make_unique<PeriodicSnapshotPublisher<
      decltype(load), TriggerTimer*>>(load, &timer);
    publisher->monitor(queue);
    REQUIRE(queue->try_pop().value() == 1);
    timer.trigger();
    flush_pending_routines();
    REQUIRE(!publisher);
    REQUIRE(queue->is_broken());
    timer.cancel();
    REQUIRE(events->try_pop().value() == Timer::Result::EXPIRED);
    REQUIRE(!events->try_pop());
  }

  TEST_CASE("destruction_during_notification") {
    auto timer = TriggerTimer();
    auto load = [count = 0] () mutable {
      return ++count;
    };
    auto publisher = std::make_unique<PeriodicSnapshotPublisher<
      decltype(load), TriggerTimer*>>(load, &timer);
    publisher->monitor(callback<int>([&] (auto value) {
      if(value == 2) {
        publisher.reset();
      }
    }));
    auto queue = std::make_shared<Queue<int>>();
    publisher->monitor(queue);
    REQUIRE(queue->try_pop().value() == 1);
    timer.trigger();
    flush_pending_routines();
    REQUIRE(!publisher);
    REQUIRE(queue->try_pop().value() == 2);
    REQUIRE(queue->is_broken());
  }

  TEST_CASE("destruction_during_initial_notification") {
    auto timer = TriggerTimer();
    auto ready = Async<void>();
    auto release = Async<void>();
    auto load = [&, count = 0] () mutable {
      ++count;
      if(count == 2) {
        ready.get_eval().set();
        release.get();
      }
      return count;
    };
    auto publisher = std::make_unique<PeriodicSnapshotPublisher<
      decltype(load), TriggerTimer*>>(load, &timer);
    auto queue = std::make_shared<Queue<int>>();
    publisher->monitor(queue);
    publisher->monitor(callback<int>([&] (auto) {
      timer.trigger();
      ready.get();
      publisher.reset();
      release.get_eval().set();
    }));
    REQUIRE(!publisher);
    REQUIRE(queue->try_pop().value() == 1);
    REQUIRE(queue->is_broken());
  }

  TEST_CASE("non_comparable_snapshot") {
    struct Value {
      int m_value;
    };
    auto timer = std::make_shared<TriggerTimer>();
    auto publisher = PeriodicSnapshotPublisher(
      [value = std::make_unique<int>(3)] {
        return Value(*value);
      }, timer);
    auto queue = std::make_shared<Queue<Value>>();
    publisher.monitor(queue);
    REQUIRE(queue->try_pop().value().m_value == 3);
    timer->trigger();
    flush_pending_routines();
    REQUIRE(queue->try_pop().value().m_value == 3);
  }

  TEST_CASE("non_comparable_elements") {
    struct Value {};
    using Snapshot = std::vector<std::vector<Value>>;
    auto timer = TriggerTimer();
    auto publisher = PeriodicSnapshotPublisher([] {
      return Snapshot{{Value()}};
    }, &timer);
    auto queue = std::make_shared<Queue<Snapshot>>();
    publisher.monitor(queue);
    REQUIRE(queue->try_pop().value().size() == 1);
    timer.trigger();
    flush_pending_routines();
    REQUIRE(queue->try_pop().value().size() == 1);
  }

  TEST_CASE("initial_load_failure") {
    auto loader = [] () -> int {
      throw std::runtime_error("Initial load failed.");
    };
    using Publisher = PeriodicSnapshotPublisher<decltype(loader), TriggerTimer>;
    REQUIRE_THROWS_AS(Publisher(loader, init()), std::runtime_error);
  }

  TEST_CASE("reload_failure") {
    auto timer = TriggerTimer();
    auto count = 0;
    auto publisher = PeriodicSnapshotPublisher([&] {
      ++count;
      if(count == 2) {
        throw std::runtime_error("Reload failed.");
      }
      return count;
    }, &timer);
    auto queue = std::make_shared<Queue<int>>();
    publisher.monitor(queue);
    REQUIRE(queue->try_pop().value() == 1);
    timer.trigger();
    flush_pending_routines();
    REQUIRE(!queue->try_pop());
    REQUIRE(publisher.get_snapshot().value() == 1);
    timer.trigger();
    flush_pending_routines();
    REQUIRE(queue->try_pop().value() == 3);
  }

  TEST_CASE("timer_failure") {
    auto timer = TriggerTimer();
    auto publisher = PeriodicSnapshotPublisher([count = 0] () mutable {
      return ++count;
    }, &timer);
    timer.fail();
    flush_pending_routines();
    REQUIRE(publisher.get_snapshot().value() == 1);
    timer.trigger();
    flush_pending_routines();
    REQUIRE(publisher.get_snapshot().value() == 2);
  }
}
