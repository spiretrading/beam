#ifndef BEAM_PYTHON_SEQUENCE_PUBLISHER_HPP
#define BEAM_PYTHON_SEQUENCE_PUBLISHER_HPP
#include <pybind11/pybind11.h>
#include "Beam/Queues/SequencePublisher.hpp"

namespace Beam::Python {

  /** Publishes a sequence of Python objects with synchronized snapshots. */
  class PythonSequencePublisher final :
      public SnapshotPublisher<pybind11::object, std::vector<pybind11::object>>,
      public QueueWriter<pybind11::object> {
    public:
      void with(const std::function<void (boost::optional<const Snapshot&>)>& f)
        const override;
      void monitor(ScopedQueueWriter<Type> monitor,
        Out<boost::optional<Snapshot>> snapshot) const override;
      void with(const std::function<void ()>& f) const override;
      void monitor(ScopedQueueWriter<Type> monitor) const override;
      void push(const Type& value) override;
      void push(Type&& value) override;
      void close(const std::exception_ptr& e) override;
      using QueueWriter<Type>::close;
      using SnapshotPublisher<Type, Snapshot>::with;

    private:
      SequencePublisher<Type> m_publisher;
  };
}

#endif
