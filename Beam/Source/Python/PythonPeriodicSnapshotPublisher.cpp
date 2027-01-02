#include "Beam/Python/PythonPeriodicSnapshotPublisher.hpp"
#include "Beam/Python/GilLock.hpp"
#include "Beam/Queues/CallbackQueueWriter.hpp"

using namespace Beam;
using namespace Beam::Python;
using namespace boost;

PythonPeriodicSnapshotPublisher::PythonPeriodicSnapshotPublisher(
  PythonFunction<SharedObject ()> loader, Timer timer)
  : m_publisher(Loader(std::move(loader)), std::move(timer)) {}

void PythonPeriodicSnapshotPublisher::with(
    const std::function<void (optional<const Snapshot&>)>& f) const {
  m_publisher.with([&] (auto snapshot) {
    if(snapshot) {
      f(snapshot->m_value);
    } else {
      f(none);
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
    *snapshot = none;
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
  return m_value->equal(*other.m_value);
}

PythonPeriodicSnapshotPublisher::Value
    PythonPeriodicSnapshotPublisher::Loader::operator ()() const {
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
