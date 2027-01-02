#include "Beam/Python/PythonSequencePublisher.hpp"
#include <optional>
#include "Beam/Python/GilLock.hpp"
#include "Beam/Python/GilRelease.hpp"

using namespace Beam;
using namespace Beam::Python;
using namespace boost;

void PythonSequencePublisher::with(
    const std::function<void (optional<const Snapshot&>)>& f) const {
  auto release = GilRelease();
  m_publisher.with([&] (auto snapshot) {
    auto lock = GilLock();
    f(snapshot);
  });
}

void PythonSequencePublisher::monitor(
    ScopedQueueWriter<Type> monitor, Out<optional<Snapshot>> snapshot) const {
  with([&] {
    m_publisher.monitor(std::move(monitor), out(snapshot));
  });
}

void PythonSequencePublisher::with(const std::function<void ()>& f) const {
  auto release = std::optional<GilRelease>(std::in_place);
  m_publisher.with([&] {
    release.reset();
    auto lock = GilLock();
    f();
  });
}

void PythonSequencePublisher::monitor(ScopedQueueWriter<Type> monitor) const {
  with([&] {
    m_publisher.monitor(std::move(monitor));
  });
}

void PythonSequencePublisher::push(const Type& value) {
  with([&] {
    m_publisher.push(value);
  });
}

void PythonSequencePublisher::push(Type&& value) {
  with([&] {
    m_publisher.push(std::move(value));
  });
}

void PythonSequencePublisher::close(const std::exception_ptr& e) {
  with([&] {
    m_publisher.close(e);
  });
}
