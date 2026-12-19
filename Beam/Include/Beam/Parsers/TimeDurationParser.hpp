#ifndef BEAM_TIME_DURATION_PARSER_HPP
#define BEAM_TIME_DURATION_PARSER_HPP
#include <cstdint>
#include <tuple>
#include <boost/date_time/posix_time/posix_time_types.hpp>
#include "Beam/Parsers/ConcatenateParser.hpp"
#include "Beam/Parsers/ConversionParser.hpp"
#include "Beam/Parsers/DecimalParser.hpp"
#include "Beam/Parsers/IntegralParser.hpp"

namespace Beam {
namespace Details {
  inline const auto time_fields_p = int_p >> ':' >> int_p >> ':' >> double_p;

  inline auto to_time_duration(const std::tuple<int, int, double>& fields) {
    auto& [hour, minute, second] = fields;
    return boost::posix_time::time_duration(hour, minute, 0,
      static_cast<std::uint64_t>(
        boost::posix_time::time_duration::ticks_per_second() * second));
  }
}

  /** Matches a time duration. */
  inline auto time_duration_parser() {
    return convert(Details::time_fields_p, Details::to_time_duration);
  }

  /** A parser that matches a time duration. */
  inline const auto time_duration_p = time_duration_parser();
}

#endif
