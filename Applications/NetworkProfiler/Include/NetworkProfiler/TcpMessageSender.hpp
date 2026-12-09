#ifndef BEAM_NETWORK_PROFILER_TCP_MESSAGE_SENDER_HPP
#define BEAM_NETWORK_PROFILER_TCP_MESSAGE_SENDER_HPP
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <Beam/IO/AsyncWriter.hpp>
#include <Beam/IO/SharedBuffer.hpp>
#include <Beam/Network/TcpSocketChannel.hpp>
#include "NetworkProfiler/Datagram.hpp"

namespace Beam {

  /**
   * Writes messages to a TcpReceiveBenchmark over a TCP channel through an
   * AsyncWriter, as the MessageProtocol does.
   */
  class TcpMessageSender {
    public:

      /**
       * Constructs a TcpMessageSender.
       * @param port The loopback port to connect to.
       * @param rate The number of messages due per second.
       */
      TcpMessageSender(int port, double rate);

      /**
       * Writes a message stamped with the earlier of the current time and the
       * time it was due.
       */
      void send();

    private:
      double m_rate;
      TcpSocketChannel m_channel;
      AsyncWriter<TcpSocketChannel::Writer*> m_writer;
      SharedBuffer m_message;
      Datagram m_datagram;
      std::chrono::steady_clock::time_point m_start;
  };

  inline TcpMessageSender::TcpMessageSender(int port, double rate)
      : m_rate(rate),
        m_channel(IpAddress("127.0.0.1", static_cast<unsigned short>(port))),
        m_writer(&m_channel.get_writer()),
        m_datagram(),
        m_start(std::chrono::steady_clock::now()) {
    static constexpr auto PAYLOAD_SIZE = std::uint32_t(120);
    m_message.grow(sizeof(PAYLOAD_SIZE) + PAYLOAD_SIZE);
    std::memset(m_message.get_mutable_data(), 0, m_message.get_size());
    std::memcpy(
      m_message.get_mutable_data(), &PAYLOAD_SIZE, sizeof(PAYLOAD_SIZE));
  }

  inline void TcpMessageSender::send() {
    static constexpr auto SLACK = std::chrono::milliseconds(1);
    ++m_datagram.m_sequence;
    auto due = m_start + SLACK +
      std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(m_datagram.m_sequence / m_rate));
    m_datagram.m_timestamp = std::min(
      std::chrono::steady_clock::now(), due).time_since_epoch().count();
    std::memcpy(m_message.get_mutable_data() + sizeof(std::uint32_t),
      &m_datagram, sizeof(m_datagram));
    m_writer.write(m_message);
  }
}

#endif
