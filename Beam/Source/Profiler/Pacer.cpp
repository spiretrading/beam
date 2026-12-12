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
  namespace {
    struct Timer {
      HANDLE m_handle;

      Timer() noexcept;
      ~Timer();
    };

    Timer::Timer() noexcept
        : m_handle(CreateWaitableTimerExW(nullptr, nullptr,
            CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {
      if(!m_handle) {
        std::terminate();
      }
    }

    Timer::~Timer() {
      CloseHandle(m_handle);
    }
  }

  void Pacer::wait(steady_clock::time_point position) {
    static thread_local auto timer = Timer();
    auto delay = duration_cast<duration<LONGLONG, std::ratio<1, 10000000>>>(
      position - steady_clock::now()).count();
    if(delay > 0) {
      auto expiry = LARGE_INTEGER();
      expiry.QuadPart = -delay;
      if(!SetWaitableTimer(
          timer.m_handle, &expiry, 0, nullptr, nullptr, FALSE) ||
          WaitForSingleObject(timer.m_handle, INFINITE) != WAIT_OBJECT_0) {
        std::terminate();
      }
    }
  }
#else
  void Pacer::wait(steady_clock::time_point position) {
    std::this_thread::sleep_until(position);
  }
#endif

Pacer::Pacer(double rate)
  : m_rate(rate) {}
