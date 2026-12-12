#include "Beam/Profiler/Usage.hpp"
#include <cerrno>
#include <system_error>
#ifdef _WIN32
  #include <chrono>
  #include <WinSock2.h>
  #include <Windows.h>
  #include <TlHelp32.h>
#else
  #include <filesystem>
  #include <iterator>
  #include <sys/resource.h>
#endif

using namespace Beam;

#ifdef _WIN32
  namespace {
    const auto START_CYCLES = ReadTimeStampCounter();
    const auto START_TIME = std::chrono::steady_clock::now();

    double load_cycle_rate() {
      static auto rate = (ReadTimeStampCounter() - START_CYCLES) /
        std::chrono::duration<double>(
          std::chrono::steady_clock::now() - START_TIME).count();
      return rate;
    }
  }
#endif

Usage Beam::load_usage() {
  #ifdef _WIN32
    static constexpr auto TICKS_PER_SECOND = 1e7;
    auto creation = FILETIME();
    auto exit = FILETIME();
    auto system = FILETIME();
    auto user = FILETIME();
    auto cycles = ULONG64();
    if(!GetProcessTimes(
        GetCurrentProcess(), &creation, &exit, &system, &user) ||
        !QueryProcessCycleTime(GetCurrentProcess(), &cycles)) {
      throw std::system_error(GetLastError(), std::system_category());
    }
    auto system_ticks =
      (static_cast<std::uint64_t>(system.dwHighDateTime) << 32) |
        system.dwLowDateTime;
    auto system_time = system_ticks / TICKS_PER_SECOND;
    return Usage(cycles / load_cycle_rate() - system_time, system_time, 0, 0);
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

std::uint64_t Beam::count_threads() {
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
