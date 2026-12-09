#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <print>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>
#ifdef _WIN32
  #include <WinSock2.h>
  #include <Windows.h>
#else
  #include <arpa/inet.h>
  #include <sched.h>
  #include <sys/mman.h>
  #include <sys/prctl.h>
  #include <sys/socket.h>
  #include <sys/wait.h>
  #include <unistd.h>
#endif
#include <tclap/CmdLine.h>
#include "Beam/Utilities/ReportException.hpp"
#include "NetworkProfiler/Datagram.hpp"
#include "NetworkProfiler/Recorder.hpp"
#include "NetworkProfiler/Report.hpp"
#include "NetworkProfiler/TcpMessageSender.hpp"
#include "NetworkProfiler/TcpReceiveBenchmark.hpp"
#include "NetworkProfiler/UdpReceiveBenchmark.hpp"
#include "Version.hpp"

using namespace Beam;
using namespace std::chrono;

namespace {
  const auto UDP_RECEIVE_BENCHMARK = std::string("udp_receive");
  const auto UDP_RECEIVE_ON_DEMAND_BENCHMARK =
    std::string("udp_receive_on_demand");
  const auto TCP_RECEIVE_BENCHMARK = std::string("tcp_receive");

  struct Settings {
    std::string m_benchmark;
    int m_processes;
    double m_rate;
    seconds m_duration;
    std::vector<int> m_processors;
    int m_port;
  };

  std::vector<int> parse_processors(const std::string& source) {
    auto processors = std::vector<int>();
    for(auto range : std::views::split(source, ',')) {
      auto text = std::string_view(range);
      auto separator = text.find('-');
      auto first = std::stoi(std::string(text.substr(0, separator)));
      auto last = first;
      if(separator != std::string_view::npos) {
        last = std::stoi(std::string(text.substr(separator + 1)));
      }
      for(auto i = first; i <= last; ++i) {
        processors.push_back(i);
      }
    }
    return processors;
  }

  Settings parse_settings(int argc, const char** argv) {
    auto command = TCLAP::CmdLine("", ' ', "1.0-r" NETWORK_PROFILER_VERSION
      "\nCopyright (C) 2026 Spire Trading Inc.");
    auto benchmark = TCLAP::ValueArg<std::string>("b", "benchmark",
      "The benchmark to run: udp_receive reads from a "
      "BufferedUdpSocketChannel, udp_receive_on_demand from a "
      "UdpSocketChannel, tcp_receive from a TcpSocketChannel.", true, "",
      "name");
    auto processes = TCLAP::ValueArg<int>("n", "processes",
      "Number of receiving processes, by default one per processor.", false,
      0, "count");
    auto rate = TCLAP::ValueArg<double>("r", "rate",
      "Datagrams sent per second across all processes.", false, 100000,
      "rate");
    auto duration = TCLAP::ValueArg<int>(
      "d", "duration", "Seconds to measure.", false, 20, "seconds");
    auto processors = TCLAP::ValueArg<std::string>("p", "processors",
      "Processors the receiving processes are confined to, such as "
      "0-7,24-31. The senders run wherever this program does.", false, "",
      "list");
    auto port = TCLAP::ValueArg<int>(
      "", "port", "First loopback port to receive on.", false, 42000, "port");
    command.add(benchmark);
    command.add(processes);
    command.add(rate);
    command.add(duration);
    command.add(processors);
    command.add(port);
    command.parse(argc, argv);
    auto settings = Settings(benchmark.getValue(), processes.getValue(),
      rate.getValue(), seconds(duration.getValue()),
      parse_processors(processors.getValue()), port.getValue());
    if(settings.m_benchmark != UDP_RECEIVE_BENCHMARK &&
        settings.m_benchmark != UDP_RECEIVE_ON_DEMAND_BENCHMARK &&
        settings.m_benchmark != TCP_RECEIVE_BENCHMARK) {
      throw std::runtime_error("The benchmark is not known.");
    }
    if(settings.m_processes == 0) {
      settings.m_processes = static_cast<int>(settings.m_processors.size());
    }
    if(settings.m_processes == 0) {
      settings.m_processes =
        static_cast<int>(std::thread::hardware_concurrency());
    }
    if(settings.m_processes < 1 || settings.m_rate <= 0 ||
        settings.m_duration < seconds(1)) {
      throw std::runtime_error(
        "The processes, rate and duration must be positive.");
    }
    return settings;
  }

