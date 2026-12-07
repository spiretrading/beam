#ifndef BEAM_NETWORK_PROFILER_RECORDER_HPP
#define BEAM_NETWORK_PROFILER_RECORDER_HPP
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <limits>
#include <span>
#include <system_error>
#ifdef _WIN32
  #include <WinSock2.h>
  #include <Windows.h>
  #include <TlHelp32.h>
#else
  #include <filesystem>
  #include <iterator>
  #include <sys/resource.h>
#endif
#include "NetworkProfiler/Datagram.hpp"
#include "NetworkProfiler/Report.hpp"

namespace Beam {

  /** Records the delay of every datagram a worker receives. */
  class Recorder {
    public:

      /**
       * Constructs a Recorder.
       * @param duration The length of time to record for, starting from the
       *        first datagram.
       * @param report Where to store the worker's totals.
       * @param delays Where to store the delay of each datagram, in
       *        microseconds.
       */
      Recorder(std::chrono::seconds duration, Report& report,
        std::span<std::uint32_t> delays);

      /** Returns whether there is nothing left to record. */
      bool is_complete() const;

      /** Records a datagram at the point the benchmark finished with it. */
      void record(const Datagram& datagram);

      /** Stores the worker's totals in the report. */
      void report();

    private:
      struct Usage {
        double m_user;
        double m_system;
        std::uint64_t m_voluntary_switches;
        std::uint64_t m_involuntary_switches;
      };
      std::chrono::seconds m_duration;
      Report* m_report;
      std::span<std::uint32_t> m_delays;
      Usage m_usage;
      std::chrono::steady_clock::time_point m_start;
      std::chrono::steady_clock::time_point m_time;
      std::uint64_t m_first;
      std::uint64_t m_last;
      std::size_t m_count;

      static Usage load_usage();
      static std::uint64_t count_threads();
  };

  inline Recorder::Recorder(std::chrono::seconds duration, Report& report,
    std::span<std::uint32_t> delays)
    : m_duration(duration),
      m_report(&report),
      m_delays(delays),
      m_usage(),
      m_first(0),
      m_last(0),
      m_count(0) {}

  inline bool Recorder::is_complete() const {
    return m_count == m_delays.size() || m_time - m_start >= m_duration;
  }

  inline void Recorder::record(const Datagram& datagram) {
    m_time = std::chrono::steady_clock::now();
    if(m_count == 0) {
      m_usage = load_usage();
      m_start = m_time;
      m_first = datagram.m_sequence;
    }
    m_last = std::max(m_last, datagram.m_sequence);
    auto sent = std::chrono::steady_clock::time_point(
      std::chrono::steady_clock::duration(datagram.m_timestamp));
    auto delay = std::chrono::duration_cast<std::chrono::microseconds>(
      m_time - sent).count();
    m_delays[m_count] = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
      delay, 0, std::numeric_limits<std::uint32_t>::max()));
    ++m_count;
  }

  inline void Recorder::report() {
    auto usage = load_usage();
    m_report->m_count = m_count;
    m_report->m_lost = m_last - m_first + 1 - m_count;
    m_report->m_threads = count_threads();
    m_report->m_voluntary_switches =
      usage.m_voluntary_switches - m_usage.m_voluntary_switches;
    m_report->m_involuntary_switches =
      usage.m_involuntary_switches - m_usage.m_involuntary_switches;
    m_report->m_elapsed = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - m_start).count();
    m_report->m_user = usage.m_user - m_usage.m_user;
    m_report->m_system = usage.m_system - m_usage.m_system;
  }

  inline Recorder::Usage Recorder::load_usage() {
    #ifdef _WIN32
      static constexpr auto TICKS_PER_SECOND = 1e7;
      auto creation = FILETIME();
      auto exit = FILETIME();
      auto system = FILETIME();
      auto user = FILETIME();
      if(!GetProcessTimes(
          GetCurrentProcess(), &creation, &exit, &system, &user)) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto user_ticks =
        (static_cast<std::uint64_t>(user.dwHighDateTime) << 32) |
          user.dwLowDateTime;
      auto system_ticks =
        (static_cast<std::uint64_t>(system.dwHighDateTime) << 32) |
          system.dwLowDateTime;
      return Usage(user_ticks / TICKS_PER_SECOND,
        system_ticks / TICKS_PER_SECOND, 0, 0);
    #else
      static constexpr auto MICROSECONDS_PER_SECOND = 1e6;
      auto usage = rusage();
      if(getrusage(RUSAGE_SELF, &usage) != 0) {
        throw std::system_error(errno, std::generic_category());
      }
      auto user = usage.ru_utime.tv_sec +
        usage.ru_utime.tv_usec / MICROSECONDS_PER_SECOND;
      auto system = usage.ru_stime.tv_sec +
        usage.ru_stime.tv_usec / MICROSECONDS_PER_SECOND;
      return Usage(user, system, static_cast<std::uint64_t>(usage.ru_nvcsw),
        static_cast<std::uint64_t>(usage.ru_nivcsw));
    #endif
  }

  inline std::uint64_t Recorder::count_threads() {
    #ifdef _WIN32
      auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
      if(snapshot == INVALID_HANDLE_VALUE) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto count = std::uint64_t(0);
      auto entry = THREADENTRY32();
      entry.dwSize = sizeof(entry);
      auto has_entry = Thread32First(snapshot, &entry);
      while(has_entry) {
        if(entry.th32OwnerProcessID == GetCurrentProcessId()) {
          ++count;
        }
        has_entry = Thread32Next(snapshot, &entry);
      }
      CloseHandle(snapshot);
      return count;
    #else
      return std::distance(
        std::filesystem::directory_iterator("/proc/self/task"),
        std::filesystem::directory_iterator());
    #endif
  }
}

#endif
