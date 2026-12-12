#ifndef BEAM_WINDOWS_MUTEX_HPP
#define BEAM_WINDOWS_MUTEX_HPP
#if defined(_MSC_VER) && defined(_DLL)
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <system_error>
#include <Windows.h>
#include <TlHelp32.h>
#include <boost/intrusive/list.hpp>
#include <boost/intrusive/set.hpp>
#include "Beam/Threading/NativeConditionVariable.hpp"
#include "Beam/Utilities/DllExport.hpp"

namespace Beam {
  class Routine;
}

namespace Beam::Details {
  class BEAM_EXPORT_DLL WindowsMutex {
    public:

      /**
       * Enables routine-aware mutexes, condition variable waits, and one-time
       * initialization in loaded modules using this MSVC CRT.
       * Must be called before dispatching routines.
       */
      static void initialize();

    private:
      static constexpr auto LOCKED = std::uintptr_t(1);
      static constexpr auto HAS_WAITERS = std::uintptr_t(2);
      static constexpr auto HANDOFF = std::uintptr_t(4);
      static constexpr auto ENTER_SPIN_COUNT = 4096;
      static constexpr auto ACQUIRE_SPIN_COUNT = 32;
      static constexpr auto ACQUIRE_SPIN_INTERVAL =
        std::chrono::nanoseconds(40);
      static constexpr auto LOCK_SPIN_COUNT = 512;
      static constexpr auto HANDOFF_DELAY = std::chrono::milliseconds(1);
      static constexpr auto RESUME_TIMEOUT = std::chrono::milliseconds(1);
      struct Waiter {
        PSRWLOCK m_mutex;
        Routine* m_routine;
        DWORD m_thread;
        Waiter* m_next;
        Waiter* m_successor;
        Waiter* m_tail;
        NativeConditionVariable m_notification;
        std::atomic_bool m_is_notified;
        bool m_is_suspended;
        std::chrono::steady_clock::time_point m_start;
      };
      struct alignas(64) Bucket {
        NativeMutex m_mutex = NativeMutex();
        Waiter* m_waiters = nullptr;
      };
      struct ConditionWaiter {
        PCONDITION_VARIABLE m_condition;
        PSRWLOCK m_mutex;
        Routine* m_routine;
        ConditionWaiter* m_next;
        ConditionWaiter* m_previous;
        NativeConditionVariable m_notification;
        bool m_is_notified;
        bool m_is_expired;
        bool m_is_detached;
        std::chrono::steady_clock::time_point m_deadline;
        ConditionWaiter* m_successor;
        ConditionWaiter* m_tail;
        boost::intrusive::set_member_hook<> m_hook;
        boost::intrusive::list_member_hook<> m_resume_hook;

