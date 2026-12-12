#ifndef BEAM_PROFILER_WORKER_PROFILE_HPP
#define BEAM_PROFILER_WORKER_PROFILE_HPP
#include <chrono>
#include <functional>
#include <stop_token>
#include <vector>
#include <tclap/CmdLine.h>
#include "Beam/Profiler/Recorder.hpp"

namespace Beam {

  /** Stores the settings of a profile whose workers each run in a process. */
  struct WorkerSettings {

    /** The number of worker processes. */
    int m_processes;

    /** The number of messages sent per second across all workers. */
    double m_rate;

    /** The length of time each worker records for. */
    std::chrono::seconds m_duration;

    /** The processors the workers are confined to, all of them if empty. */
    std::vector<int> m_processors;

    /** The loopback port of the first worker, each worker taking the next. */
    int m_port;
  };

  /**
   * The type of function a worker runs to receive messages until its Recorder
   * is complete.
   * @param port The loopback port to receive on.
   * @param recorder Records every message received.
   */
  using WorkerFunction = std::function<void (int port, Recorder& recorder)>;

  /**
   * The type of function a thread runs to send messages to a worker until
   * asked to stop.
   * @param token Requests the stop.
   * @param port The worker's loopback port.
   * @param rate The number of messages to send per second.
   */
  using SenderFunction =
    std::function<void (std::stop_token token, int port, double rate)>;

  /**
   * Parses the WorkerSettings from a command line.
   * @param command The command line, including any arguments specific to the
   *        profile.
   * @param argc The number of arguments passed to the program.
   * @param argv The arguments passed to the program.
   */
  WorkerSettings parse_worker_settings(
    TCLAP::CmdLine& command, int argc, const char** argv);

  /**
   * Sends datagrams to a worker until asked to stop.
   * @param token Requests the stop.
   * @param port The worker's loopback port.
   * @param rate The number of datagrams to send per second.
   */
  void send_datagrams(std::stop_token token, int port, double rate);

  /**
   * Runs a profile and prints a summary of what its workers recorded.
   * @param settings The profile's settings.
   * @param worker The function every worker runs.
   * @param sender The function sending messages to each worker.
   * @return The program's exit code.
   */
  int profile(const WorkerSettings& settings, const WorkerFunction& worker,
    const SenderFunction& sender);
}

#endif
