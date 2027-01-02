#ifndef BEAM_PYTHON_PERIODIC_SNAPSHOT_PUBLISHER_HPP
#define BEAM_PYTHON_PERIODIC_SNAPSHOT_PUBLISHER_HPP
#include <memory>
#include <optional>
#include <pybind11/pybind11.h>
#include "Beam/Python/PythonFunction.hpp"
#include "Beam/Queues/PeriodicSnapshotPublisher.hpp"

namespace Beam::Python {

  /** Publishes periodically refreshed Python objects. */
  class PythonPeriodicSnapshotPublisher final :
      public SnapshotPublisher<pybind11::object, SharedObject> {
    public:

      /**
       * Loads the initial snapshot and starts periodic reloads.
       * @param loader The Python callable that returns the current snapshot.
       * @param timer The timer that schedules each reload.
       */
      PythonPeriodicSnapshotPublisher(
        PythonFunction<SharedObject ()> loader, std::shared_ptr<Timer> timer);

      void with(const std::function<void (boost::optional<const Snapshot&>)>& f)
        const override;
      void monitor(ScopedQueueWriter<Type> queue,
        Out<boost::optional<Snapshot>> snapshot) const override;
      void with(const std::function<void ()>& f) const override;
      void monitor(ScopedQueueWriter<Type> queue) const override;
      using SnapshotPublisher<Type, Snapshot>::with;

    private:
      struct Value {
        SharedObject m_value;

        bool operator ==(const Value& other) const;
      };
      struct Loader {
        PythonFunction<SharedObject ()> m_load;
        std::optional<SharedObject> m_initial;

        Value operator ()();
      };
      PeriodicSnapshotPublisher<Loader, std::shared_ptr<Timer>> m_publisher;

      static ScopedQueueWriter<Value> make_monitor(
        ScopedQueueWriter<Type> queue);
  };
}

#endif
