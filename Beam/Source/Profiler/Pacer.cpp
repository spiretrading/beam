#include "Beam/Profiler/Pacer.hpp"
#ifdef _WIN32
  #include <exception>
  #include <ratio>
  #include <Windows.h>
#else
  #include <thread>
#endif

using namespace Beam;
using namespace std::chrono;

#ifdef _WIN32
  Pacer::Pacer(double rate)
      : m_rate(rate),
        m_timer(CreateWaitableTimerExW(nullptr, nullptr,
          CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {
    if(!m_timer) {
      std::terminate();
    }
  }

  Pacer::~Pacer() {
    CloseHandle(m_timer);
  }

  void Pacer::wait(steady_clock::time_point position) {
    auto delay = duration_cast<duration<LONGLONG, std::ratio<1, 10000000>>>(
      position - steady_clock::now()).count();
    if(delay > 0) {
      auto expiry = LARGE_INTEGER();
      expiry.QuadPart = -delay;
      if(!SetWaitableTimer(m_timer, &expiry, 0, nullptr, nullptr, FALSE) ||
          WaitForSingleObject(m_timer, INFINITE) != WAIT_OBJECT_0) {
        std::terminate();
      }
    }
  }
#else
  Pacer::Pacer(double rate)
    : m_rate(rate) {}

  Pacer::~Pacer() {}

  void Pacer::wait(steady_clock::time_point position) {
    std::this_thread::sleep_until(position);
  }
#endif
