#ifndef BEAM_NETWORK_TCP_SOCKET_OPTIONS_HPP
#define BEAM_NETWORK_TCP_SOCKET_OPTIONS_HPP

namespace Beam {

  /** Stores the various options that can be applied to a TcpSocketChannel. */
  struct TcpSocketOptions {

    /** <code>true</code> iff the TCP no delay option should be enabled. */
    bool m_no_delay_enabled = true;

    /**
     * The size of the write buffer, or a negative value to leave the size to
     * the operating system.
     */
    int m_write_buffer_size = -1;
  };
}

#endif