        ConditionWaiter(
          PCONDITION_VARIABLE condition, PSRWLOCK mutex, Routine* routine);
      };
      struct DeadlineOrder {
        bool operator ()(
          const ConditionWaiter& left, const ConditionWaiter& right) const;
      };
      struct MutexOrder {
        bool operator ()(
          const ConditionWaiter& left, const ConditionWaiter& right) const;
      };
      using Hook = boost::intrusive::member_hook<ConditionWaiter,
        boost::intrusive::set_member_hook<>, &ConditionWaiter::m_hook>;
      using DeadlineSet = boost::intrusive::multiset<
        ConditionWaiter, Hook, boost::intrusive::compare<DeadlineOrder>>;
      using ExpiredSet = boost::intrusive::set<
        ConditionWaiter, Hook, boost::intrusive::compare<MutexOrder>>;
      using ResumeList = boost::intrusive::list<ConditionWaiter,
        boost::intrusive::member_hook<ConditionWaiter,
          boost::intrusive::list_member_hook<>,
          &ConditionWaiter::m_resume_hook>>;
      struct alignas(64) ConditionBucket {
        NativeMutex m_mutex = NativeMutex();
        ConditionWaiter* m_waiters = nullptr;
        ConditionWaiter* m_last = nullptr;
        std::atomic_size_t m_count = 0;
      };
      struct OnceWaiter {
        PINIT_ONCE m_once;
        Routine* m_routine;
        OnceWaiter* m_next;
        NativeConditionVariable m_notification;
        bool m_is_notified;
      };
      struct OnceBucket {
        NativeMutex m_mutex = NativeMutex();
        OnceWaiter* m_waiters = nullptr;
      };
      struct State {
        decltype(&_Mtx_lock) m_lock = reinterpret_cast<decltype(&_Mtx_lock)>(
          GetProcAddress(get_runtime(), "_Mtx_lock"));
        decltype(&_Mtx_trylock) m_try_lock =
          reinterpret_cast<decltype(&_Mtx_trylock)>(
            GetProcAddress(get_runtime(), "_Mtx_trylock"));
        decltype(&_Mtx_unlock) m_unlock =
          reinterpret_cast<decltype(&_Mtx_unlock)>(
            GetProcAddress(get_runtime(), "_Mtx_unlock"));
        decltype(&_Cnd_wait) m_wait = reinterpret_cast<decltype(&_Cnd_wait)>(
          GetProcAddress(get_runtime(), "_Cnd_wait"));
        decltype(&SleepConditionVariableSRW) m_sleep =
          reinterpret_cast<decltype(&SleepConditionVariableSRW)>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
              "SleepConditionVariableSRW"));
        decltype(&WakeConditionVariable) m_notify_one =
          reinterpret_cast<decltype(&WakeConditionVariable)>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
              "WakeConditionVariable"));
        decltype(&WakeAllConditionVariable) m_notify_all =
          reinterpret_cast<decltype(&WakeAllConditionVariable)>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
              "WakeAllConditionVariable"));
        decltype(&InitOnceBeginInitialize) m_begin =
          reinterpret_cast<decltype(&InitOnceBeginInitialize)>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
              "InitOnceBeginInitialize"));
        decltype(&InitOnceComplete) m_complete =
          reinterpret_cast<decltype(&InitOnceComplete)>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
              "InitOnceComplete"));
        std::array<Bucket, 64> m_buckets;
        std::array<ConditionBucket, 64> m_conditions;
        std::array<OnceBucket, 64> m_initializers;
        int m_pause_count = measure_pause_count();
      };
      struct Timer {
        NativeMutex m_mutex;
        DeadlineSet m_deadlines;
        ExpiredSet m_expired;
        ResumeList m_resumed;
        HANDLE m_handle = nullptr;
        std::chrono::steady_clock::time_point m_expiry =
          std::chrono::steady_clock::time_point::max();
      };
      class Guard {
        public:
          Guard() noexcept;
          ~Guard();

        private:
          bool m_previous;
      };
      static HMODULE get_runtime();
      static int measure_pause_count();
      static State& get_state();
      static Timer& get_timer();
      static bool& is_entered();
      static Routine* get_routine();
      static PSRWLOCK get_lock(_Mtx_t mutex);
      static _Mtx_t get_owner(PSRWLOCK mutex, Routine& routine);
      static Bucket& get_bucket(PSRWLOCK mutex);
      static ConditionBucket& get_bucket(PCONDITION_VARIABLE condition);
      static OnceBucket& get_bucket(PINIT_ONCE once);
      static std::uintptr_t enter(_Mtx_t mutex);
      static void leave(_Mtx_t mutex, std::uintptr_t state);
      static void link(ConditionBucket& bucket, ConditionWaiter& waiter);
      static void append(ConditionBucket& bucket, ConditionWaiter& waiter);
      static void unlink(ConditionBucket& bucket, ConditionWaiter& waiter);
      static Waiter** get_head(Bucket& bucket, PSRWLOCK mutex);
      static Routine* notify(Waiter* head);
      static bool is_recursive_owner(_Mtx_t mutex, Routine& routine);
      static _Thrd_result acquire(_Mtx_t mutex, Routine& routine);
      static _Thrd_result acquire(
        _Mtx_t mutex, Routine* routine, std::uintptr_t& state, bool selected);
      __declspec(noinline) static _Thrd_result lock(
        _Mtx_t mutex, Routine* routine);
      __declspec(noinline) static void handoff(
        _Mtx_t mutex, std::uintptr_t state);
      static _Thrd_result __cdecl lock(_Mtx_t mutex) noexcept;
      static _Thrd_result __cdecl try_lock(_Mtx_t mutex) noexcept;
      static _Thrd_result __cdecl unlock(_Mtx_t mutex) noexcept;
      static _Thrd_result __cdecl wait(_Cnd_t condition, _Mtx_t mutex) noexcept;
      static BOOL WINAPI sleep(PCONDITION_VARIABLE condition, PSRWLOCK mutex,
        DWORD timeout, ULONG flags) noexcept;
      static BOOL wait(PCONDITION_VARIABLE condition, PSRWLOCK mutex,
        DWORD timeout, ULONG flags, Routine* routine, _Mtx_t owner) noexcept;
      __declspec(noinline) static void notify(
        PCONDITION_VARIABLE condition, bool all) noexcept;
      static void WINAPI notify_one(PCONDITION_VARIABLE condition) noexcept;
      static void WINAPI notify_all(PCONDITION_VARIABLE condition) noexcept;
      static BOOL WINAPI begin(PINIT_ONCE once, DWORD flags, PBOOL pending,
        PVOID* context) noexcept;
      static BOOL WINAPI complete(
        PINIT_ONCE once, DWORD flags, PVOID context) noexcept;
      static void arm(Timer& timer);
      static void expire(
        Timer& timer, ConditionWaiter& waiter, ConditionWaiter*& routines);
      static void watch(Timer& timer, ConditionWaiter& waiter);
      static ConditionWaiter* advance(Timer& timer, ConditionWaiter& waiter);
      static void release(Timer& timer, ConditionWaiter& waiter);
      static DWORD WINAPI run_timer(LPVOID parameter);
      static void patch(HMODULE module);
  };
}

#include "Beam/Routines/Routine.hpp"

namespace Beam::Details {

