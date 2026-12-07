#ifndef BEAM_NETWORK_PROFILER_DATAGRAM_HPP
#define BEAM_NETWORK_PROFILER_DATAGRAM_HPP
#include <cstdint>

namespace Beam {

  /** Stores the header of every datagram sent to a benchmark. */
  struct Datagram {

    /** The number of datagrams sent to the worker, including this one. */
    std::uint64_t m_sequence;

    /** The time the datagram was sent, in ticks of the steady clock. */
    std::int64_t m_timestamp;
  };
}

#endif
