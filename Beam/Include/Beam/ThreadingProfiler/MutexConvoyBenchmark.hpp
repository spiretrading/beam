#ifndef BEAM_THREADING_PROFILER_MUTEX_CONVOY_BENCHMARK_HPP
#define BEAM_THREADING_PROFILER_MUTEX_CONVOY_BENCHMARK_HPP
#include <chrono>
#include <vector>

namespace Beam {

  /**
   * Measures workers publishing messages by locking a series of mutexes they
   * all share.
   */
  class MutexConvoyBenchmark {
    public:

      /** Stores a rate to publish at and how long to hold it. */
      struct Stage {

        /** The number of messages per second across all workers. */
        double m_rate;

        /** The length of time to hold the rate. */
        std::chrono::seconds m_duration;
      };

      /** Stores the settings of a MutexConvoyBenchmark. */
      struct Settings {

        /** The number of workers publishing messages. */
        int m_workers;

        /** The number of shared mutexes each message locks. */
        int m_locks;

        /** The time each message spends outside of any mutex. */
        std::chrono::nanoseconds m_work;

        /** Whether each worker runs on its own thread or as a routine. */
        bool m_is_threaded;

        /** The stages to publish, in order. */
        std::vector<Stage> m_stages;
      };

      /**
       * Constructs a MutexConvoyBenchmark.
       * @param settings The benchmark's settings.
       */
      explicit MutexConvoyBenchmark(Settings settings);

      /** Publishes every stage, printing the totals of each second. */
      void run();

    private:
      Settings m_settings;
  };
}

#endif
