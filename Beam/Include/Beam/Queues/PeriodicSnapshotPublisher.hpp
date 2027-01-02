#ifndef BEAM_PERIODIC_SNAPSHOT_PUBLISHER_HPP
#define BEAM_PERIODIC_SNAPSHOT_PUBLISHER_HPP
#include <concepts>
#include <functional>
#include <type_traits>
#include "Beam/IO/OpenState.hpp"
#include "Beam/Queues/RoutineTaskQueue.hpp"
#include "Beam/Queues/StatePublisher.hpp"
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
      Loader m_loader;
      local_ptr_t<R> m_timer;
      StatePublisher<Type> m_publisher;
      RoutineTaskQueue m_tasks;
      OpenState m_open_state;

      void close();
      void reload();
      void on_timer(Beam::Timer::Result result);
  };

  template<typename L, typename R>
  PeriodicSnapshotPublisher(L, R&&) ->
    PeriodicSnapshotPublisher<L, std::remove_cvref_t<R>>;

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  template<Initializes<R> RF>
  PeriodicSnapshotPublisher<L, R>::PeriodicSnapshotPublisher(
      Loader loader, RF&& timer)
      : m_loader(std::move(loader)),
        m_timer(std::forward<RF>(timer)),
        m_publisher(std::invoke(m_loader)) {
    try {
      m_timer->get_publisher().monitor(m_tasks.get_slot<Beam::Timer::Result>(
        std::bind_front(&PeriodicSnapshotPublisher::on_timer, this)));
      m_timer->start();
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
    m_publisher.with(f);
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::monitor(
      ScopedQueueWriter<Type> monitor,
      Out<boost::optional<Snapshot>> snapshot) const {
    m_publisher.monitor(std::move(monitor), out(snapshot));
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::with(
      const std::function<void ()>& f) const {
    m_publisher.with(f);
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::monitor(
      ScopedQueueWriter<Type> monitor) const {
    m_publisher.monitor(std::move(monitor));
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::close() {
    if(m_open_state.set_closing()) {
      return;
    }
    m_tasks.close();
    m_tasks.wait();
    m_timer->cancel();
    m_publisher.close();
    m_open_state.close();
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::reload() {
    auto value = std::invoke(m_loader);
    if constexpr(std::equality_comparable<Type>) {
      auto unchanged = m_publisher.with([&] (auto snapshot) {
        return snapshot && *snapshot == value;
      });
      if(unchanged) {
        return;
      }
    }
    m_publisher.push(std::move(value));
  }

  template<typename L, typename R> requires
    std::invocable<L&> && IsTimer<dereference_t<R>>
  void PeriodicSnapshotPublisher<L, R>::on_timer(Beam::Timer::Result result) {
    if(result == Beam::Timer::Result::CANCELED || !m_open_state.is_open()) {
      return;
    }
    if(result == Beam::Timer::Result::EXPIRED) {
      try {
        reload();
      } catch(const std::exception&) {
        BEAM_LOG_CURRENT_EXCEPTION("Failed to reload snapshot.");
      }
    }
    m_timer->start();
  }
}

#endif
