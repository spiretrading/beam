#ifndef BEAM_NETWORK_PROFILER_UDP_RECEIVE_BENCHMARK_HPP
#define BEAM_NETWORK_PROFILER_UDP_RECEIVE_BENCHMARK_HPP
#include <cstring>
#include <functional>
#include <Beam/IO/SharedBuffer.hpp>
#include <Beam/Network/UdpSocketChannel.hpp>
#include <Beam/Routines/RoutineHandler.hpp>
#include <Beam/Routines/Scheduler.hpp>
#include "NetworkProfiler/Datagram.hpp"
#include "NetworkProfiler/Recorder.hpp"

namespace Beam {

  /**
   * Measures how fast one routine reads datagrams from a
   * BufferedUdpSocketChannel.
   */
  class UdpReceiveBenchmark {
    public:

      /**
       * Constructs a UdpReceiveBenchmark.
       * @param port The loopback port to receive datagrams on.
       * @param recorder Records every datagram read.
       */
      UdpReceiveBenchmark(int port, Recorder& recorder);

      /** Reads datagrams until the recorder is complete. */
      void run();

    private:
      Recorder* m_recorder;
      BufferedUdpSocketChannel m_channel;
      RoutineHandler m_receive_loop;

      static UdpSocketOptions make_options();
      void receive_loop();
  };

  inline UdpReceiveBenchmark::UdpReceiveBenchmark(int port, Recorder& recorder)
    : m_recorder(&recorder),
      m_channel(IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
        IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
        make_options()) {}

  inline void UdpReceiveBenchmark::run() {
    m_receive_loop =
      spawn(std::bind_front(&UdpReceiveBenchmark::receive_loop, this));
    m_receive_loop.wait();
    m_channel.get_connection().close();
  }

  inline UdpSocketOptions UdpReceiveBenchmark::make_options() {
    static constexpr auto RECEIVE_BUFFER_SIZE = 4 * 1024 * 1024;
    auto options = UdpSocketOptions();
    options.m_receive_buffer_size = RECEIVE_BUFFER_SIZE;
    return options;
  }

  inline void UdpReceiveBenchmark::receive_loop() {
    while(!m_recorder->is_complete()) {
      auto buffer = SharedBuffer();
      m_channel.get_reader().read(out(buffer));
      auto datagram = Datagram();
      std::memcpy(&datagram, buffer.get_data(), sizeof(datagram));
      m_recorder->record(datagram);
    }
    m_recorder->report();
  }
}

#endif
