#ifndef BEAM_NETWORK_PROFILER_REPORT_HPP
#define BEAM_NETWORK_PROFILER_REPORT_HPP
#include <atomic>
#include <cstdint>

namespace Beam {

  /** Stores the totals one worker shares with the process that launched it. */
  struct Report {

    /** Whether the worker is ready to receive datagrams. */
    std::atomic_bool m_is_ready;

    /** The number of datagrams received. */
    std::uint64_t m_count;

    /** The number of datagrams sent but not received. */
    std::uint64_t m_lost;

    /** The number of threads in the worker. */
    std::uint64_t m_threads;

    /** The number of times a thread gave up its processor. */
    std::uint64_t m_voluntary_switches;

    /** The number of times a thread had its processor taken away. */
    std::uint64_t m_involuntary_switches;

    /** The seconds from the first datagram received to the last. */
    double m_elapsed;

    /** The seconds of processor time spent in the worker's own code. */
    double m_user;

    /** The seconds of processor time spent in the operating system. */
    double m_system;
  };
}

#endif
