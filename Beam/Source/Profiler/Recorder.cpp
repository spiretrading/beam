#include "Beam/Profiler/Recorder.hpp"
#include <algorithm>
#include <limits>

using namespace Beam;
using namespace std::chrono;

Recorder::Recorder(
  seconds duration, Report& report, std::span<std::uint32_t> delays)
  : m_duration(duration),
    m_report(&report),
    m_delays(delays),
    m_usage(),
    m_first(0),
    m_last(0),
    m_count(0) {}

bool Recorder::is_complete() const {
  return m_count == m_delays.size() || m_time - m_start >= m_duration;
}

void Recorder::set_ready() {
  m_report->m_is_ready = true;
}

void Recorder::record(const Datagram& datagram) {
  m_time = steady_clock::now();
  if(m_count == 0) {
    m_usage = load_usage();
    m_start = m_time;
    m_first = datagram.m_sequence;
  }
  m_last = std::max(m_last, datagram.m_sequence);
  auto sent =
    steady_clock::time_point(steady_clock::duration(datagram.m_timestamp));
  auto delay = duration_cast<microseconds>(m_time - sent).count();
  m_delays[m_count] = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
    delay, 0, std::numeric_limits<std::uint32_t>::max()));
  ++m_count;
}

void Recorder::report() {
  auto usage = load_usage();
  auto elapsed = duration<double>(steady_clock::now() - m_start).count();
  m_report->m_count = m_count;
  m_report->m_lost = m_last - m_first + 1 - m_count;
  m_report->m_threads = count_threads();
  m_report->m_voluntary_switches =
    usage.m_voluntary_switches - m_usage.m_voluntary_switches;
  m_report->m_involuntary_switches =
    usage.m_involuntary_switches - m_usage.m_involuntary_switches;
  m_report->m_elapsed = elapsed;
  m_report->m_user = usage.m_user - m_usage.m_user;
  m_report->m_system = usage.m_system - m_usage.m_system;
}
