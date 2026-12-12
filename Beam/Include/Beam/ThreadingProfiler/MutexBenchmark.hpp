#ifndef BEAM_THREADING_PROFILER_MUTEX_BENCHMARK_HPP
#define BEAM_THREADING_PROFILER_MUTEX_BENCHMARK_HPP
#include <chrono>
#include <cstdint>
#include <mutex>
#include <stop_token>
#include <thread>
#include <unordered_map>
#include "Beam/IO/SharedBuffer.hpp"
#include "Beam/Network/UdpSocketChannel.hpp"
#include "Beam/Profiler/Recorder.hpp"
#include "Beam/Queues/Queue.hpp"
#include "Beam/Routines/RoutineHandler.hpp"

namespace Beam {

  /**
   * Measures routines handing datagrams from a UDP channel to one another
   * through queues and mutexes.
   */
  class MutexBenchmark {
    public:

      /**
       * Constructs a MutexBenchmark.
       * @param port The loopback port to receive datagrams on.
       * @param recorder Records every datagram published.
       */
      MutexBenchmark(int port, Recorder& recorder);

      /** Publishes datagrams until the recorder is complete. */
      void run();

    private:
      class Clock {
        public:
          std::chrono::steady_clock::time_point get_time() const;

        private:
          mutable std::mutex m_mutex;
      };
      struct Entry {
        SharedBuffer m_buffer;
        std::chrono::steady_clock::time_point m_timestamp;
      };
      Recorder* m_recorder;
      BufferedUdpSocketChannel m_channel;
      Clock m_clock;
      Queue<Entry> m_packets;
      Queue<Entry> m_messages;
      mutable std::mutex m_state_mutex;
      mutable std::mutex m_publish_mutex;
      std::unordered_map<std::uint32_t, std::uint64_t> m_updates;
      RoutineHandler m_read_loop;
      RoutineHandler m_build_loop;
      RoutineHandler m_publish_loop;
      std::jthread m_sample_loop;

      static UdpSocketOptions make_options();
      void read_loop();
      void build_loop();
      void publish_loop();
      void sample_loop(std::stop_token token);
  };
}

#endif
