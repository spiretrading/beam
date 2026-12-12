#ifndef BEAM_PROFILER_PACER_HPP
#define BEAM_PROFILER_PACER_HPP
#include <chrono>
#include <concepts>
#include <stop_token>

namespace Beam {

  /** Paces the messages a sender sends, tick by tick. */
  class Pacer {
    public:

      /** The length of a tick. */
      static constexpr auto INTERVAL = std::chrono::milliseconds(1);

      /**
       * Constructs a Pacer.
       * @param rate The number of messages due per second.
       */
      explicit Pacer(double rate);

      ~Pacer();

      /**
       * Sends every message that comes due, tick by tick, until asked to stop.
       * @param token Requests the stop.
       * @param send Called once per message due.
       */
      template<std::invocable F>
      void run(std::stop_token token, F send);

    private:
      double m_rate;
      #ifdef _WIN32
        void* m_timer;
      #endif

      Pacer(const Pacer&) = delete;
      Pacer& operator =(const Pacer&) = delete;
      void wait(std::chrono::steady_clock::time_point position);
  };

  template<std::invocable F>
  void Pacer::run(std::stop_token token, F send) {
    auto owed = 0.0;
    auto position = std::chrono::steady_clock::now();
    while(!token.stop_requested()) {
      owed += m_rate * std::chrono::duration<double>(INTERVAL).count();
      while(owed >= 1) {
        owed -= 1;
        send();
      }
      position += INTERVAL;
      wait(position);
    }
  }
}

#endif
