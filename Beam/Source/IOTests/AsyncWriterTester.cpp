#include <stdexcept>
#include <string>
#include <doctest/doctest.h>
#include "Beam/IO/AsyncWriter.hpp"
#include "Beam/IO/BufferWriter.hpp"
#include "Beam/IO/SharedBuffer.hpp"
#include "Beam/Queues/Queue.hpp"
#include "Beam/Routines/RoutineHandler.hpp"

using namespace Beam;

namespace {
  struct GatedWriter {
    Queue<std::string>* m_writes;
    Queue<int>* m_gate;

    template<IsConstBuffer T>
    void write(const T& data) {
      m_writes->push(std::string(data.get_data(), data.get_size()));
      m_gate->pop();
    }
  };

  struct FailingWriter {
    Queue<std::string>* m_writes;

    template<IsConstBuffer T>
    void write(const T& data) {
      m_writes->push(std::string(data.get_data(), data.get_size()));
      throw std::runtime_error("Write failed.");
    }
  };
}

TEST_SUITE("AsyncWriter") {
  TEST_CASE("write_raw_appends") {
    auto buffer = SharedBuffer();
    {
      auto writer =
        AsyncWriter(std::make_unique<BufferWriter<SharedBuffer>>(Ref(buffer)));
      writer.write(from<SharedBuffer>("hello"));
    }
    REQUIRE(buffer == "hello");
  }

  TEST_CASE("write_buffer_appends") {
    auto buffer = SharedBuffer();
    {
      auto writer =
        AsyncWriter(std::make_unique<BufferWriter<SharedBuffer>>(Ref(buffer)));
      auto source = from<SharedBuffer>("abc");
      writer.write(source);
      REQUIRE(source == "abc");
    }
    REQUIRE(buffer == "abc");
  }

  TEST_CASE("write_move_appends") {
    auto buffer = SharedBuffer();
    {
      auto writer =
        AsyncWriter(std::make_unique<BufferWriter<SharedBuffer>>(Ref(buffer)));
      writer.write(from<SharedBuffer>("xyz"));
    }
    REQUIRE(buffer == "xyz");
  }

  TEST_CASE("multiple_writes_append_in_order") {
    auto buffer = SharedBuffer();
    {
      auto writer =
        AsyncWriter(std::make_unique<BufferWriter<SharedBuffer>>(Ref(buffer)));
      writer.write(from<SharedBuffer>("ab"));
      writer.write(from<SharedBuffer>("cd"));
      writer.write(from<SharedBuffer>("ef"));
    }
    REQUIRE(buffer == "abcdef");
  }

  TEST_CASE("pending_writes_combine") {
    auto writes = Queue<std::string>();
    auto gate = Queue<int>();
    auto writer = AsyncWriter(GatedWriter(&writes, &gate));
    writer.write(from<SharedBuffer>("a"));
    REQUIRE(writes.pop() == "a");
    writer.write(from<SharedBuffer>("b"));
    writer.write(from<SharedBuffer>("cd"));
    writer.write(from<SharedBuffer>("e"));
    gate.push(0);
    REQUIRE(writes.pop() == "bcde");
    writer.write(from<SharedBuffer>("f"));
    gate.push(0);
    REQUIRE(writes.pop() == "f");
    gate.push(0);
  }

  TEST_CASE("combined_write_limit") {
    const auto SIZE = 40 * 1024;
    auto writes = Queue<std::string>();
    auto gate = Queue<int>();
    auto writer = AsyncWriter(GatedWriter(&writes, &gate));
    writer.write(from<SharedBuffer>("a"));
    REQUIRE(writes.pop() == "a");
    writer.write(from<SharedBuffer>(std::string(SIZE, 'b')));
    writer.write(from<SharedBuffer>(std::string(SIZE, 'c')));
    writer.write(from<SharedBuffer>("d"));
    gate.push(0);
    REQUIRE(writes.pop() == std::string(SIZE, 'b'));
    gate.push(0);
    REQUIRE(writes.pop() == std::string(SIZE, 'c') + "d");
    gate.push(0);
  }

  TEST_CASE("write_after_failure") {
    auto writes = Queue<std::string>();
    auto writer = AsyncWriter(FailingWriter(&writes));
    writer.write(from<SharedBuffer>("a"));
    REQUIRE(writes.pop() == "a");
    flush_pending_routines();
    REQUIRE_THROWS_AS(
      writer.write(from<SharedBuffer>("b")), std::runtime_error);
    REQUIRE_THROWS_AS(
      writer.write(from<SharedBuffer>("c")), std::runtime_error);
  }

  TEST_CASE("write_zero_bytes_noop") {
    auto buffer = SharedBuffer();
    {
      auto writer =
        AsyncWriter(std::make_unique<BufferWriter<SharedBuffer>>(Ref(buffer)));
      writer.write(SharedBuffer());
    }
    REQUIRE(buffer.get_size() == 0);
  }
}