  void run_benchmark(const Settings& settings, int index, Report& report,
      std::span<std::uint32_t> delays) {
    auto recorder = Recorder(settings.m_duration, report, delays);
    if(settings.m_benchmark == UDP_RECEIVE_BENCHMARK) {
      auto benchmark = UdpReceiveBenchmark<BufferedUdpSocketChannel>(
        settings.m_port + index, recorder);
      report.m_is_ready = true;
      benchmark.run();
    } else if(settings.m_benchmark == UDP_RECEIVE_ON_DEMAND_BENCHMARK) {
      auto benchmark = UdpReceiveBenchmark<UdpSocketChannel>(
        settings.m_port + index, recorder);
      report.m_is_ready = true;
      benchmark.run();
    } else {
      auto benchmark =
        TcpReceiveBenchmark(settings.m_port + index, recorder);
      report.m_is_ready = true;
      benchmark.run();
    }
  }

  void summarize(std::span<const Report> reports,
      std::span<const std::uint32_t> samples, std::size_t capacity) {
    auto delays = std::vector<std::uint32_t>();
    auto count = std::uint64_t(0);
    auto lost = std::uint64_t(0);
    auto threads = std::uint64_t(0);
    auto voluntary_switches = std::uint64_t(0);
    auto involuntary_switches = std::uint64_t(0);
    auto rate = 0.0;
    auto user = 0.0;
    auto system = 0.0;
    for(auto i = std::size_t(0); i != reports.size(); ++i) {
      auto& report = reports[i];
      auto worker = samples.subspan(i * capacity, report.m_count);
      delays.insert(delays.end(), worker.begin(), worker.end());
      count += report.m_count;
      lost += report.m_lost;
      threads += report.m_threads;
      voluntary_switches += report.m_voluntary_switches;
      involuntary_switches += report.m_involuntary_switches;
      rate += report.m_count / report.m_elapsed;
      user += report.m_user;
      system += report.m_system;
    }
    std::ranges::sort(delays);
    auto percentile = [&] (double fraction) {
      return delays[static_cast<std::size_t>(fraction * (delays.size() - 1))];
    };
    auto datagrams = static_cast<double>(count);
    #ifdef _WIN32
      std::println("processes={} threads={} rate={:.0f} lost={} "
        "user_us={:.1f} system_us={:.1f} median_us={} p90_us={} p99_us={} "
        "max_us={}", reports.size(), threads, rate, lost,
        1e6 * user / datagrams, 1e6 * system / datagrams, percentile(0.5),
        percentile(0.9), percentile(0.99), delays.back());
    #else
      std::println("processes={} threads={} rate={:.0f} lost={} user_us={:.1f} "
        "system_us={:.1f} voluntary_switches={:.2f} "
        "involuntary_switches={:.2f} median_us={} p90_us={} p99_us={} "
        "max_us={}", reports.size(), threads, rate, lost,
        1e6 * user / datagrams, 1e6 * system / datagrams,
        voluntary_switches / datagrams, involuntary_switches / datagrams,
        percentile(0.5), percentile(0.9), percentile(0.99), delays.back());
    #endif
  }

  #ifdef _WIN32
    constexpr auto TICK = milliseconds(1);
    constexpr auto WORKER_VARIABLE = L"NETWORK_PROFILER_WORKER";

    std::optional<int> load_index() {
      auto value = std::array<wchar_t, 16>();
      auto size = GetEnvironmentVariableW(
        WORKER_VARIABLE, value.data(), static_cast<DWORD>(value.size()));
      if(size == 0 || size >= value.size()) {
        return std::nullopt;
      }
      return std::stoi(value.data());
    }

