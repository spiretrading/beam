#include "Beam/ThreadingProfiler/MutexConvoyBenchmark.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <print>
#include <random>
#include <thread>
#include <unordered_map>
#include "Beam/Profiler/Usage.hpp"
#include "Beam/Queues/Queue.hpp"
#include "Beam/Routines/RoutineHandler.hpp"
#include "Beam/Routines/Scheduler.hpp"

using namespace Beam;
using namespace std::chrono;

namespace {
  using Settings = MutexConvoyBenchmark::Settings;

  struct Batch {
    int m_count;
    steady_clock::time_point m_timestamp;
  };

  struct alignas(64) Table {
    static constexpr auto KEY_COUNT = std::uint32_t(4096);
    std::mutex m_mutex;
    std::unordered_map<std::uint32_t, std::uint64_t> m_values;

    Table();
  };

  class alignas(64) Worker {
    public:
      Worker(const Settings& settings, std::vector<Table>& tables, int index);

      std::uint64_t get_messages() const;

      std::uint64_t get_waits() const;

      void push(Batch batch);

      void load_delays(std::vector<std::uint32_t>& delays);

      void close();

    private:
      std::vector<Table>* m_tables;
      nanoseconds m_work;
      std::uint32_t m_key;
      Queue<Batch> m_batches;
      std::vector<std::uint32_t> m_delays;
      std::size_t m_next_delay;
      std::atomic_size_t m_delay_count;
      std::atomic_uint64_t m_messages;
      std::atomic_uint64_t m_waits;
      RoutineHandler m_routine;
      std::jthread m_thread;

      void run();
  };

  double load_processor_time() {
    auto usage = load_usage();
    return usage.m_user + usage.m_system;
  }

  double get_target(const Settings& settings, seconds time) {
    auto target = 0.0;
    auto end = seconds(0);
    for(auto& stage : settings.m_stages) {
      target = stage.m_rate;
      end += stage.m_duration;
      if(time <= end) {
        break;
      }
    }
    return target;
  }

  void pace(const Settings& settings,
      const std::vector<std::unique_ptr<Worker>>& workers,
      std::atomic_bool& is_complete) {
    static constexpr auto TICK = milliseconds(1);
    static constexpr auto SEED = 20261211;
    auto generator = std::mt19937_64(SEED);
    auto interval =
      std::exponential_distribution(1 / duration<double>(TICK).count());
    auto end = steady_clock::now();
    auto arrivals = std::vector(workers.size(), end);
    auto previous = arrivals;
    auto owed = std::vector<double>(workers.size());
    for(auto& stage : settings.m_stages) {
      end += stage.m_duration;
      while(true) {
        auto index = static_cast<std::size_t>(
          std::ranges::min_element(arrivals) - arrivals.begin());
        auto arrival = arrivals[index];
        if(arrival >= end) {
          break;
        }
        std::this_thread::sleep_until(arrival);
        owed[index] += stage.m_rate / workers.size() *
          duration<double>(arrival - previous[index]).count();
        auto count = static_cast<int>(owed[index]);
        if(count != 0) {
          owed[index] -= count;
          workers[index]->push(Batch(count, steady_clock::now()));
        }
        previous[index] = arrival;
        arrivals[index] += duration_cast<steady_clock::duration>(
          duration<double>(interval(generator)));
      }
    }
    is_complete = true;
  }

  void report(const Settings& settings,
      const std::vector<std::unique_ptr<Worker>>& workers,
      const std::atomic_bool& is_complete) {
    static constexpr auto INTERVAL = seconds(1);
    auto delays = std::vector<std::uint32_t>();
    auto messages = std::uint64_t(0);
    auto waits = std::uint64_t(0);
    auto processor_time = load_processor_time();
    auto next = steady_clock::now();
    for(auto time = 1; !is_complete; ++time) {
      auto rate = get_target(settings, seconds(time));
      next += INTERVAL;
      std::this_thread::sleep_until(next);
      auto total_messages = std::uint64_t(0);
      auto total_waits = std::uint64_t(0);
      delays.clear();
      for(auto& worker : workers) {
        total_messages += worker->get_messages();
        total_waits += worker->get_waits();
        worker->load_delays(delays);
      }
      auto total_processor_time = load_processor_time();
      std::ranges::sort(delays);
      auto percentile = [&] (double fraction) {
        if(delays.empty()) {
          return std::uint32_t(0);
        }
        return delays[static_cast<std::size_t>(fraction * (delays.size() - 1))];
      };
      auto count = static_cast<double>(total_messages - messages);
      auto used = total_processor_time - processor_time;
      std::println("time={} target={:.0f} rate={:.0f} processors={:.2f} "
        "processor_us={:.2f} waits={:.3f} median_us={} p99_us={} max_us={}",
        time, rate, count / duration<double>(INTERVAL).count(),
        used / duration<double>(INTERVAL).count(),
        1e6 * used / std::max(count, 1.0), (total_waits - waits) /
          std::max(count * settings.m_locks, 1.0), percentile(0.5),
        percentile(0.99), percentile(1));
      messages = total_messages;
      waits = total_waits;
      processor_time = total_processor_time;
    }
  }

