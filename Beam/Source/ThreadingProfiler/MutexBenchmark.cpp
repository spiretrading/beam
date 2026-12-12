#include "Beam/ThreadingProfiler/MutexBenchmark.hpp"
#include <cstring>
#include <exception>
#include <functional>
#include "Beam/Routines/Scheduler.hpp"

using namespace Beam;
using namespace std::chrono;

MutexBenchmark::MutexBenchmark(int port, Recorder& recorder)
  : m_recorder(&recorder),
    m_channel(IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
      IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
      make_options()) {}

void MutexBenchmark::run() {
  m_read_loop = spawn(std::bind_front(&MutexBenchmark::read_loop, this));
  m_build_loop = spawn(std::bind_front(&MutexBenchmark::build_loop, this));
  m_publish_loop =
    spawn(std::bind_front(&MutexBenchmark::publish_loop, this));
  m_sample_loop =
    std::jthread(std::bind_front(&MutexBenchmark::sample_loop, this));
  m_recorder->set_ready();
  m_publish_loop.wait();
  m_sample_loop.request_stop();
  m_channel.get_connection().close();
  m_read_loop.wait();
  m_build_loop.wait();
  m_sample_loop.join();
}

steady_clock::time_point MutexBenchmark::Clock::get_time() const {
  auto lock = std::lock_guard(m_mutex);
  return steady_clock::now();
}

UdpSocketOptions MutexBenchmark::make_options() {
  static constexpr auto RECEIVE_BUFFER_SIZE = 4 * 1024 * 1024;
  auto options = UdpSocketOptions();
  options.m_receive_buffer_size = RECEIVE_BUFFER_SIZE;
  return options;
}

void MutexBenchmark::read_loop() {
  try {
    while(true) {
      auto buffer = SharedBuffer();
      m_channel.get_reader().read(out(buffer));
      auto timestamp = m_clock.get_time();
      m_packets.push(Entry(std::move(buffer), timestamp));
    }
  } catch(const std::exception&) {
    m_packets.close(std::current_exception());
  }
}

void MutexBenchmark::build_loop() {
  try {
    while(true) {
      auto entry = m_packets.pop();
      auto lock = std::lock_guard(m_state_mutex);
      m_clock.get_time();
      m_clock.get_time();
      auto packet =
        SharedBuffer(entry.m_buffer.get_data(), entry.m_buffer.get_size());
      auto message = SharedBuffer(packet.get_data(), packet.get_size());
      m_messages.push(Entry(std::move(message), entry.m_timestamp));
    }
  } catch(const std::exception&) {
    m_messages.close(std::current_exception());
  }
}

void MutexBenchmark::publish_loop() {
  static constexpr auto KEY_COUNT = 2000;
  while(!m_recorder->is_complete()) {
    auto entry = m_messages.pop();
    auto datagram = Datagram();
    std::memcpy(&datagram, entry.m_buffer.get_data(), sizeof(datagram));
    m_clock.get_time();
    {
      auto lock = std::lock_guard(m_publish_mutex);
      m_updates[static_cast<std::uint32_t>(datagram.m_sequence % KEY_COUNT)] =
        datagram.m_sequence;
    }
    m_recorder->record(datagram);
  }
  m_recorder->report();
}

void MutexBenchmark::sample_loop(std::stop_token token) {
  while(!token.stop_requested()) {
    std::this_thread::sleep_for(milliseconds(100));
    auto updates = std::unordered_map<std::uint32_t, std::uint64_t>();
    auto lock = std::lock_guard(m_publish_mutex);
    updates.swap(m_updates);
  }
}
