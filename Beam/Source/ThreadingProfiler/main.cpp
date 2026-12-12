#include <chrono>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <tclap/CmdLine.h>
#include "Beam/Profiler/WorkerProfile.hpp"
#include "Beam/ThreadingProfiler/MutexBenchmark.hpp"
#include "Beam/ThreadingProfiler/MutexConvoyBenchmark.hpp"
#include "Beam/Utilities/ReportException.hpp"

using namespace Beam;
using namespace std::chrono;

namespace {
  const auto MUTEX_BENCHMARK = std::string("mutex");
  const auto MUTEX_CONVOY_BENCHMARK = std::string("mutex_convoy");
  const auto BENCHMARK_DESCRIPTION = std::string(
    "The benchmark to run: mutex hands datagrams between routines through "
    "queues and mutexes, mutex_convoy publishes messages from workers "
    "locking the same mutexes. Each has its own arguments, listed by naming "
    "the benchmark along with --help.");

  std::string find_benchmark(int argc, const char** argv) {
    for(auto i = 1; i < argc - 1; ++i) {
      auto argument = std::string_view(argv[i]);
      if(argument == "-b" || argument == "--benchmark") {
        return argv[i + 1];
      }
    }
    return std::string();
  }

  void run_mutex_benchmark(int port, Recorder& recorder) {
    auto benchmark = MutexBenchmark(port, recorder);
    benchmark.run();
  }

  int profile_mutex(int argc, const char** argv) {
    auto command = TCLAP::CmdLine("");
    auto benchmark = TCLAP::ValueArg<std::string>(
      "b", "benchmark", BENCHMARK_DESCRIPTION, true, "", "name");
    command.add(benchmark);
    auto settings = parse_worker_settings(command, argc, argv);
    if(benchmark.getValue() != MUTEX_BENCHMARK) {
      throw std::runtime_error("The benchmark is not known.");
    }
    return profile(settings, &run_mutex_benchmark, &send_datagrams);
  }

  std::vector<MutexConvoyBenchmark::Stage> parse_stages(
      const std::string& source) {
    auto stages = std::vector<MutexConvoyBenchmark::Stage>();
    for(auto range : std::views::split(source, ',')) {
      auto text = std::string_view(range);
      auto separator = text.find(':');
      if(separator == std::string_view::npos) {
        throw std::runtime_error("A stage must be written as rate:seconds.");
      }
      stages.emplace_back(std::stod(std::string(text.substr(0, separator))),
        seconds(std::stoi(std::string(text.substr(separator + 1)))));
      if(stages.back().m_rate < 0 || stages.back().m_duration < seconds(1)) {
        throw std::runtime_error(
          "A stage needs a rate of at least zero and a positive duration.");
      }
    }
    return stages;
  }

  int profile_mutex_convoy(int argc, const char** argv) {
    auto command = TCLAP::CmdLine("");
    auto benchmark = TCLAP::ValueArg<std::string>(
      "b", "benchmark", BENCHMARK_DESCRIPTION, true, "", "name");
    auto workers = TCLAP::ValueArg<int>("n", "workers",
      "Number of workers publishing messages.", false, 5, "count");
    auto locks = TCLAP::ValueArg<int>("l", "locks",
      "Number of mutexes shared by all workers that each message locks.",
      false, 6, "count");
    auto work = TCLAP::ValueArg<int>("w", "work",
      "Nanoseconds each message spends outside of any mutex.", false, 2000,
      "nanoseconds");
    auto stages = TCLAP::ValueArg<std::string>("s", "stages",
      "Messages per second across all workers and the seconds to hold that "
      "rate, such as 200000:10,800000:3,200000:20.", false,
      "200000:10,800000:3,200000:20,20000:10,200000:10", "list");
    auto threads = TCLAP::SwitchArg("t", "threads",
      "Run each worker on its own thread rather than as a routine.");
    command.add(benchmark);
    command.add(workers);
    command.add(locks);
    command.add(work);
    command.add(stages);
    command.add(threads);
    command.parse(argc, argv);
    auto settings = MutexConvoyBenchmark::Settings(workers.getValue(),
      locks.getValue(), nanoseconds(work.getValue()), threads.getValue(),
      parse_stages(stages.getValue()));
    if(settings.m_workers < 1 || settings.m_locks < 1 ||
        settings.m_work < nanoseconds(0)) {
      throw std::runtime_error("The workers and locks must be positive.");
    }
    auto convoy = MutexConvoyBenchmark(std::move(settings));
    convoy.run();
    return 0;
  }
}

int main(int argc, const char** argv) {
  try {
    if(find_benchmark(argc, argv) == MUTEX_CONVOY_BENCHMARK) {
      return profile_mutex_convoy(argc, argv);
    }
    return profile_mutex(argc, argv);
  } catch(...) {
    report_current_exception();
    return -1;
  }
}
