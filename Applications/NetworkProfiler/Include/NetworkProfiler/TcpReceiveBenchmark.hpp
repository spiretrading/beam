#ifndef BEAM_NETWORK_PROFILER_TCP_RECEIVE_BENCHMARK_HPP
#define BEAM_NETWORK_PROFILER_TCP_RECEIVE_BENCHMARK_HPP
#include <cstdint>
#include <cstring>
#include <functional>
#include <Beam/IO/Reader.hpp>
#include <Beam/IO/SharedBuffer.hpp>
#include <Beam/Network/TcpServerSocket.hpp>
#include <Beam/Routines/RoutineHandler.hpp>
#include <Beam/Routines/Scheduler.hpp>
#include "NetworkProfiler/Datagram.hpp"
#include "NetworkProfiler/Recorder.hpp"

namespace Beam {

  /** Measures how fast one routine reads messages from a TCP channel. */
  class TcpReceiveBenchmark {
    public:

      /**
       * Constructs a TcpReceiveBenchmark.
       * @param port The loopback port to accept the sender's connection on.
       * @param recorder Records every message read.
       */
      TcpReceiveBenchmark(int port, Recorder& recorder);

      /** Reads messages until the recorder is complete. */
      void run();

    private:
      Recorder* m_recorder;
      TcpServerSocket m_server;
      RoutineHandler m_receive_loop;

      void receive_loop();
  };

  inline TcpReceiveBenchmark::TcpReceiveBenchmark(int port, Recorder& recorder)
    : m_recorder(&recorder),
      m_server(IpAddress("127.0.0.1", static_cast<unsigned short>(port))) {}

  inline void TcpReceiveBenchmark::run() {
    m_receive_loop =
      spawn(std::bind_front(&TcpReceiveBenchmark::receive_loop, this));
    m_receive_loop.wait();
    m_server.close();
  }

  inline void TcpReceiveBenchmark::receive_loop() {
    auto channel = m_server.accept();
    auto buffer = SharedBuffer();
    while(!m_recorder->is_complete()) {
      auto size = std::uint32_t();
      read(channel->get_reader(), out(size));
      reset(buffer);
      read_exact(channel->get_reader(), out(buffer), size);
      auto datagram = Datagram();
      std::memcpy(&datagram, buffer.get_data(), sizeof(datagram));
      m_recorder->record(datagram);
    }
    m_recorder->report();
    channel->get_connection().close();
  }
}

#endif
