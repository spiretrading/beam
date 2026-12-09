#ifndef BEAM_ASYNC_WRITER_HPP
#define BEAM_ASYNC_WRITER_HPP
#include <exception>
#include <functional>
#include <iterator>
#include <mutex>
#include <type_traits>
#include <vector>
#include <boost/throw_exception.hpp>
#include "Beam/IO/SharedBuffer.hpp"
#include "Beam/IO/Writer.hpp"
#include "Beam/Pointers/Dereference.hpp"
#include "Beam/Pointers/LocalPtr.hpp"
#include "Beam/Queues/PipeBrokenException.hpp"
#include "Beam/Queues/RoutineTaskQueue.hpp"

namespace Beam {

  /**
   * Asynchronously writes to a destination using a Routine, combining writes
   * that are waiting on the destination into a single write.
   * @tparam W The Writer to write to.
   */
  template<typename W> requires IsWriter<dereference_t<W>>
  class AsyncWriter {
    public:

      /** The destination to write to. */
      using DestinationWriter = dereference_t<W>;

      /**
       * Constructs an AsyncWriter.
       * @param destination Used to initialize the destination of all writes.
       */
      template<Initializes<W> WF>
      explicit AsyncWriter(WF&& destination);

      template<IsConstBuffer T>
      void write(const T& data);
      template<IsConstBuffer T>
      void write(T&& data);

    private:
      local_ptr_t<W> m_destination;
      std::mutex m_mutex;
      std::exception_ptr m_exception;
      std::vector<SharedBuffer> m_pending;
      std::vector<SharedBuffer> m_batch;
      RoutineTaskQueue m_tasks;

      void push(SharedBuffer data);
      void flush();
  };

  template<typename W>
  AsyncWriter(W&&) -> AsyncWriter<std::remove_cvref_t<W>>;

  template<typename W> requires IsWriter<dereference_t<W>>
  template<Initializes<W> WF>
  AsyncWriter<W>::AsyncWriter(WF&& destination)
    : m_destination(std::forward<WF>(destination)) {}

  template<typename W> requires IsWriter<dereference_t<W>>
  template<IsConstBuffer B>
  void AsyncWriter<W>::write(const B& data) {
    push(SharedBuffer(data));
  }

  template<typename W> requires IsWriter<dereference_t<W>>
  template<IsConstBuffer B>
  void AsyncWriter<W>::write(B&& data) {
    push(SharedBuffer(std::forward<B>(data)));
  }

  template<typename W> requires IsWriter<dereference_t<W>>
  void AsyncWriter<W>::push(SharedBuffer data) {
    {
      auto lock = std::lock_guard(m_mutex);
      if(m_exception) {
        std::rethrow_exception(m_exception);
      }
      m_pending.push_back(std::move(data));
      if(m_pending.size() != 1) {
        return;
      }
    }
    try {
      m_tasks.push(std::bind_front(&AsyncWriter::flush, this));
    } catch(const PipeBrokenException&) {
      auto lock = std::lock_guard(m_mutex);
      std::rethrow_exception(m_exception);
    }
  }

  template<typename W> requires IsWriter<dereference_t<W>>
  void AsyncWriter<W>::flush() {
    static constexpr auto BATCH_SIZE = std::size_t(64 * 1024);
    {
      auto lock = std::lock_guard(m_mutex);
      m_batch.swap(m_pending);
    }
    try {
      auto i = m_batch.begin();
      while(i != m_batch.end()) {
        auto size = i->get_size();
        auto j = std::next(i);
        while(j != m_batch.end() && size + j->get_size() <= BATCH_SIZE) {
          size += j->get_size();
          ++j;
        }
        if(j == std::next(i)) {
          m_destination->write(*i);
        } else {
          auto data = SharedBuffer(size);
          reset(data);
          for(; i != j; ++i) {
            append(data, *i);
          }
          m_destination->write(data);
        }
        i = j;
      }
      m_batch.clear();
    } catch(const std::exception&) {
      m_batch.clear();
      {
        auto lock = std::lock_guard(m_mutex);
        m_exception = std::current_exception();
        m_pending.clear();
      }
      m_tasks.close();
      boost::throw_with_location(PipeBrokenException());
    }
  }
}

#endif
