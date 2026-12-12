#ifndef BEAM_PROFILER_RECORDER_HPP
#define BEAM_PROFILER_RECORDER_HPP
#include <chrono>
#include <cstdint>
#include <span>
#include "Beam/Profiler/Datagram.hpp"
#include "Beam/Profiler/Report.hpp"
#include "Beam/Profiler/Usage.hpp"

namespace Beam {

  /** Records the delay of every datagram a worker receives. */
  class Recorder {
    public:

      /**
       * Constructs a Recorder.
       * @param duration The length of time to record for, starting from the
       *        first datagram.
       * @param report Where to store the worker's totals.
       * @param delays Where to store the delay of each datagram, in
       *        microseconds.
       */
      Recorder(std::chrono::seconds duration, Report& report,
        std::span<std::uint32_t> delays);

      /** Returns whether there is nothing left to record. */
      bool is_complete() const;

      /** Reports that the worker is ready to receive datagrams. */
      void set_ready();

      /** Records a datagram at the point the benchmark finished with it. */
      void record(const Datagram& datagram);

      /** Stores the worker's totals in the report. */
      void report();

    private:
      std::chrono::seconds m_duration;
      Report* m_report;
      std::span<std::uint32_t> m_delays;
      Usage m_usage;
      std::chrono::steady_clock::time_point m_start;
      std::chrono::steady_clock::time_point m_time;
      std::uint64_t m_first;
      std::uint64_t m_last;
      std::size_t m_count;
  };
}

#endif
