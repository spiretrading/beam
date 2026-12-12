#ifndef BEAM_NETWORK_PROFILER_UDP_RECEIVE_BENCHMARK_HPP
#define BEAM_NETWORK_PROFILER_UDP_RECEIVE_BENCHMARK_HPP
#include <cstring>
#include <functional>
#include "Beam/IO/SharedBuffer.hpp"
#include "Beam/Network/UdpSocketChannel.hpp"
#include "Beam/Network/UdpSocketReceiverConcept.hpp"
#include "Beam/Profiler/Datagram.hpp"
#include "Beam/Profiler/Recorder.hpp"
#include "Beam/Routines/RoutineHandler.hpp"
#include "Beam/Routines/Scheduler.hpp"

namespace Beam {

  /**
   * Measures how fast one routine reads datagrams from a UDP channel.
   * @tparam R The type of receiver the UDP channel reads datagrams with.
   */
  template<IsUdpSocketReceiver R>
  class UdpReceiveBenchmark {
    public:

      /** The type of receiver the UDP channel reads datagrams with. */
      using Receiver = R;

      /** The type of UDP channel to read from. */
      using Channel = BasicUdpSocketChannel<Receiver>;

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
      Channel m_channel;
      RoutineHandler m_receive_loop;

      static UdpSocketOptions make_options();
      void receive_loop();
  };

  template<IsUdpSocketReceiver R>
  UdpReceiveBenchmark<R>::UdpReceiveBenchmark(int port, Recorder& recorder)
    : m_recorder(&recorder),
      m_channel(IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
        IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
        make_options()) {}

  template<IsUdpSocketReceiver R>
  void UdpReceiveBenchmark<R>::run() {
    m_receive_loop =
      spawn(std::bind_front(&UdpReceiveBenchmark::receive_loop, this));
    m_receive_loop.wait();
    m_channel.get_connection().close();
  }

  template<IsUdpSocketReceiver R>
  UdpSocketOptions UdpReceiveBenchmark<R>::make_options() {
    static constexpr auto RECEIVE_BUFFER_SIZE = 4 * 1024 * 1024;
    auto options = UdpSocketOptions();
    options.m_receive_buffer_size = RECEIVE_BUFFER_SIZE;
    return options;
  }

  template<IsUdpSocketReceiver R>
  void UdpReceiveBenchmark<R>::receive_loop() {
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
