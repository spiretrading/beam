#ifndef BEAM_DATE_TIME_PARSER_HPP
#define BEAM_DATE_TIME_PARSER_HPP
#include <boost/date_time/posix_time/posix_time_types.hpp>
#include "Beam/Parsers/ConcatenateParser.hpp"
#include "Beam/Parsers/ConversionParser.hpp"
#include "Beam/Parsers/DateParser.hpp"
#include "Beam/Parsers/SubParserStream.hpp"
#include "Beam/Parsers/TimeDurationParser.hpp"

namespace Beam {
namespace Details {
  struct TimeOfDayParser {
    using Result = boost::posix_time::time_duration;

    template<IsParserStream S>
    bool read(S& source, Result& value) const {
      auto context = SubParserStream<S>(source);
      auto fields = parser_result_t<decltype(time_fields_p)>();
      auto& [hour, minute, second] = fields;
      if(!time_fields_p.read(context, fields) || hour < 0 || hour >= 24 ||
          minute < 0 || minute >= 60 || second < 0 || second >= 60) {
        return false;
      }
      value = to_time_duration(fields);
      context.accept();
      return true;
    }

    template<IsParserStream S>
    bool read(S& source) const {
      auto value = Result();
      return read(source, value);
    }
  };
}

  /** Matches a date and time of day in the form yyyy-mm-dd hh:mm:ss. */
  inline auto date_time_parser() {
    return convert(date_p >> ' ' >> Details::TimeOfDayParser(),
      [] (const std::tuple<boost::gregorian::date,
          boost::posix_time::time_duration>& source) {
        return boost::posix_time::ptime(std::get<0>(source),
          std::get<1>(source));
      });
  }

  /** A parser for a date and time of day in the form yyyy-mm-dd hh:mm:ss. */
  inline const auto date_time_p = date_time_parser();
}

#endif
