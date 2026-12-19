#include <boost/date_time/posix_time/time_parsers.hpp>
#include <doctest/doctest.h>
#include "Beam/Parsers/DateTimeParser.hpp"
#include "Beam/Parsers/ReaderParserStream.hpp"

using namespace Beam;
using namespace boost::posix_time;

TEST_SUITE("DateTimeParser") {
  TEST_CASE("read_date_time") {
    auto parser = date_time_parser();
    auto source = to_parser_stream("2003-02-11 23:59:59.5,");
    auto value = ptime();
    REQUIRE(parser.read(source, value));
    REQUIRE(value == time_from_string("2003-02-11 23:59:59.5"));
    REQUIRE(source.read());
    REQUIRE(source.peek() == ',');
    source = to_parser_stream("2003-02-11 00:00:00");
    REQUIRE(parser.read(source));
    source = to_parser_stream("2003-02-11");
    REQUIRE(!parser.read(source, value));
    source = to_parser_stream("13:04:53.1");
    REQUIRE(!parser.read(source, value));
  }

  TEST_CASE("invalid_time_of_day") {
    for(auto text : {"2003-02-11 24:00:00", "2003-02-11 09:60:00",
        "2003-02-11 09:30:60", "2003-02-11 -1:00:00", "2003-02-11 09:-1:00",
        "2003-02-11 09:30:-0.5"}) {
      CAPTURE(text);
      auto source = to_parser_stream(text);
      auto value = ptime();
      REQUIRE(!date_time_p.read(source, value));
      REQUIRE(!date_time_p.read(source));
      REQUIRE(date_p.read(source));
    }
  }
}