  Table::Table() {
    for(auto i = std::uint32_t(0); i != KEY_COUNT; ++i) {
      m_values[i] = 0;
    }
  }

  Worker::Worker(
      const Settings& settings, std::vector<Table>& tables, int index)
      : m_tables(&tables),
        m_work(settings.m_work),
        m_key(static_cast<std::uint32_t>(index) * 7919),
        m_next_delay(0),
        m_delay_count(0),
        m_messages(0),
        m_waits(0) {
    static constexpr auto BATCHES_PER_SECOND = 4000;
    auto duration = seconds(1);
    for(auto& stage : settings.m_stages) {
      duration += stage.m_duration;
    }
    m_delays.resize(BATCHES_PER_SECOND * duration.count());
    if(settings.m_is_threaded) {
      m_thread = std::jthread(std::bind_front(&Worker::run, this));
    } else {
      m_routine = spawn(std::bind_front(&Worker::run, this));
    }
  }

  std::uint64_t Worker::get_messages() const {
    return m_messages.load(std::memory_order_relaxed);
  }

  std::uint64_t Worker::get_waits() const {
    return m_waits.load(std::memory_order_relaxed);
  }

  void Worker::push(Batch batch) {
    m_batches.push(std::move(batch));
  }

  void Worker::load_delays(std::vector<std::uint32_t>& delays) {
    auto count = m_delay_count.load(std::memory_order_acquire);
    delays.insert(
      delays.end(), m_delays.begin() + m_next_delay, m_delays.begin() + count);
    m_next_delay = count;
  }

  void Worker::close() {
    m_batches.close();
    if(m_thread.joinable()) {
      m_thread.join();
    } else {
      m_routine.wait();
    }
  }

  void Worker::run() {
    auto messages = std::uint64_t(0);
    auto waits = std::uint64_t(0);
    auto count = std::size_t(0);
    try {
      while(true) {
        auto batch = m_batches.pop();
        for(auto i = 0; i != batch.m_count; ++i) {
          for(auto& table : *m_tables) {
            auto lock = std::unique_lock(table.m_mutex, std::try_to_lock);
            if(!lock.owns_lock()) {
              ++waits;
              lock.lock();
            }
            ++table.m_values[m_key % Table::KEY_COUNT];
          }
          ++m_key;
          auto deadline = steady_clock::now() + m_work;
          while(steady_clock::now() < deadline) {}
        }
        messages += batch.m_count;
        m_messages.store(messages, std::memory_order_relaxed);
        m_waits.store(waits, std::memory_order_relaxed);
        if(count != m_delays.size()) {
          auto delay = duration_cast<microseconds>(
            steady_clock::now() - batch.m_timestamp).count();
          m_delays[count] = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
            delay, 0, std::numeric_limits<std::uint32_t>::max()));
          ++count;
          m_delay_count.store(count, std::memory_order_release);
        }
      }
    } catch(const PipeBrokenException&) {}
  }
}

MutexConvoyBenchmark::MutexConvoyBenchmark(Settings settings)
  : m_settings(std::move(settings)) {}

void MutexConvoyBenchmark::run() {
  auto tables = std::vector<Table>(m_settings.m_locks);
  auto workers = std::vector<std::unique_ptr<Worker>>();
  for(auto i = 0; i != m_settings.m_workers; ++i) {
    workers.push_back(std::make_unique<Worker>(m_settings, tables, i));
  }
  auto is_complete = std::atomic_bool(false);
  auto pacer = std::jthread(&pace, std::cref(m_settings), std::cref(workers),
    std::ref(is_complete));
  report(m_settings, workers, is_complete);
  pacer.join();
  for(auto& worker : workers) {
    worker->close();
  }
}
