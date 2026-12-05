#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <print>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <vector>
#include <arpa/inet.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <tclap/CmdLine.h>
#include "Beam/IO/SharedBuffer.hpp"
#include "Beam/Network/UdpSocketChannel.hpp"
#include "Beam/Queues/Queue.hpp"
#include "Beam/Routines/RoutineHandler.hpp"
#include "Beam/Routines/Scheduler.hpp"
#include "Beam/Utilities/ReportException.hpp"
#include "Version.hpp"

using namespace Beam;
using namespace std::chrono;

namespace {
  struct Settings {
    int m_processes;
    double m_rate;
    seconds m_duration;
    std::vector<int> m_processors;
    int m_port;
  };

  struct Report {
    std::atomic_bool m_is_ready;
    std::uint64_t m_count;
    std::uint64_t m_lost;
    std::uint64_t m_threads;
    std::uint64_t m_voluntary_switches;
    std::uint64_t m_involuntary_switches;
    double m_elapsed;
    double m_user;
    double m_system;
  };

  struct Datagram {
    std::uint64_t m_sequence;
    std::int64_t m_timestamp;
    std::uint32_t m_key;
  };

  class Clock {
    public:
      steady_clock::time_point get_time() const;

    private:
      mutable std::mutex m_mutex;
  };

  class Pipeline {
    public:
      Pipeline(int port, seconds duration, Report& report,
        std::span<std::uint32_t> delays);

      void run();

    private:
      struct Entry {
        SharedBuffer m_buffer;
        steady_clock::time_point m_timestamp;
      };
      seconds m_duration;
      Report* m_report;
      std::span<std::uint32_t> m_delays;
      BufferedUdpSocketChannel m_channel;
      Clock m_clock;
      Queue<Entry> m_packets;
      Queue<Entry> m_messages;
      mutable std::mutex m_state_mutex;
      mutable std::mutex m_publish_mutex;
      std::unordered_map<std::uint32_t, std::uint64_t> m_updates;
      RoutineHandler m_read_loop;
      RoutineHandler m_build_loop;
      RoutineHandler m_publish_loop;
      std::jthread m_sample_loop;

      void read_loop();
      void build_loop();
      void publish_loop();
      void sample_loop(std::stop_token token);
  };

  double to_seconds(const timeval& time) {
    return time.tv_sec + time.tv_usec / 1e6;
  }

  UdpSocketOptions make_socket_options() {
    auto options = UdpSocketOptions();
    options.m_receive_buffer_size = 4 * 1024 * 1024;
    return options;
  }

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
    auto command = TCLAP::CmdLine("", ' ', "1.0-r" MUTEX_PROFILER_VERSION
      "\nCopyright (C) 2026 Spire Trading Inc.");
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
    command.add(processes);
    command.add(rate);
    command.add(duration);
    command.add(processors);
    command.add(port);
    command.parse(argc, argv);
    auto settings = Settings(processes.getValue(), rate.getValue(),
      seconds(duration.getValue()), parse_processors(processors.getValue()),
      port.getValue());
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

