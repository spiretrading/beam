#include <doctest/doctest.h>
#include "Beam/Network/IpAddress.hpp"
#include "Beam/Utilities/ToString.hpp"

using namespace Beam;

TEST_SUITE("IpAddress") {
  TEST_CASE("format") {
    auto address = IpAddress("127.0.0.1", 8080);
    REQUIRE(std::format("{}", address) == "127.0.0.1:8080");
    REQUIRE(std::format("{:>18}", address) == "    127.0.0.1:8080");
    REQUIRE(
      std::format("{}", IpAddress("localhost", 65535)) == "localhost:65535");
    REQUIRE(std::format("{}", IpAddress()) == ":0");
    REQUIRE(to_string(address) == "127.0.0.1:8080");
  }

  TEST_CASE("parser") {
    REQUIRE(
      parse<IpAddress>("192.168.0.1:1234") == IpAddress("192.168.0.1", 1234));
    REQUIRE_THROWS_AS(parse<IpAddress>("localhost"), ParserException);
  }

  TEST_CASE("address_list") {
    REQUIRE(parse<std::vector<IpAddress>>("[]").empty());
    auto addresses =
      parse<std::vector<IpAddress>>("[localhost:80, 10.0.0.1:9000]");
    REQUIRE(addresses == std::vector<IpAddress>{
      IpAddress("localhost", 80), IpAddress("10.0.0.1", 9000)});
    REQUIRE_THROWS_AS(
      parse<std::vector<IpAddress>>("[localhost, 10.0.0.1:9000]"),
      ParserException);
    REQUIRE_THROWS_AS(
      parse<std::vector<IpAddress>>("[localhost:80, 10.0.0.1]"),
      ParserException);
  }

  TEST_CASE("round_trip") {
    auto source = "127.0.0.1";
    auto value = IpAddress::string_to_int(source);
    auto result = IpAddress::int_to_string(value);
    REQUIRE(result == source);
  }

  TEST_CASE("construct_getters") {
    auto address = IpAddress("10.0.0.5", 8080);
    REQUIRE(address.get_host() == "10.0.0.5");
    REQUIRE(address.get_port() == 8080);
  }

  TEST_CASE("ostream_output") {
    auto address = IpAddress("1.2.3.4", 42);
    REQUIRE(to_string(address) == "1.2.3.4:42");
  }

  TEST_CASE("zero_address") {
    auto source = "0.0.0.0";
    auto value = IpAddress::string_to_int(source);
    auto result = IpAddress::int_to_string(value);
    REQUIRE(result == source);
  }

  TEST_CASE("default_construct_equality") {
    auto a = IpAddress();
    auto b = IpAddress();
    REQUIRE(a == b);
  }
}
