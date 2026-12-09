#ifndef BEAM_TCP_SOCKET_WRITER_HPP
#define BEAM_TCP_SOCKET_WRITER_HPP
#include <condition_variable>
#include <mutex>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/write.hpp>
#include "Beam/IO/EndOfFileException.hpp"
#include "Beam/IO/SharedBuffer.hpp"
#include "Beam/IO/Writer.hpp"
#include "Beam/Network/NetworkDetails.hpp"
#include "Beam/Network/SocketException.hpp"
#include "Beam/Routines/Async.hpp"
#include "Beam/Utilities/Expect.hpp"

namespace Beam {

  /** Writes to a TCP socket. */
  class TcpSocketWriter {
    public:
      template<IsConstBuffer T>
      void write(const T& data);

    private:
      friend class TcpSocketChannel;
      std::shared_ptr<Details::TcpSocketEntry> m_socket;
      bool m_is_write_pending;
      std::condition_variable m_write_condition;

      TcpSocketWriter(std::shared_ptr<Details::TcpSocketEntry> socket);
      TcpSocketWriter(const TcpSocketWriter&) = delete;
      TcpSocketWriter& operator =(const TcpSocketWriter&) = delete;
      void end_write(bool is_write_pending);
  };

  template<IsConstBuffer T>
  void TcpSocketWriter::write(const T& data) {
    auto write_result = Async<void>();
    auto is_write_pending = false;
    m_socket->begin_write_operation();
    try {
      {
        auto lock = std::unique_lock(m_socket->m_mutex);
        while(m_is_write_pending) {
          m_write_condition.wait(lock);
        }
        if(!m_socket->m_is_open) {
          boost::throw_with_location(EndOfFileException());
        }
        auto error = boost::system::error_code();
        auto count = std::size_t(0);
        while(!error && count != data.get_size()) {
          count += m_socket->m_socket.write_some(boost::asio::buffer(
            data.get_data() + count, data.get_size() - count), error);
        }
        if(error == boost::asio::error::would_block) {
          m_is_write_pending = true;
          is_write_pending = true;
          boost::asio::async_write(m_socket->m_socket,
            boost::asio::buffer(data.get_data() + count,
              data.get_size() - count), [&] (const auto& error, auto size) {
                if(error) {
                  write_result.get_eval().set_exception(
                    SocketException(error.value(), error.message()));
                } else {
                  write_result.get_eval().set();
                }
              });
        } else if(error) {
          boost::throw_with_location(
            SocketException(error.value(), error.message()));
        }
      }
      if(is_write_pending) {
        write_result.get();
      }
    } catch(const std::exception&) {
      end_write(is_write_pending);
      throw_nested_with_location(EndOfFileException());
    }
    end_write(is_write_pending);
  }

  inline TcpSocketWriter::TcpSocketWriter(
    std::shared_ptr<Details::TcpSocketEntry> socket)
    : m_socket(std::move(socket)),
      m_is_write_pending(false) {}

  inline void TcpSocketWriter::end_write(bool is_write_pending) {
    if(is_write_pending) {
      auto lock = std::lock_guard(m_socket->m_mutex);
      m_is_write_pending = false;
      m_write_condition.notify_all();
    }
    m_socket->end_write_operation();
  }
}

#endif