  inline void WindowsMutex::initialize() {
    static auto initialized = [] {
      auto& state = get_state();
      if(!state.m_lock || !state.m_try_lock || !state.m_unlock ||
          !state.m_wait || !state.m_sleep || !state.m_notify_one ||
          !state.m_notify_all || !state.m_begin || !state.m_complete) {
        throw std::system_error(ERROR_PROC_NOT_FOUND, std::system_category());
      }
      static_cast<void>(NativeConditionVariable());
      auto module = HMODULE();
      if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
          GET_MODULE_HANDLE_EX_FLAG_PIN,
          reinterpret_cast<LPCSTR>(
            static_cast<decltype(&_Mtx_lock)>(&lock)), &module)) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      auto snapshot = CreateToolhelp32Snapshot(
        TH32CS_SNAPMODULE, GetCurrentProcessId());
      while(snapshot == INVALID_HANDLE_VALUE &&
          GetLastError() == ERROR_BAD_LENGTH) {
        snapshot = CreateToolhelp32Snapshot(
          TH32CS_SNAPMODULE, GetCurrentProcessId());
      }
      if(snapshot == INVALID_HANDLE_VALUE) {
        throw std::system_error(GetLastError(), std::system_category());
      }
      try {
        auto entry = MODULEENTRY32();
        entry.dwSize = sizeof(entry);
        if(!Module32First(snapshot, &entry)) {
          throw std::system_error(GetLastError(), std::system_category());
        }
        do {
          auto module = HMODULE();
          if(GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
              reinterpret_cast<LPCSTR>(entry.hModule), &module)) {
            try {
              patch(module);
            } catch(...) {
              FreeLibrary(module);
              throw;
            }
            FreeLibrary(module);
          }
        } while(Module32Next(snapshot, &entry));
        if(GetLastError() != ERROR_NO_MORE_FILES) {
          throw std::system_error(GetLastError(), std::system_category());
        }
      } catch(...) {
        CloseHandle(snapshot);
        throw;
      }
      CloseHandle(snapshot);
      return true;
    }();
    static_cast<void>(initialized);
  }

  inline WindowsMutex::ConditionWaiter::ConditionWaiter(
      PCONDITION_VARIABLE condition, PSRWLOCK mutex, Routine* routine)
    : m_condition(condition),
      m_mutex(mutex),
      m_routine(routine),
      m_next(nullptr),
      m_previous(nullptr),
      m_notification(),
      m_is_notified(false),
      m_is_expired(false),
      m_is_detached(false),
      m_deadline(),
      m_successor(nullptr),
      m_tail(nullptr) {}

  inline bool WindowsMutex::DeadlineOrder::operator ()(
      const ConditionWaiter& left, const ConditionWaiter& right) const {
    return left.m_deadline < right.m_deadline;
  }

  inline bool WindowsMutex::MutexOrder::operator ()(
      const ConditionWaiter& left, const ConditionWaiter& right) const {
    return std::less()(left.m_mutex, right.m_mutex);
  }

  inline WindowsMutex::Guard::Guard() noexcept
      : m_previous(is_entered()) {
    is_entered() = true;
  }

  inline WindowsMutex::Guard::~Guard() {
    is_entered() = m_previous;
  }

  inline HMODULE WindowsMutex::get_runtime() {
    #ifdef _DEBUG
      return GetModuleHandleW(L"msvcp140d.dll");
    #else
      return GetModuleHandleW(L"msvcp140.dll");
    #endif
  }

  inline int WindowsMutex::measure_pause_count() {
    static constexpr auto TRIAL_COUNT = 8;
    static constexpr auto PAUSE_COUNT = 1024;
    auto duration = std::chrono::steady_clock::duration::max();
    for(auto i = 0; i != TRIAL_COUNT; ++i) {
      auto start = std::chrono::steady_clock::now();
      for(auto j = 0; j != PAUSE_COUNT; ++j) {
        YieldProcessor();
      }
      duration = std::min(duration, std::chrono::steady_clock::now() - start);
    }
    duration = std::max(duration, std::chrono::steady_clock::duration(1));
    auto interval = std::chrono::duration_cast<
      std::chrono::steady_clock::duration>(ACQUIRE_SPIN_INTERVAL);
    return std::max(1, static_cast<int>(
      (2 * PAUSE_COUNT * interval + duration) / (2 * duration)));
  }

  inline WindowsMutex::State& WindowsMutex::get_state() {
    static constinit auto cache = std::atomic<State*>();
    if(auto state = cache.load(std::memory_order_acquire)) {
      return *state;
    }
    static auto state = State();
    cache.store(&state, std::memory_order_release);
    return state;
  }

  inline WindowsMutex::Timer& WindowsMutex::get_timer() {
    static auto& timer = [] () -> Timer& {
      auto timer = new Timer();
      timer->m_handle =
        CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
      if(!timer->m_handle) {
        std::terminate();
      }
      auto thread = CreateThread(nullptr, 0, &run_timer, timer, 0, nullptr);
      if(!thread) {
        std::terminate();
      }
      CloseHandle(thread);
      return *timer;
    }();
    return timer;
  }

  inline bool& WindowsMutex::is_entered() {
    static thread_local auto entered = false;
    return entered;
  }

  inline Routine* WindowsMutex::get_routine() {
    if(!CurrentRoutineGlobal::is_scheduled()) {
      return nullptr;
    }
    auto routine = CurrentRoutineGlobal::get();
    if(!routine || routine->get_state() != Routine::State::RUNNING) {
      return nullptr;
    }
    return routine;
  }

  inline PSRWLOCK WindowsMutex::get_lock(_Mtx_t mutex) {
    return reinterpret_cast<PSRWLOCK>(
      &mutex->_Critical_section._M_srw_lock);
  }

  inline _Mtx_t WindowsMutex::get_owner(PSRWLOCK mutex, Routine& routine) {
    auto offset = offsetof(_Mtx_internal_imp_t, _Critical_section) +
      offsetof(_Stl_critical_section, _M_srw_lock);
    auto address = reinterpret_cast<std::uintptr_t>(mutex);
    if((address & 4095) < offset) {
      auto information = MEMORY_BASIC_INFORMATION();
      if(VirtualQuery(reinterpret_cast<void*>(address - offset), &information,
          sizeof(information)) == 0 || information.State != MEM_COMMIT ||
          (information.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
        return nullptr;
      }
    }
    auto owner = reinterpret_cast<_Mtx_t>(address - offset);
    auto state = reinterpret_cast<std::uintptr_t>(
      std::atomic_ref(owner->_Critical_section._Unused).load(
        std::memory_order_relaxed));
    if((state & ~(LOCKED | HAS_WAITERS | HANDOFF)) !=
        reinterpret_cast<std::uintptr_t>(&routine)) {
      return nullptr;
    }
    return owner;
  }

  inline WindowsMutex::Bucket& WindowsMutex::get_bucket(PSRWLOCK mutex) {
    auto& buckets = get_state().m_buckets;
    return buckets[(reinterpret_cast<std::uintptr_t>(mutex) >> 3) %
      buckets.size()];
  }

  inline WindowsMutex::ConditionBucket& WindowsMutex::get_bucket(
      PCONDITION_VARIABLE condition) {
    auto& buckets = get_state().m_conditions;
    return buckets[(reinterpret_cast<std::uintptr_t>(condition) >> 3) %
      buckets.size()];
  }

  inline WindowsMutex::OnceBucket& WindowsMutex::get_bucket(PINIT_ONCE once) {
    auto& buckets = get_state().m_initializers;
    return buckets[(reinterpret_cast<std::uintptr_t>(once) >> 3) %
      buckets.size()];
  }

  inline std::uintptr_t WindowsMutex::enter(_Mtx_t mutex) {
    static_assert(std::atomic_ref<void*>::is_always_lock_free);
    static_assert(alignof(Routine) > (LOCKED | HAS_WAITERS | HANDOFF));
    auto state = std::atomic_ref(mutex->_Critical_section._Unused);
    auto value = state.load(std::memory_order_relaxed);
    auto count = 0;
    while(true) {
      auto bits = reinterpret_cast<std::uintptr_t>(value);
      if((bits & LOCKED) == 0 && state.compare_exchange_weak(value,
          reinterpret_cast<void*>(bits | LOCKED), std::memory_order_acquire,
          std::memory_order_relaxed)) {
        return bits;
      }
      if(count != ENTER_SPIN_COUNT) {
        ++count;
        YieldProcessor();
      } else {
        SwitchToThread();
      }
      value = state.load(std::memory_order_relaxed);
    }
  }

  inline void WindowsMutex::leave(_Mtx_t mutex, std::uintptr_t state) {
    std::atomic_ref(mutex->_Critical_section._Unused).store(
      reinterpret_cast<void*>(state), std::memory_order_release);
  }

  inline void WindowsMutex::link(
      ConditionBucket& bucket, ConditionWaiter& waiter) {
    waiter.m_next = bucket.m_waiters;
    waiter.m_previous = nullptr;
    if(waiter.m_next) {
      waiter.m_next->m_previous = &waiter;
    } else {
      bucket.m_last = &waiter;
    }
    bucket.m_waiters = &waiter;
    ++bucket.m_count;
  }

  inline void WindowsMutex::append(
      ConditionBucket& bucket, ConditionWaiter& waiter) {
    waiter.m_next = nullptr;
    waiter.m_previous = bucket.m_last;
    if(waiter.m_previous) {
      waiter.m_previous->m_next = &waiter;
    } else {
      bucket.m_waiters = &waiter;
    }
    bucket.m_last = &waiter;
    ++bucket.m_count;
  }

  inline void WindowsMutex::unlink(
      ConditionBucket& bucket, ConditionWaiter& waiter) {
    if(waiter.m_previous) {
      waiter.m_previous->m_next = waiter.m_next;
    } else {
      bucket.m_waiters = waiter.m_next;
    }
    if(waiter.m_next) {
      waiter.m_next->m_previous = waiter.m_previous;
    } else {
      bucket.m_last = waiter.m_previous;
    }
    --bucket.m_count;
  }

  inline WindowsMutex::Waiter** WindowsMutex::get_head(
      Bucket& bucket, PSRWLOCK mutex) {
    auto head = &bucket.m_waiters;
    while(*head && (*head)->m_mutex != mutex) {
      head = &(*head)->m_next;
    }
    return head;
  }

  inline Routine* WindowsMutex::notify(Waiter* head) {
    if(head && !head->m_is_notified.load(std::memory_order_relaxed)) {
      head->m_is_notified.store(true, std::memory_order_release);
      if(head->m_is_suspended) {
        if(head->m_routine) {
          return head->m_routine;
        }
        head->m_notification.notify_one();
      }
    }
    return nullptr;
  }

  inline bool WindowsMutex::is_recursive_owner(
      _Mtx_t mutex, Routine& routine) {
    if((mutex->_Type & _Mtx_recursive) == 0) {
      return false;
    }
    auto state = reinterpret_cast<std::uintptr_t>(
      std::atomic_ref(mutex->_Critical_section._Unused).load(
        std::memory_order_relaxed));
    return (state & ~(LOCKED | HAS_WAITERS | HANDOFF)) ==
      reinterpret_cast<std::uintptr_t>(&routine);
  }

  inline _Thrd_result WindowsMutex::acquire(_Mtx_t mutex, Routine& routine) {
    if(is_recursive_owner(mutex, routine)) {
      ++mutex->_Count;
      return _Thrd_result::_Success;
    }
    auto state = std::atomic_ref(mutex->_Critical_section._Unused);
    auto owner = reinterpret_cast<std::uintptr_t>(&routine);
    auto expected = state.load(std::memory_order_relaxed);
    auto bits = reinterpret_cast<std::uintptr_t>(expected);
    if((bits & ~HAS_WAITERS) != 0 || !state.compare_exchange_strong(expected,
        reinterpret_cast<void*>(owner | bits | LOCKED),
        std::memory_order_acquire, std::memory_order_relaxed)) {
      return _Thrd_result::_Busy;
    }
    if(!TryAcquireSRWLockExclusive(get_lock(mutex))) {
      leave(mutex, bits);
      return _Thrd_result::_Busy;
    }
    mutex->_Thread_id = static_cast<long>(GetCurrentThreadId());
    mutex->_Count = 1;
    leave(mutex, owner | bits);
    return _Thrd_result::_Success;
  }

  inline _Thrd_result WindowsMutex::acquire(
      _Mtx_t mutex, Routine* routine, std::uintptr_t& state, bool selected) {
    auto owner = reinterpret_cast<Routine*>(state & ~(HAS_WAITERS | HANDOFF));
    if(owner && owner != routine) {
      return _Thrd_result::_Busy;
    }
    if((state & HANDOFF) != 0 && !selected) {
      if(owner != routine || mutex->_Count == 0 ||
          mutex->_Thread_id != static_cast<long>(GetCurrentThreadId())) {
        return _Thrd_result::_Busy;
      }
    }
    auto result = get_state().m_try_lock(mutex);
    if(result == _Thrd_result::_Success) {
      state = reinterpret_cast<std::uintptr_t>(routine) |
        (state & (HAS_WAITERS | HANDOFF));
    }
    return result;
  }

  inline _Thrd_result WindowsMutex::lock(_Mtx_t mutex, Routine* routine) {
    auto waiter = Waiter(get_lock(mutex), routine, GetCurrentThreadId(),
      nullptr, nullptr, nullptr, NativeConditionVariable(), false, false,
      std::chrono::steady_clock::time_point());
    auto guard = Guard();
    auto& bucket = get_bucket(get_lock(mutex));
    auto state = enter(mutex);
    auto bucket_lock = std::unique_lock(bucket.m_mutex);
    auto result = acquire(mutex, routine, state, false);
    if(result != _Thrd_result::_Busy) {
      leave(mutex, state);
      return result;
    }
    auto head = get_head(bucket, get_lock(mutex));
    auto should_spin =
      !*head && mutex->_Thread_id != static_cast<long>(waiter.m_thread);
    if(*head) {
      (*head)->m_tail->m_successor = &waiter;
      (*head)->m_tail = &waiter;
    } else {
      waiter.m_tail = &waiter;
      *head = &waiter;
    }
    state |= HAS_WAITERS;
    while(true) {
      waiter.m_is_notified.store(false, std::memory_order_relaxed);
      waiter.m_is_suspended = false;
      leave(mutex, state);
      auto should_suspend = true;
      if(should_spin) {
        bucket_lock.unlock();
        for(auto i = 0; i != LOCK_SPIN_COUNT; ++i) {
          if(waiter.m_is_notified.load(std::memory_order_acquire)) {
            break;
          }
          YieldProcessor();
        }
        should_suspend = !waiter.m_is_notified.load(std::memory_order_acquire);
        if(should_suspend) {
          bucket_lock.lock();
          should_suspend =
            !waiter.m_is_notified.load(std::memory_order_relaxed);
          if(!should_suspend) {
            bucket_lock.unlock();
          }
        }
      }
      if(should_suspend) {
        waiter.m_is_suspended = true;
        if(routine) {
          routine->pending_suspend();
          bucket_lock.unlock();
          is_entered() = false;
          routine->suspend();
          is_entered() = true;
        } else {
          waiter.m_notification.wait(bucket_lock, [&] {
            return waiter.m_is_notified.load(std::memory_order_relaxed);
          });
          bucket_lock.unlock();
        }
      }
      state = enter(mutex);
      bucket_lock.lock();
      result = acquire(mutex, routine, state, true);
      if(result == _Thrd_result::_Busy) {
        auto now = std::chrono::steady_clock::now();
        if(waiter.m_start == std::chrono::steady_clock::time_point()) {
          waiter.m_start = now;
        } else if(now - waiter.m_start >= HANDOFF_DELAY) {
          state |= HANDOFF;
        }
        continue;
      }
      head = get_head(bucket, get_lock(mutex));
      if(*head == &waiter) {
        if(waiter.m_successor) {
          waiter.m_successor->m_next = waiter.m_next;
          waiter.m_successor->m_tail = waiter.m_tail;
          *head = waiter.m_successor;
        } else {
          *head = waiter.m_next;
          state &= ~HAS_WAITERS;
        }
      } else {
        auto previous = *head;
        while(previous->m_successor != &waiter) {
          previous = previous->m_successor;
        }
        previous->m_successor = waiter.m_successor;
        if((*head)->m_tail == &waiter) {
          (*head)->m_tail = previous;
        }
      }
      state &= ~HANDOFF;
      leave(mutex, state);
      return result;
    }
  }

  inline _Thrd_result __cdecl WindowsMutex::lock(_Mtx_t mutex) noexcept {
    auto routine = static_cast<Routine*>(nullptr);
    if(!is_entered()) {
      routine = get_routine();
    }
    auto& runtime = get_state();
    if(!routine) {
      return runtime.m_lock(mutex);
    }
    auto result = acquire(mutex, *routine);
    if(result != _Thrd_result::_Busy) {
      return result;
    }
    if(mutex->_Thread_id != static_cast<long>(GetCurrentThreadId())) {
      auto state = std::atomic_ref(mutex->_Critical_section._Unused);
      for(auto i = 0; i != ACQUIRE_SPIN_COUNT; ++i) {
        for(auto j = 0; j != runtime.m_pause_count; ++j) {
          YieldProcessor();
        }
        auto bits = reinterpret_cast<std::uintptr_t>(
          state.load(std::memory_order_relaxed));
        if((bits & HANDOFF) != 0) {
          break;
        }
        if((bits & ~HAS_WAITERS) == 0) {
          result = acquire(mutex, *routine);
          if(result != _Thrd_result::_Busy) {
            return result;
          }
        }
      }
    }
    return lock(mutex, routine);
  }

  inline _Thrd_result __cdecl WindowsMutex::try_lock(_Mtx_t mutex) noexcept {
    auto routine = static_cast<Routine*>(nullptr);
    if(!is_entered()) {
      routine = get_routine();
    }
    if(!routine) {
      return get_state().m_try_lock(mutex);
    }
    return acquire(mutex, *routine);
  }

  inline _Thrd_result __cdecl WindowsMutex::unlock(_Mtx_t mutex) noexcept {
    if(mutex->_Count > 1) {
      --mutex->_Count;
      return _Thrd_result::_Success;
    }
    auto state = enter(mutex);
    mutex->_Thread_id = -1;
    mutex->_Count = 0;
    ReleaseSRWLockExclusive(get_lock(mutex));
    state &= HAS_WAITERS | HANDOFF;
    if(state == 0) {
      leave(mutex, state);
      return _Thrd_result::_Success;
    }
    handoff(mutex, state);
    return _Thrd_result::_Success;
  }

  inline void WindowsMutex::handoff(_Mtx_t mutex, std::uintptr_t state) {
    auto guard = Guard();
    auto& bucket = get_bucket(get_lock(mutex));
    auto bucket_lock = std::unique_lock(bucket.m_mutex);
    auto head = *get_head(bucket, get_lock(mutex));
    if(head && head->m_thread == GetCurrentThreadId()) {
      state |= HANDOFF;
    }
    auto routine = notify(head);
    leave(mutex, state);
    bucket_lock.unlock();
    if(routine) {
      routine->resume();
    }
  }

  inline _Thrd_result __cdecl WindowsMutex::wait(
      _Cnd_t condition, _Mtx_t mutex) noexcept {
    auto routine = static_cast<Routine*>(nullptr);
    if(!is_entered()) {
      routine = get_routine();
    }
    if(!routine) {
      return get_state().m_wait(condition, mutex);
    }
    wait(reinterpret_cast<PCONDITION_VARIABLE>(&condition->_Stl_cv._Win_cv),
      get_lock(mutex), INFINITE, 0, routine, mutex);
    return _Thrd_result::_Success;
  }

  inline BOOL WINAPI WindowsMutex::sleep(PCONDITION_VARIABLE condition,
      PSRWLOCK mutex, DWORD timeout, ULONG flags) noexcept {
    auto routine = static_cast<Routine*>(nullptr);
    if(!is_entered()) {
      routine = get_routine();
    }
    auto owner = static_cast<_Mtx_t>(nullptr);
    if(routine && (flags & CONDITION_VARIABLE_LOCKMODE_SHARED) == 0) {
      owner = get_owner(mutex, *routine);
    }
    if(!owner) {
      return wait(condition, mutex, timeout, flags, routine, nullptr);
    }
    ++owner->_Count;
    auto result = wait(condition, mutex, timeout, flags, routine, owner);
    --owner->_Count;
    return result;
  }

  inline BOOL WindowsMutex::wait(PCONDITION_VARIABLE condition,
      PSRWLOCK mutex, DWORD timeout, ULONG flags, Routine* routine,
      _Mtx_t owner) noexcept {
    auto guard = Guard();
    auto timer = static_cast<Timer*>(nullptr);
    if(routine && timeout != INFINITE) {
      timer = &get_timer();
    }
    auto& bucket = get_bucket(condition);
    auto waiter = ConditionWaiter(condition, mutex, routine);
    auto bucket_lock = std::unique_lock(bucket.m_mutex);
    if(routine) {
      routine->pending_suspend();
    }
    if(routine && !owner) {
      append(bucket, waiter);
    } else {
      link(bucket, waiter);
    }
    bucket_lock.unlock();
    if(owner) {
      unlock(owner);
    } else {
      auto& mutex_bucket = get_bucket(mutex);
      auto mutex_lock = std::unique_lock(mutex_bucket.m_mutex);
      if((flags & CONDITION_VARIABLE_LOCKMODE_SHARED) != 0) {
        ReleaseSRWLockShared(mutex);
      } else {
        ReleaseSRWLockExclusive(mutex);
      }
      auto next = notify(*get_head(mutex_bucket, mutex));
      mutex_lock.unlock();
      if(next) {
        next->resume();
      }
    }
    if(routine) {
      if(timer) {
        waiter.m_deadline = std::chrono::steady_clock::now() +
          std::chrono::milliseconds(timeout);
        auto timer_lock = std::lock_guard(timer->m_mutex);
        auto position = timer->m_deadlines.insert(waiter);
        if(position == timer->m_deadlines.begin()) {
          arm(*timer);
        }
      }
      is_entered() = false;
      routine->suspend();
      if(timer) {
        auto timer_lock = std::lock_guard(timer->m_mutex);
        if(waiter.m_is_expired) {
          if(waiter.m_resume_hook.is_linked()) {
            timer->m_resumed.erase(timer->m_resumed.iterator_to(waiter));
          }
        } else if(waiter.m_hook.is_linked()) {
          timer->m_deadlines.erase(timer->m_deadlines.iterator_to(waiter));
        }
      }
      if(owner) {
        if(lock(owner) != _Thrd_result::_Success) {
          std::terminate();
        }
      } else if((flags & CONDITION_VARIABLE_LOCKMODE_SHARED) != 0) {
        AcquireSRWLockShared(mutex);
      } else {
        AcquireSRWLockExclusive(mutex);
      }
      is_entered() = true;
      if(waiter.m_is_expired) {
        release(*timer, waiter);
        SetLastError(ERROR_TIMEOUT);
        return FALSE;
      }
      return TRUE;
    }
    auto deadline = std::chrono::steady_clock::now() +
      std::chrono::milliseconds(timeout);
    auto error = DWORD(ERROR_SUCCESS);
    bucket_lock.lock();
    try {
      if(timeout == INFINITE) {
        waiter.m_notification.wait(bucket_lock, [&] {
          return waiter.m_is_notified;
        });
      } else if(!waiter.m_notification.wait_until(bucket_lock, deadline, [&] {
          return waiter.m_is_notified;
        })) {
        error = ERROR_TIMEOUT;
      }
    } catch(const std::system_error& exception) {
      error = exception.code().value();
    }
    if(!waiter.m_is_notified) {
      unlink(bucket, waiter);
    } else {
      error = ERROR_SUCCESS;
    }
    bucket_lock.unlock();
    if((flags & CONDITION_VARIABLE_LOCKMODE_SHARED) != 0) {
      AcquireSRWLockShared(mutex);
    } else {
      AcquireSRWLockExclusive(mutex);
    }
    if(error != ERROR_SUCCESS) {
      SetLastError(error);
      return FALSE;
    }
    return TRUE;
  }

  inline void WindowsMutex::notify(
      PCONDITION_VARIABLE condition, bool all) noexcept {
    auto guard = Guard();
    auto& state = get_state();
    auto& bucket = get_bucket(condition);
    auto routines = static_cast<ConditionWaiter*>(nullptr);
    auto bucket_lock = std::unique_lock(bucket.m_mutex);
    auto entry = &bucket.m_waiters;
    while(*entry) {
      auto waiter = *entry;
      if(waiter->m_condition != condition) {
        entry = &waiter->m_next;
        continue;
      }
      unlink(bucket, *waiter);
      waiter->m_is_notified = true;
      if(waiter->m_routine) {
        waiter->m_next = routines;
        routines = waiter;
      } else {
        waiter->m_notification.notify_one();
      }
      if(!all) {
        break;
      }
    }
    if(all) {
      state.m_notify_all(condition);
    } else {
      state.m_notify_one(condition);
    }
    bucket_lock.unlock();
    while(routines) {
      auto routine = routines->m_routine;
      routines = routines->m_next;
      routine->resume();
    }
  }

  inline void WINAPI WindowsMutex::notify_one(
      PCONDITION_VARIABLE condition) noexcept {
    if(get_bucket(condition).m_count.load() == 0) {
      get_state().m_notify_one(condition);
      return;
    }
    notify(condition, false);
  }

  inline void WINAPI WindowsMutex::notify_all(
      PCONDITION_VARIABLE condition) noexcept {
    if(get_bucket(condition).m_count.load() == 0) {
      get_state().m_notify_all(condition);
      return;
    }
    notify(condition, true);
  }

  inline BOOL WINAPI WindowsMutex::begin(
      PINIT_ONCE once, DWORD flags, PBOOL pending, PVOID* context) noexcept {
    auto& state = get_state();
    if(flags != 0 || is_entered()) {
      return state.m_begin(once, flags, pending, context);
    }
    if(state.m_begin(once, INIT_ONCE_CHECK_ONLY, pending, context)) {
      return TRUE;
    }
    auto routine = get_routine();
    auto guard = Guard();
    auto& bucket = get_bucket(once);
    auto bucket_lock = std::unique_lock(bucket.m_mutex);
    while(true) {
      if(!InterlockedCompareExchangePointer(&once->Ptr, nullptr, nullptr) ||
          state.m_begin(once, INIT_ONCE_CHECK_ONLY, pending, context) ||
          state.m_begin(once, INIT_ONCE_ASYNC, pending, context)) {
        return state.m_begin(once, flags, pending, context);
      }
      auto waiter = OnceWaiter(
        once, routine, bucket.m_waiters, NativeConditionVariable(), false);
      bucket.m_waiters = &waiter;
      if(routine) {
        routine->pending_suspend();
        bucket_lock.unlock();
        is_entered() = false;
        routine->suspend();
        is_entered() = true;
        bucket_lock.lock();
      } else {
        waiter.m_notification.wait(bucket_lock, [&] {
          return waiter.m_is_notified;
        });
      }
    }
  }

  inline BOOL WINAPI WindowsMutex::complete(
      PINIT_ONCE once, DWORD flags, PVOID context) noexcept {
    auto guard = Guard();
    auto& state = get_state();
    auto& bucket = get_bucket(once);
    auto routines = static_cast<OnceWaiter*>(nullptr);
    auto bucket_lock = std::unique_lock(bucket.m_mutex);
    auto result = state.m_complete(once, flags, context);
    auto error = GetLastError();
    if(result) {
      auto entry = &bucket.m_waiters;
      while(*entry) {
        auto waiter = *entry;
        if(waiter->m_once != once) {
          entry = &waiter->m_next;
          continue;
        }
        *entry = waiter->m_next;
        waiter->m_is_notified = true;
        if(waiter->m_routine) {
          waiter->m_next = routines;
          routines = waiter;
        } else {
          waiter->m_notification.notify_one();
        }
      }
    }
    bucket_lock.unlock();
    while(routines) {
      auto routine = routines->m_routine;
      routines = routines->m_next;
      routine->resume();
    }
    if(!result) {
      SetLastError(error);
    }
    return result;
  }

  inline void WindowsMutex::arm(Timer& timer) {
    auto deadline = std::chrono::steady_clock::time_point::max();
    if(!timer.m_deadlines.empty()) {
      deadline = timer.m_deadlines.begin()->m_deadline;
    }
    if(!timer.m_resumed.empty() &&
        timer.m_resumed.front().m_deadline < deadline) {
      deadline = timer.m_resumed.front().m_deadline;
    }
    if(deadline >= timer.m_expiry) {
      return;
    }
    auto delay = std::chrono::ceil<
      std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>>(
        deadline - std::chrono::steady_clock::now()).count();
    if(delay < 1) {
      delay = 1;
    }
    auto expiry = LARGE_INTEGER();
    expiry.QuadPart = -delay;
    if(!SetWaitableTimer(
        timer.m_handle, &expiry, 0, nullptr, nullptr, FALSE)) {
      std::terminate();
    }
    timer.m_expiry = deadline;
  }

  inline void WindowsMutex::expire(
      Timer& timer, ConditionWaiter& waiter, ConditionWaiter*& routines) {
    auto& bucket = get_bucket(waiter.m_condition);
    auto bucket_lock = std::unique_lock(bucket.m_mutex);
    if(waiter.m_is_notified) {
      return;
    }
    unlink(bucket, waiter);
    waiter.m_is_expired = true;
    bucket_lock.unlock();
    auto [head, is_first] = timer.m_expired.insert(waiter);
    if(is_first) {
      waiter.m_tail = &waiter;
      waiter.m_next = routines;
      routines = &waiter;
      watch(timer, waiter);
    } else {
      head->m_tail->m_successor = &waiter;
      head->m_tail = &waiter;
    }
  }

  inline void WindowsMutex::watch(Timer& timer, ConditionWaiter& waiter) {
    waiter.m_deadline = std::chrono::steady_clock::now() + RESUME_TIMEOUT;
    timer.m_resumed.push_back(waiter);
  }

  inline WindowsMutex::ConditionWaiter* WindowsMutex::advance(
      Timer& timer, ConditionWaiter& waiter) {
    auto successor = waiter.m_successor;
    auto position = timer.m_expired.iterator_to(waiter);
    if(successor) {
      successor->m_tail = waiter.m_tail;
      timer.m_expired.replace_node(position, *successor);
      watch(timer, *successor);
    } else {
      timer.m_expired.erase(position);
    }
    return successor;
  }

  inline void WindowsMutex::release(Timer& timer, ConditionWaiter& waiter) {
    auto timer_lock = std::unique_lock(timer.m_mutex);
    if(waiter.m_is_detached) {
      return;
    }
    auto successor = advance(timer, waiter);
    if(successor && &timer.m_resumed.front() == successor) {
      arm(timer);
    }
    timer_lock.unlock();
    if(successor) {
      successor->m_routine->resume();
    }
  }

  inline DWORD WINAPI WindowsMutex::run_timer(LPVOID parameter) {
    auto guard = Guard();
    auto& timer = *static_cast<Timer*>(parameter);
    while(true) {
      if(WaitForSingleObject(timer.m_handle, INFINITE) != WAIT_OBJECT_0) {
        std::terminate();
      }
      auto routines = static_cast<ConditionWaiter*>(nullptr);
      auto timer_lock = std::unique_lock(timer.m_mutex);
      timer.m_expiry = std::chrono::steady_clock::time_point::max();
      auto now = std::chrono::steady_clock::now();
      while(!timer.m_deadlines.empty() &&
          timer.m_deadlines.begin()->m_deadline <= now) {
        auto& waiter = *timer.m_deadlines.begin();
        timer.m_deadlines.erase(timer.m_deadlines.begin());
        expire(timer, waiter, routines);
      }
      while(!timer.m_resumed.empty() &&
          timer.m_resumed.front().m_deadline <= now) {
        auto& waiter = timer.m_resumed.front();
        timer.m_resumed.pop_front();
        waiter.m_is_detached = true;
        if(auto successor = advance(timer, waiter)) {
          successor->m_next = routines;
          routines = successor;
        }
      }
      arm(timer);
      timer_lock.unlock();
      while(routines) {
        auto routine = routines->m_routine;
        routines = routines->m_next;
        routine->resume();
      }
    }
  }

  inline void WindowsMutex::patch(HMODULE module) {
    auto base = reinterpret_cast<unsigned char*>(module);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto image = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    auto& directory = image->OptionalHeader.
      DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if(directory.VirtualAddress == 0) {
      return;
    }
    auto& state = get_state();
    auto imports = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(
      base + directory.VirtualAddress);
    for(auto descriptor = imports; descriptor->Name != 0; ++descriptor) {
      auto thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(
        base + descriptor->FirstThunk);
      for(; thunk->u1.Function != 0; ++thunk) {
        auto target = reinterpret_cast<void*>(thunk->u1.Function);
        auto replacement = static_cast<void*>(nullptr);
        if(target == reinterpret_cast<void*>(state.m_lock)) {
          replacement = reinterpret_cast<void*>(
            static_cast<decltype(&_Mtx_lock)>(&lock));
        } else if(target == reinterpret_cast<void*>(state.m_try_lock)) {
          replacement = reinterpret_cast<void*>(&try_lock);
        } else if(target == reinterpret_cast<void*>(state.m_unlock)) {
          replacement = reinterpret_cast<void*>(&unlock);
        } else if(target == reinterpret_cast<void*>(state.m_wait)) {
          replacement = reinterpret_cast<void*>(
            static_cast<decltype(&_Cnd_wait)>(&wait));
        } else if(target == reinterpret_cast<void*>(state.m_sleep)) {
          replacement = reinterpret_cast<void*>(&sleep);
        } else if(target == reinterpret_cast<void*>(state.m_notify_one)) {
          replacement = reinterpret_cast<void*>(&notify_one);
        } else if(target == reinterpret_cast<void*>(state.m_notify_all)) {
          replacement = reinterpret_cast<void*>(&notify_all);
        } else if(target == reinterpret_cast<void*>(state.m_begin)) {
          replacement = reinterpret_cast<void*>(&begin);
        } else if(target == reinterpret_cast<void*>(state.m_complete)) {
          replacement = reinterpret_cast<void*>(&complete);
        }
        if(replacement) {
          auto protection = DWORD();
          if(!VirtualProtect(&thunk->u1.Function, sizeof(void*),
              PAGE_READWRITE, &protection)) {
            throw std::system_error(GetLastError(), std::system_category());
          }
          InterlockedExchangePointer(
            reinterpret_cast<void* volatile*>(&thunk->u1.Function),
            replacement);
          if(!VirtualProtect(&thunk->u1.Function, sizeof(void*),
              protection, &protection)) {
            throw std::system_error(GetLastError(), std::system_category());
          }
        }
      }
    }
  }
}
#endif
#endif
