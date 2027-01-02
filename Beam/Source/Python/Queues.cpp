#include "Beam/Python/Queues.hpp"
#include <Aspen/Conversions.hpp>
#include <Aspen/Python/Box.hpp>
#include <Aspen/Python/Reactor.hpp>
#include <pybind11/functional.h>
#include <pybind11/stl.h>
#include "Beam/Python/GilLock.hpp"
#include "Beam/Python/GilRelease.hpp"
#include "Beam/Python/PythonException.hpp"
#include "Beam/Python/PythonFunction.hpp"
#include "Beam/Python/PythonPeriodicSnapshotPublisher.hpp"
#include "Beam/Python/PythonRoutineTaskQueue.hpp"
#include "Beam/Python/QueueWriter.hpp"
#include "Beam/Queues/BaseQueue.hpp"
#include "Beam/Queues/Publisher.hpp"
#include "Beam/Queues/PublisherReactor.hpp"
#include "Beam/Queues/QueueReactor.hpp"
#include "Beam/Queues/RoutineTaskQueue.hpp"
#include "Beam/Queues/SnapshotPublisher.hpp"
#include "Beam/Queues/TaskQueue.hpp"

using namespace Aspen;
using namespace Beam;
using namespace Beam::Python;
using namespace pybind11;

namespace {
  auto pipe_broken_exception = static_cast<object*>(nullptr);

  object to_python_exception(const std::exception_ptr& e) {
    if(!e) {
      return reinterpret_borrow<object>(PyExc_RuntimeError)("Broken.");
    }
    try {
      std::rethrow_exception(e);
    } catch(const error_already_set& error) {
      return error.value();
    } catch(const Beam::Python::PythonException& error) {
      return error.to_python();
    } catch(const PipeBrokenException& error) {
      return (*pipe_broken_exception)(error.what());
    } catch(const std::exception& error) {
      return reinterpret_borrow<object>(PyExc_RuntimeError)(error.what());
    } catch(...) {
      return reinterpret_borrow<object>(PyExc_RuntimeError)("Unknown error.");
    }
  }
}

void Beam::Python::export_base_publisher(pybind11::module& module) {
  class_<BasePublisher, std::shared_ptr<BasePublisher>>(
    module, "BasePublisher").
    def("apply",
      [] (const BasePublisher& self, const PythonFunction<void ()>& f) {
        auto release = GilRelease();
        self.with(f);
      });
}

void Beam::Python::export_base_queue(pybind11::module& module) {
  class_<BaseQueue, std::shared_ptr<BaseQueue>>(module, "BaseQueue").
    def("close", [] (BaseQueue& self, const object& exception) {
      if(!PyExceptionInstance_Check(exception.ptr())) {
        throw pybind11::type_error("close() requires an exception instance.");
      }
      auto e =
        std::make_exception_ptr(Beam::Python::PythonException(exception));
      auto release = GilRelease();
      self.close(e);
    }).
    def("close", static_cast<void (BaseQueue::*)(const std::exception_ptr&)>(
      &BaseQueue::close), call_guard<GilRelease>()).
    def("close", static_cast<void (BaseQueue::*)()>(&BaseQueue::close),
      call_guard<GilRelease>());
}

void Beam::Python::export_periodic_snapshot_publisher(
    pybind11::module& module) {
  using Publisher = PythonPeriodicSnapshotPublisher;
  export_snapshot_publisher<object, SharedObject>(module, "", "Object");
  class_<Publisher, std::shared_ptr<Publisher>,
      SnapshotPublisher<object, SharedObject>>(
        module, "PeriodicSnapshotPublisher").
    def(pybind11::init(&make_python_shared<Publisher,
      const PythonFunction<SharedObject ()>&, const std::shared_ptr<Timer>&>),
      arg("loader"), arg("timer").none(false), keep_alive<1, 3>());
}

void Beam::Python::export_publisher_reactor(pybind11::module& module) {
  module.def("monitor", [] (Publisher<object>& publisher) {
    return shared_box(publisher_reactor(publisher));
  }, call_guard<GilRelease>());
}

void Beam::Python::export_queue_reactor(pybind11::module& module) {
  export_reactor<QueueReactor<object>>(module, "QueueReactor").
    def(pybind11::init<std::shared_ptr<QueueReader<object>>>());
}

void Beam::Python::export_queues(pybind11::module& module) {
  export_base_publisher(module);
  export_base_queue(module);
  export_publisher_reactor(module);
  export_queue_suite<object>(module, "");
  export_queue_suite<std::function<void ()>>(module, "VoidFunction");
  export_sequence_publisher<object>(module, "");
  export_periodic_snapshot_publisher(module);
  export_routine_task_queue(module);
  export_task_queue(module);
  module.def("flush", [] (QueueReader<object>& queue, list l) {
    try {
      while(true) {
        auto value = [&] {
          auto release = GilRelease();
          return queue.pop();
        }();
        l.append(std::move(value));
      }
    } catch(const std::exception&) {}
  });
  pipe_broken_exception = new object(
    register_exception<PipeBrokenException>(module, "PipeBrokenException"));
  register_exception_translator([] (std::exception_ptr e) {
    try {
      if(e) {
        std::rethrow_exception(e);
      }
    } catch(const Beam::Python::PythonException& e) {
      auto instance = e.to_python();
      PyErr_SetObject(
        reinterpret_cast<PyObject*>(Py_TYPE(instance.ptr())), instance.ptr());
    }
  });
}

void Beam::Python::export_routine_task_queue(pybind11::module& module) {
  class_<PythonRoutineTaskQueue, std::shared_ptr<PythonRoutineTaskQueue>,
    QueueWriter<std::function<void ()>>>(module, "RoutineTaskQueue").
    def(pybind11::init(&make_python_shared<PythonRoutineTaskQueue>)).
    def("get_slot",
      [] (PythonRoutineTaskQueue& self,
          const PythonFunction<void (const SharedObject&)>& slot) {
        return make_strong_to_python_queue_writer(
          self.get_slot<SharedObject>(slot));
      }).
    def("get_slot",
      [] (PythonRoutineTaskQueue& self,
          const PythonFunction<void (const SharedObject&)>& slot,
          const PythonFunction<void (const object&)>& break_slot) {
        return make_strong_to_python_queue_writer(
          self.get_slot<SharedObject>(slot,
            [=] (const std::exception_ptr& e) {
              auto lock = GilLock();
              break_slot(to_python_exception(e));
            }));
      }).
    def("wait", &PythonRoutineTaskQueue::wait, call_guard<GilRelease>());
}

void Beam::Python::export_task_queue(pybind11::module& module) {
  class_<TaskQueue, std::shared_ptr<TaskQueue>,
    AbstractQueue<std::function<void ()>>>(module, "TaskQueue").
    def(pybind11::init()).
    def("get_slot",
      [] (TaskQueue& self, const PythonFunction<void (const object&)>& slot) {
        auto queue = self.get_slot<object>(slot);
        return make_strong_to_python_queue_writer(std::move(queue));
      }).
    def("get_slot",
      [] (TaskQueue& self, const PythonFunction<void (const object&)>& slot,
          const PythonFunction<void (const object&)>& break_slot) {
        auto queue = self.get_slot<object>(slot,
          [=] (const std::exception_ptr& e) {
            break_slot(to_python_exception(e));
          });
        return make_strong_to_python_queue_writer(std::move(queue));
      }).
    def("pop", &TaskQueue::pop, call_guard<GilRelease>());
  module.def("flush", [] (TaskQueue& queue) {
    flush(queue);
  });
}
