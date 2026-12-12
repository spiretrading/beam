#ifndef BEAM_PROFILER_USAGE_HPP
#define BEAM_PROFILER_USAGE_HPP
#include <cstdint>

namespace Beam {

  /** Stores the processor resources a process has used since it started. */
  struct Usage {

    /** The seconds of processor time spent in the process's own code. */
    double m_user;

    /** The seconds of processor time spent in the operating system. */
    double m_system;

    /** The number of times a thread gave up its processor. */
    std::uint64_t m_voluntary_switches;

    /** The number of times a thread had its processor taken away. */
    std::uint64_t m_involuntary_switches;
  };

  /** Returns the resources the calling process has used. */
  Usage load_usage();

  /** Returns the number of threads in the calling process. */
  std::uint64_t count_threads();
}

#endif
