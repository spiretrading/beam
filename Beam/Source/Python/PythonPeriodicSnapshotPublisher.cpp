#include "Beam/Python/PythonPeriodicSnapshotPublisher.hpp"
#include <utility>
#include "Beam/Python/GilLock.hpp"
#include "Beam/Python/GilRelease.hpp"
#include "Beam/Queues/CallbackQueueWriter.hpp"

using namespace Beam;
using namespace Beam::Python;
using namespace boost;
using namespace pybind11;

PythonPeriodicSnapshotPublisher::PythonPeriodicSnapshotPublisher(
  PythonFunction<SharedObject ()> loader, std::shared_ptr<Timer> timer)
  : m_publisher([&] {
      auto initial = loader();
      auto release = GilRelease();
      return PeriodicSnapshotPublisher(
        Loader(std::move(loader), std::move(initial)), std::move(timer));
    }()) {}

void PythonPeriodicSnapshotPublisher::with(
    const std::function<void (optional<const Snapshot&>)>& f) const {
  m_publisher.with([&] (auto snapshot) {
    if(snapshot) {
      f(snapshot->m_value);
    } else {
      f(boost::none);
    }
  });
}

void PythonPeriodicSnapshotPublisher::monitor(
    ScopedQueueWriter<Type> queue, Out<optional<Snapshot>> snapshot) const {
  auto value = optional<Value>();
  m_publisher.monitor(make_monitor(std::move(queue)), out(value));
  if(value) {
    *snapshot = std::move(value->m_value);
  } else {
    *snapshot = boost::none;
  }
}

void PythonPeriodicSnapshotPublisher::with(
    const std::function<void ()>& f) const {
  m_publisher.with(f);
}

void PythonPeriodicSnapshotPublisher::monitor(
    ScopedQueueWriter<Type> queue) const {
  m_publisher.monitor(make_monitor(std::move(queue)));
}

bool PythonPeriodicSnapshotPublisher::Value::operator ==(
    const Value& other) const {
  auto lock = GilLock();
  auto comparison = reinterpret_steal<object>(
    PyObject_RichCompare(m_value->ptr(), other.m_value->ptr(), Py_EQ));
  if(comparison) {
    auto result = PyObject_IsTrue(comparison.ptr());
    if(result >= 0) {
      return result != 0;
    }
  }
  PyErr_Clear();
  return false;
}

PythonPeriodicSnapshotPublisher::Value
    PythonPeriodicSnapshotPublisher::Loader::operator ()() {
  if(m_initial) {
    return Value(*std::exchange(m_initial, std::nullopt));
  }
  return Value(m_load());
}

ScopedQueueWriter<PythonPeriodicSnapshotPublisher::Value>
    PythonPeriodicSnapshotPublisher::make_monitor(
      ScopedQueueWriter<Type> queue) {
  return callback<Value>(
    [queue = std::move(queue)] (const Value& snapshot) mutable {
      auto lock = GilLock();
      queue.push(*snapshot.m_value);
    });
}
