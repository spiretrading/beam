#ifndef BEAM_PERIODIC_SNAPSHOT_PUBLISHER_HPP
#define BEAM_PERIODIC_SNAPSHOT_PUBLISHER_HPP
#include <atomic>
#include <concepts>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <vector>
#include "Beam/Queues/StatePublisher.hpp"
#include "Beam/Queues/TaskQueue.hpp"
#include "Beam/Routines/RoutineHandler.hpp"
#include "Beam/TimeService/Timer.hpp"
#include "Beam/Utilities/ReportException.hpp"

namespace Beam {

  /**
   * Publishes a snapshot on each successful periodic load, skipping unchanged
   * values when the snapshot type supports equality comparison.
   * @tparam L Loads the current snapshot without arguments.
   * @tparam R The timer that schedules each reload.
   */
  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  class PeriodicSnapshotPublisher final :
      public SnapshotPublisher<std::remove_cvref_t<std::invoke_result_t<L&>>,
        std::remove_cvref_t<std::invoke_result_t<L&>>> {
    public:

      /** The function that loads the current snapshot. */
      using Loader = L;

      /** The timer that schedules each reload. */
      using Timer = dereference_t<R>;

      /** The type of value published. */
      using Type = std::remove_cvref_t<std::invoke_result_t<Loader&>>;

      /** The type of snapshot stored. */
      using Snapshot = Type;

      /**
       * Loads the initial snapshot and starts periodic reloads.
       * An initial failure propagates to the caller. Later failures preserve
       * the last successful snapshot until the next reload.
       * @param loader Loads the current snapshot.
       * @param timer The timer to start after each load.
       */
      template<Initializes<R> RF>
      PeriodicSnapshotPublisher(Loader loader, RF&& timer);

      ~PeriodicSnapshotPublisher() override;

      void with(const std::function<void (boost::optional<const Snapshot&>)>& f)
        const override;
      void monitor(ScopedQueueWriter<Type> monitor,
        Out<boost::optional<Snapshot>> snapshot) const override;
      void with(const std::function<void ()>& f) const override;
      void monitor(ScopedQueueWriter<Type> monitor) const override;
      using SnapshotPublisher<Type, Snapshot>::with;

    private:
      template<typename T>
      struct is_comparable : std::bool_constant<std::equality_comparable<T>> {};
      template<typename T, typename A>
      struct is_comparable<std::vector<T, A>> : is_comparable<T> {};
      struct State {
        Loader m_loader;
        mutable std::mutex m_timer_mutex;
        local_ptr_t<R> m_timer;
        StatePublisher<Type> m_publisher;
        TaskQueue m_tasks;
        std::atomic_bool m_is_running;

        template<Initializes<R> RF>
        State(Loader loader, RF&& timer);
        ~State();

        void reload();
        void on_timer(Beam::Timer::Result result);
      };
      std::shared_ptr<State> m_state;
      std::shared_ptr<RoutineHandler> m_routine;

      PeriodicSnapshotPublisher(const PeriodicSnapshotPublisher&) = delete;
      PeriodicSnapshotPublisher& operator =(
        const PeriodicSnapshotPublisher&) = delete;
      void close();
  };

  template<typename L, typename R>
  PeriodicSnapshotPublisher(L, R&&) ->
    PeriodicSnapshotPublisher<L, std::remove_cvref_t<R>>;

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  template<Initializes<R> RF>
  PeriodicSnapshotPublisher<L, R>::PeriodicSnapshotPublisher(
      Loader loader, RF&& timer)
      : m_state(std::make_shared<State>(
          std::move(loader), std::forward<RF>(timer))),
        m_routine(std::make_shared<RoutineHandler>()) {
    *m_routine = spawn([state = m_state] {
      loop(&state->m_tasks);
    });
    try {
      m_state->m_timer->get_publisher().monitor(
        m_state->m_tasks.template get_slot<Beam::Timer::Result>(
          std::bind_front(&State::on_timer, m_state.get())));
      m_state->m_timer->start();
    } catch(const std::exception&) {
      close();
      throw;
    }
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  PeriodicSnapshotPublisher<L, R>::~PeriodicSnapshotPublisher() {
    close();
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::with(
      const std::function<void (boost::optional<const Snapshot&>)>& f) const {
    auto state = m_state;
    auto routine = m_routine;
    state->m_publisher.with(f);
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::monitor(
      ScopedQueueWriter<Type> monitor,
      Out<boost::optional<Snapshot>> snapshot) const {
    auto state = m_state;
    auto routine = m_routine;
    state->m_publisher.monitor(std::move(monitor), out(snapshot));
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::with(
      const std::function<void ()>& f) const {
    auto state = m_state;
    auto routine = m_routine;
    state->m_publisher.with(f);
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::monitor(
      ScopedQueueWriter<Type> monitor) const {
    auto state = m_state;
    auto routine = m_routine;
    state->m_publisher.monitor(std::move(monitor));
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  template<Initializes<R> RF>
  PeriodicSnapshotPublisher<L, R>::State::State(Loader loader, RF&& timer)
    : m_loader(std::move(loader)),
      m_timer(std::forward<RF>(timer)),
      m_publisher(std::invoke(m_loader)),
      m_is_running(true) {}

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  PeriodicSnapshotPublisher<L, R>::State::~State() {
    m_publisher.close();
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::State::reload() {
    auto value = std::invoke(m_loader);
    m_publisher.with([&] (auto snapshot) {
      if(!m_is_running) {
        return;
      }
      if constexpr(is_comparable<Type>::value) {
        if(snapshot && *snapshot == value) {
          return;
        }
      }
      if(m_is_running) {
        m_publisher.push(std::move(value));
      }
    });
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::State::on_timer(
      Beam::Timer::Result result) {
    if(result == Beam::Timer::Result::CANCELED || !m_is_running) {
      return;
    }
    if(result == Beam::Timer::Result::EXPIRED) {
      try {
        reload();
      } catch(const std::exception&) {
        BEAM_LOG_CURRENT_EXCEPTION("Failed to reload snapshot.");
      }
    }
    auto lock = std::lock_guard(m_timer_mutex);
    if(m_is_running) {
      m_timer->start();
    }
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::close() {
    m_state->m_publisher.with([&] {
      m_state->m_is_running = false;
    });
    m_state->m_tasks.close();
    if(get_current_routine().get_id() == m_routine->get_id()) {
      m_routine->detach();
    }
    auto lock = std::lock_guard(m_state->m_timer_mutex);
    m_state->m_timer->cancel();
  }
}

#endif