  void send_loop(std::stop_token token, int port, double rate) {
    constexpr auto TICK = milliseconds(1);
    constexpr auto KEY_COUNT = 2000;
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
        datagram.m_key =
          static_cast<std::uint32_t>(datagram.m_sequence % KEY_COUNT);
        std::memcpy(payload.data(), &datagram, sizeof(datagram));
        sendto(descriptor, payload.data(), payload.size(), 0,
          reinterpret_cast<const sockaddr*>(&address), sizeof(address));
      }
      next += TICK;
      std::this_thread::sleep_until(next);
    }
    ::close(descriptor);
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
      auto pipeline = Pipeline(
        settings.m_port + index, settings.m_duration, report, delays);
      pipeline.run();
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
    std::println("processes={} threads={} rate={:.0f} lost={} user_us={:.1f} "
      "system_us={:.1f} voluntary_switches={:.2f} "
      "involuntary_switches={:.2f} median_us={} p90_us={} p99_us={} max_us={}",
      reports.size(), threads, rate, lost, 1e6 * user / datagrams,
      1e6 * system / datagrams, voluntary_switches / datagrams,
      involuntary_switches / datagrams, percentile(0.5), percentile(0.9),
      percentile(0.99), delays.back());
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
      senders.emplace_back(&send_loop, settings.m_port + i,
        settings.m_rate / settings.m_processes);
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

  steady_clock::time_point Clock::get_time() const {
    auto lock = std::lock_guard(m_mutex);
    return steady_clock::now();
  }

  Pipeline::Pipeline(int port, seconds duration, Report& report,
    std::span<std::uint32_t> delays)
    : m_duration(duration),
      m_report(&report),
      m_delays(delays),
      m_channel(IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
        IpAddress("127.0.0.1", static_cast<unsigned short>(port)),
        make_socket_options()) {}

  void Pipeline::run() {
    m_read_loop = spawn(std::bind_front(&Pipeline::read_loop, this));
    m_build_loop = spawn(std::bind_front(&Pipeline::build_loop, this));
    m_publish_loop = spawn(std::bind_front(&Pipeline::publish_loop, this));
    m_sample_loop =
      std::jthread(std::bind_front(&Pipeline::sample_loop, this));
    m_report->m_is_ready = true;
    m_publish_loop.wait();
    m_sample_loop.request_stop();
    m_channel.get_connection().close();
    m_read_loop.wait();
    m_build_loop.wait();
    m_sample_loop.join();
  }

  void Pipeline::read_loop() {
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

  void Pipeline::build_loop() {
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

  void Pipeline::publish_loop() {
    auto usage = rusage();
    auto start = steady_clock::time_point();
    auto first = std::uint64_t(0);
    auto last = std::uint64_t(0);
    auto count = std::size_t(0);
    while(count != m_delays.size()) {
      auto entry = m_messages.pop();
      auto datagram = Datagram();
      std::memcpy(&datagram, entry.m_buffer.get_data(), sizeof(datagram));
      m_clock.get_time();
      {
        auto lock = std::lock_guard(m_publish_mutex);
        m_updates[datagram.m_key] = datagram.m_sequence;
      }
      auto now = steady_clock::now();
      if(count == 0) {
        getrusage(RUSAGE_SELF, &usage);
        start = now;
        first = datagram.m_sequence;
      }
      last = std::max(last, datagram.m_sequence);
      auto sent =
        steady_clock::time_point(steady_clock::duration(datagram.m_timestamp));
      auto delay = duration_cast<microseconds>(now - sent).count();
      m_delays[count] = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
        delay, 0, std::numeric_limits<std::uint32_t>::max()));
      ++count;
      if(now - start >= m_duration) {
        break;
      }
    }
    auto final_usage = rusage();
    getrusage(RUSAGE_SELF, &final_usage);
    m_report->m_count = count;
    m_report->m_lost = last - first + 1 - count;
    m_report->m_threads = std::distance(
      std::filesystem::directory_iterator("/proc/self/task"),
      std::filesystem::directory_iterator());
    m_report->m_voluntary_switches = final_usage.ru_nvcsw - usage.ru_nvcsw;
    m_report->m_involuntary_switches = final_usage.ru_nivcsw - usage.ru_nivcsw;
    m_report->m_elapsed =
      duration<double>(steady_clock::now() - start).count();
    m_report->m_user =
      to_seconds(final_usage.ru_utime) - to_seconds(usage.ru_utime);
    m_report->m_system =
      to_seconds(final_usage.ru_stime) - to_seconds(usage.ru_stime);
  }

  void Pipeline::sample_loop(std::stop_token token) {
    while(!token.stop_requested()) {
      std::this_thread::sleep_for(milliseconds(100));
      auto updates = std::unordered_map<std::uint32_t, std::uint64_t>();
      auto lock = std::lock_guard(m_publish_mutex);
      updates.swap(m_updates);
    }
  }
}

int main(int argc, const char** argv) {
  try {
    return profile(parse_settings(argc, argv));
  } catch(...) {
    report_current_exception();
    return -1;
  }
}
