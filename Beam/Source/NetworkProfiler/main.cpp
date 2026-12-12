#include <functional>
#include <stdexcept>
#include <string>
#include <tclap/CmdLine.h>
#include "Beam/IO/EndOfFileException.hpp"
#include "Beam/Network/BufferedUdpSocketReceiver.hpp"
#include "Beam/Network/UdpSocketReceiver.hpp"
#include "Beam/NetworkProfiler/TcpMessageSender.hpp"
#include "Beam/NetworkProfiler/TcpReceiveBenchmark.hpp"
#include "Beam/NetworkProfiler/UdpReceiveBenchmark.hpp"
#include "Beam/Profiler/Pacer.hpp"
#include "Beam/Profiler/WorkerProfile.hpp"
#include "Beam/Utilities/ReportException.hpp"

using namespace Beam;

namespace {
  const auto UDP_RECEIVE_BENCHMARK = std::string("udp_receive");
  const auto UDP_RECEIVE_ON_DEMAND_BENCHMARK =
    std::string("udp_receive_on_demand");
  const auto TCP_RECEIVE_BENCHMARK = std::string("tcp_receive");

  void run_benchmark(const std::string& name, int port, Recorder& recorder) {
    if(name == UDP_RECEIVE_BENCHMARK) {
      auto benchmark =
        UdpReceiveBenchmark<BufferedUdpSocketReceiver>(port, recorder);
      recorder.set_ready();
      benchmark.run();
    } else if(name == UDP_RECEIVE_ON_DEMAND_BENCHMARK) {
      auto benchmark = UdpReceiveBenchmark<UdpSocketReceiver>(port, recorder);
      recorder.set_ready();
      benchmark.run();
    } else {
      auto benchmark = TcpReceiveBenchmark(port, recorder);
      recorder.set_ready();
      benchmark.run();
    }
  }

  void send_messages(std::stop_token token, int port, double rate) {
    try {
      auto sender = TcpMessageSender(port, rate);
      auto pacer = Pacer(rate);
      pacer.run(token, [&] {
        sender.send();
      });
    } catch(const EndOfFileException&) {}
  }
}

int main(int argc, const char** argv) {
  try {
    auto command = TCLAP::CmdLine("");
    auto benchmark = TCLAP::ValueArg<std::string>("b", "benchmark",
      "The benchmark to run: udp_receive reads from a "
      "BufferedUdpSocketChannel, udp_receive_on_demand from a "
      "UdpSocketChannel, tcp_receive from a TcpSocketChannel.", true, "",
      "name");
    command.add(benchmark);
    auto settings = parse_worker_settings(command, argc, argv);
    auto& name = benchmark.getValue();
    if(name != UDP_RECEIVE_BENCHMARK &&
        name != UDP_RECEIVE_ON_DEMAND_BENCHMARK &&
        name != TCP_RECEIVE_BENCHMARK) {
      throw std::runtime_error("The benchmark is not known.");
    }
    auto worker = std::bind_front(&run_benchmark, name);
    if(name == TCP_RECEIVE_BENCHMARK) {
      return profile(settings, worker, &send_messages);
    }
    return profile(settings, worker, &send_datagrams);
  } catch(...) {
    report_current_exception();
    return -1;
  }
}
