#ifndef BEAM_TCP_SOCKET_READER_HPP
#define BEAM_TCP_SOCKET_READER_HPP
#include <boost/throw_exception.hpp>
#include "Beam/IO/EndOfFileException.hpp"
#include "Beam/IO/Reader.hpp"
#include "Beam/Network/NetworkDetails.hpp"
#include "Beam/Network/SocketException.hpp"
#include "Beam/Routines/Async.hpp"
#include "Beam/Utilities/Expect.hpp"

namespace Beam {

  /** Reads from a TCP socket. */
  class TcpSocketReader {
    public:
      bool poll() const;
      template<IsBuffer R>
      std::size_t read(Out<R> destination, std::size_t size = -1);

    private:
      friend class TcpSocketChannel;
      std::shared_ptr<Details::TcpSocketEntry> m_socket;
      int m_direct_count;

      TcpSocketReader(std::shared_ptr<Details::TcpSocketEntry> socket);
      TcpSocketReader(const TcpSocketReader&) = delete;
      TcpSocketReader& operator =(const TcpSocketReader&) = delete;
  };

  inline bool TcpSocketReader::poll() const {
    auto command = boost::asio::socket_base::bytes_readable(true);
    {
      auto lock = std::lock_guard(m_socket->m_mutex);
      try {
        m_socket->m_socket.io_control(command);
      } catch(const std::exception&) {
        return false;
      }
    }
    return command.get() > 0;
  }

  template<IsBuffer R>
  std::size_t TcpSocketReader::read(Out<R> destination, std::size_t size) {
    static const auto DEFAULT_READ_SIZE = std::size_t(8 * 1024);
    static constexpr auto BATCH_SIZE = 128;
    auto available_size = destination->grow(std::min(DEFAULT_READ_SIZE, size));
    auto read_result = Async<std::size_t>();
    auto is_read_pending = false;
    auto result = std::size_t(0);
    try {
      {
        auto lock = std::lock_guard(m_socket->m_mutex);
        if(!m_socket->m_is_open) {
          boost::throw_with_location(EndOfFileException());
        }
        auto error = boost::system::error_code(boost::asio::error::would_block);
        if(m_direct_count != BATCH_SIZE - 1) {
          result = m_socket->m_socket.read_some(boost::asio::buffer(
            get_mutable_suffix(*destination, available_size), available_size),
            error);
        }
        if(!error) {
          ++m_direct_count;
        } else if(error != boost::asio::error::would_block) {
          boost::throw_with_location(
            SocketException(error.value(), error.message()));
        } else {
          m_direct_count = 0;
          m_socket->m_is_read_pending = true;
          is_read_pending = true;
          m_socket->m_socket.async_read_some(boost::asio::buffer(
            get_mutable_suffix(*destination, available_size), available_size),
            [&] (const auto& error, auto read_size) {
              if(error) {
                read_result.get_eval().set_exception(
                  SocketException(error.value(), error.message()));
              } else {
                read_result.get_eval().set(read_size);
              }
            });
        }
      }
      if(is_read_pending) {
        result = read_result.get();
      }
    } catch(const std::exception&) {
      if(is_read_pending) {
        m_socket->end_read_operation();
      }
      throw_nested_with_location(EndOfFileException());
    }
    if(is_read_pending) {
      m_socket->end_read_operation();
    }
    destination->shrink(available_size - result);
    return result;
  }

  inline TcpSocketReader::TcpSocketReader(
    std::shared_ptr<Details::TcpSocketEntry> socket)
    : m_socket(std::move(socket)),
      m_direct_count(0) {}
}

#endif