    void* open_memory(
        const std::wstring& name, std::size_t size, bool is_worker) {
      auto mapping = HANDLE();
      if(is_worker) {
        mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
      } else {
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr,
          PAGE_READWRITE, static_cast<DWORD>(size >> 32),
          static_cast<DWORD>(size), name.c_str());
        if(mapping && GetLastError() == ERROR_ALREADY_EXISTS) {
          throw std::runtime_error("The port is used by another profile.");
        }
      }
      if(!mapping) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto memory = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0);
      if(!memory) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      return memory;
    }

    std::vector<GROUP_AFFINITY> make_affinities(
        const std::vector<int>& processors) {
      auto affinities = std::vector<GROUP_AFFINITY>();
      for(auto processor : processors) {
        auto group = WORD(0);
        auto number = static_cast<DWORD>(processor);
        while(group != GetActiveProcessorGroupCount() &&
            number >= GetActiveProcessorCount(group)) {
          number -= GetActiveProcessorCount(group);
          ++group;
        }
        if(group == GetActiveProcessorGroupCount()) {
          throw std::runtime_error("A processor is out of range.");
        }
        auto i = std::ranges::find(affinities, group, &GROUP_AFFINITY::Group);
        if(i == affinities.end()) {
          affinities.emplace_back();
          i = affinities.end() - 1;
          i->Group = group;
        }
        i->Mask |= KAFFINITY(1) << number;
      }
      return affinities;
    }

    HANDLE make_job(const Settings& settings) {
      auto job = CreateJobObjectW(nullptr, nullptr);
      if(!job) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto limits = JOBOBJECT_EXTENDED_LIMIT_INFORMATION();
      limits.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
      if(!SetInformationJobObject(
          job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto affinities = make_affinities(settings.m_processors);
      if(!affinities.empty() && !SetInformationJobObject(
          job, JobObjectGroupInformationEx, affinities.data(),
          static_cast<DWORD>(affinities.size() * sizeof(GROUP_AFFINITY)))) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      return job;
    }

    std::vector<HANDLE> launch(HANDLE job, int count) {
      auto path = std::wstring(32767, L'\0');
      if(GetModuleFileNameW(
          nullptr, path.data(), static_cast<DWORD>(path.size())) == 0) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto size = SIZE_T(0);
      InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
      auto buffer = std::vector<char>(size);
      auto attributes =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
      if(!InitializeProcThreadAttributeList(attributes, 1, 0, &size) ||
          !UpdateProcThreadAttribute(attributes, 0,
            PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof(job), nullptr,
            nullptr)) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto startup = STARTUPINFOEXW();
      startup.StartupInfo.cb = sizeof(startup);
      startup.lpAttributeList = attributes;
      auto workers = std::vector<HANDLE>();
      for(auto i = 0; i != count; ++i) {
        auto command = std::wstring(GetCommandLineW());
        auto worker = PROCESS_INFORMATION();
        if(!SetEnvironmentVariableW(
            WORKER_VARIABLE, std::to_wstring(i).c_str()) ||
            !CreateProcessW(path.c_str(), command.data(), nullptr, nullptr,
              TRUE, EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
              &startup.StartupInfo, &worker)) {
          throw std::system_error(GetLastError(), std::system_category());
        }
        CloseHandle(worker.hThread);
        workers.push_back(worker.hProcess);
      }
      DeleteProcThreadAttributeList(attributes);
      return workers;
    }

    void tick_loop(std::stop_token token, std::atomic_uint64_t& ticks) {
      auto timer = CreateWaitableTimerExW(nullptr, nullptr,
        CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
      if(!timer) {
        std::terminate();
      }
      auto next = steady_clock::now();
      while(!token.stop_requested()) {
        next += TICK;
        auto delay = duration_cast<duration<LONGLONG, std::ratio<1, 10000000>>>(
          next - steady_clock::now()).count();
        if(delay > 0) {
          auto expiry = LARGE_INTEGER();
          expiry.QuadPart = -delay;
          if(!SetWaitableTimer(timer, &expiry, 0, nullptr, nullptr, FALSE) ||
              WaitForSingleObject(timer, INFINITE) != WAIT_OBJECT_0) {
            std::terminate();
          }
        }
        ++ticks;
        ticks.notify_all();
      }
      CloseHandle(timer);
    }

    void send_loop(std::stop_token token, int port, double rate,
        const std::atomic_uint64_t& ticks) {
      constexpr auto PAYLOAD_SIZE = 120;
      auto descriptor = socket(AF_INET, SOCK_DGRAM, 0);
      auto address = sockaddr_in();
      address.sin_family = AF_INET;
      address.sin_port = htons(static_cast<std::uint16_t>(port));
      address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      auto payload = std::array<char, PAYLOAD_SIZE>();
      auto datagram = Datagram();
      auto owed = 0.0;
      auto tick = ticks.load();
      while(!token.stop_requested()) {
        owed += rate * duration<double>(TICK).count();
        while(owed >= 1) {
          owed -= 1;
          ++datagram.m_sequence;
          datagram.m_timestamp =
            steady_clock::now().time_since_epoch().count();
          std::memcpy(payload.data(), &datagram, sizeof(datagram));
          sendto(descriptor, payload.data(), PAYLOAD_SIZE, 0,
            reinterpret_cast<const sockaddr*>(&address), sizeof(address));
        }
        ticks.wait(tick);
        ++tick;
      }
      closesocket(descriptor);
    }

    void send_message_loop(std::stop_token token, int port, double rate,
        const std::atomic_uint64_t& ticks) {
      try {
        auto sender = TcpMessageSender(port, rate);
        auto owed = 0.0;
        auto tick = ticks.load();
        while(!token.stop_requested()) {
          owed += rate * duration<double>(TICK).count();
          while(owed >= 1) {
            owed -= 1;
            sender.send();
          }
          ticks.wait(tick);
          ++tick;
        }
      } catch(const EndOfFileException&) {}
    }

    int run_worker(const Settings& settings, int index, Report& report,
        std::span<std::uint32_t> delays) {
      try {
        run_benchmark(settings, index, report, delays);
      } catch(...) {
        report_current_exception();
        return -1;
      }
      return 0;
    }

    void wait(
        std::span<const Report> reports, std::span<const HANDLE> workers) {
      while(true) {
        auto is_ready = std::ranges::all_of(reports, [] (const auto& report) {
          return report.m_is_ready.load();
        });
        if(is_ready) {
          return;
        }
        auto is_running = std::ranges::all_of(workers, [] (auto worker) {
          return WaitForSingleObject(worker, 0) == WAIT_TIMEOUT;
        });
        if(!is_running) {
          throw std::runtime_error("A worker failed to start.");
        }
        std::this_thread::sleep_for(milliseconds(10));
      }
    }

    int profile(const Settings& settings) {
      auto capacity = static_cast<std::size_t>(1.5 * settings.m_rate /
        settings.m_processes * settings.m_duration.count()) + 4096;
      auto size = settings.m_processes *
        (sizeof(Report) + capacity * sizeof(std::uint32_t));
      auto index = load_index();
      auto memory = open_memory(L"NetworkProfiler." +
        std::to_wstring(settings.m_port), size, index.has_value());
      auto reports = std::span(static_cast<Report*>(memory),
        static_cast<std::size_t>(settings.m_processes));
      auto samples = std::span(static_cast<std::uint32_t*>(
        static_cast<void*>(reports.data() + reports.size())),
        reports.size() * capacity);
      if(index) {
        return run_worker(settings, *index, reports[*index],
          samples.subspan(*index * capacity, capacity));
      }
      std::uninitialized_value_construct_n(reports.data(), reports.size());
      auto data = WSADATA();
      auto error = WSAStartup(MAKEWORD(2, 2), &data);
      if(error != 0) {
        throw std::system_error(error, std::system_category());
      }
      auto job = make_job(settings);
      auto workers = launch(job, settings.m_processes);
      wait(reports, workers);
      auto ticks = std::atomic_uint64_t(0);
      auto ticker = std::jthread(&tick_loop, std::ref(ticks));
      auto senders = std::vector<std::jthread>();
      for(auto i = 0; i != settings.m_processes; ++i) {
        if(settings.m_benchmark == TCP_RECEIVE_BENCHMARK) {
          senders.emplace_back(&send_message_loop, settings.m_port + i,
            settings.m_rate / settings.m_processes, std::cref(ticks));
        } else {
          senders.emplace_back(&send_loop, settings.m_port + i,
            settings.m_rate / settings.m_processes, std::cref(ticks));
        }
      }
      auto is_complete = true;
      for(auto worker : workers) {
        auto status = DWORD(0);
        if(WaitForSingleObject(worker, INFINITE) != WAIT_OBJECT_0 ||
            !GetExitCodeProcess(worker, &status) || status != 0) {
          is_complete = false;
        }
        CloseHandle(worker);
      }
      senders.clear();
      ticker.request_stop();
      ticker.join();
      WSACleanup();
      if(!is_complete) {
        throw std::runtime_error("A worker failed.");
      }
      summarize(reports, samples, capacity);
      return 0;
    }
  #else
    void send_loop(std::stop_token token, int port, double rate) {
      constexpr auto TICK = milliseconds(1);
      constexpr auto PAYLOAD_SIZE = 120;
      auto descriptor = socket(AF_INET, SOCK_DGRAM, 0);
      auto address = sockaddr_in();
      address.sin_family = AF_INET;
      address.sin_port = htons(static_cast<std::uint16_t>(port));
      address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      auto payload = std::array<char, PAYLOAD_SIZE>();
      auto datagram = Datagram();
      auto owed = 0.0;
      auto next = steady_clock::now();
      while(!token.stop_requested()) {
        owed += rate * duration<double>(TICK).count();
        while(owed >= 1) {
          owed -= 1;
          ++datagram.m_sequence;
          datagram.m_timestamp = steady_clock::now().time_since_epoch().count();
          std::memcpy(payload.data(), &datagram, sizeof(datagram));
          sendto(descriptor, payload.data(), payload.size(), 0,
            reinterpret_cast<const sockaddr*>(&address), sizeof(address));
        }
        next += TICK;
        std::this_thread::sleep_until(next);
      }
      ::close(descriptor);
    }

    void send_message_loop(std::stop_token token, int port, double rate) {
      constexpr auto TICK = milliseconds(1);
      try {
        auto sender = TcpMessageSender(port, rate);
        auto owed = 0.0;
        auto next = steady_clock::now();
        while(!token.stop_requested()) {
          owed += rate * duration<double>(TICK).count();
          while(owed >= 1) {
            owed -= 1;
            sender.send();
          }
          next += TICK;
          std::this_thread::sleep_until(next);
        }
      } catch(const EndOfFileException&) {}
    }

    int run_worker(const Settings& settings, int index, Report& report,
        std::span<std::uint32_t> delays) {
      try {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if(!settings.m_processors.empty()) {
          auto processors = cpu_set_t();
          CPU_ZERO(&processors);
          for(auto processor : settings.m_processors) {
            CPU_SET(processor, &processors);
          }
          if(sched_setaffinity(0, sizeof(processors), &processors) != 0) {
            throw std::system_error(errno, std::generic_category());
          }
        }
        run_benchmark(settings, index, report, delays);
      } catch(...) {
        report_current_exception();
        return -1;
      }
      return 0;
    }

    void wait(std::span<const Report> reports) {
      while(true) {
        auto is_ready = std::ranges::all_of(reports, [] (const auto& report) {
          return report.m_is_ready.load();
        });
        if(is_ready) {
          return;
        }
        if(waitpid(-1, nullptr, WNOHANG) != 0) {
          throw std::runtime_error("A worker failed to start.");
        }
        std::this_thread::sleep_for(milliseconds(10));
      }
    }

    int profile(const Settings& settings) {
      auto capacity = static_cast<std::size_t>(1.5 * settings.m_rate /
        settings.m_processes * settings.m_duration.count()) + 4096;
      auto size = settings.m_processes *
        (sizeof(Report) + capacity * sizeof(std::uint32_t));
      auto memory = mmap(nullptr, size, PROT_READ | PROT_WRITE,
        MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
      if(memory == MAP_FAILED) {
        throw std::system_error(errno, std::generic_category());
      }
      auto reports = std::span(static_cast<Report*>(memory),
        static_cast<std::size_t>(settings.m_processes));
      std::uninitialized_value_construct_n(reports.data(), reports.size());
      auto samples = std::span(static_cast<std::uint32_t*>(
        static_cast<void*>(reports.data() + reports.size())),
        reports.size() * capacity);
      auto workers = std::vector<pid_t>();
      for(auto i = 0; i != settings.m_processes; ++i) {
        auto worker = fork();
        if(worker == -1) {
          throw std::system_error(errno, std::generic_category());
        }
        if(worker == 0) {
          return run_worker(
            settings, i, reports[i], samples.subspan(i * capacity, capacity));
        }
        workers.push_back(worker);
      }
      wait(reports);
      auto senders = std::vector<std::jthread>();
      for(auto i = 0; i != settings.m_processes; ++i) {
        if(settings.m_benchmark == TCP_RECEIVE_BENCHMARK) {
          senders.emplace_back(&send_message_loop, settings.m_port + i,
            settings.m_rate / settings.m_processes);
        } else {
          senders.emplace_back(&send_loop, settings.m_port + i,
            settings.m_rate / settings.m_processes);
        }
      }
      auto is_complete = true;
      for(auto worker : workers) {
        auto status = 0;
        if(waitpid(worker, &status, 0) != worker || !WIFEXITED(status) ||
            WEXITSTATUS(status) != 0) {
          is_complete = false;
        }
      }
      senders.clear();
      if(!is_complete) {
        throw std::runtime_error("A worker failed.");
      }
      summarize(reports, samples, capacity);
      return 0;
    }
  #endif
}

int main(int argc, const char** argv) {
  try {
    return profile(parse_settings(argc, argv));
  } catch(...) {
    report_current_exception();
    return -1;
  }
}
