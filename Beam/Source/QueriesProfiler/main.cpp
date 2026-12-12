#include <cmath>
#include <cstdio>
#include <print>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/optional/optional.hpp>
#include <tclap/CmdLine.h>
#include "Beam/Parsers/Parse.hpp"
#include "Beam/QueriesProfiler/AsyncProfileDataStore.hpp"
#include "Beam/QueriesProfiler/BufferedProfileDataStore.hpp"
#include "Beam/QueriesProfiler/Entry.hpp"
#include "Beam/QueriesProfiler/MySqlProfileDataStore.hpp"
#include "Beam/Sql/MySqlConfig.hpp"
#include "Beam/Utilities/ReportException.hpp"
#include "Beam/Utilities/ToString.hpp"

using namespace Beam;
using namespace boost;
using namespace boost::posix_time;

namespace {
  struct ProfileConfig {
    int m_index_count;
    int m_seed_count;
    std::size_t m_buffer_size;
    int m_iterations;
    ptime m_start_time;
    time_duration m_time_step;
    std::vector<std::string> m_names;
  };

  std::vector<std::string> make_names(int count) {
    auto names = std::vector<std::string>();
    for(auto i = 0; i < count; ++i) {
      auto name = std::string();
      do {
        name.clear();
        for(auto j = 0; j < 4; ++j) {
          name += 'A' + static_cast<char>(std::rand() % 26);
        }
      } while(std::find(names.begin(), names.end(), name) != names.end());
      names.push_back(name);
    }
    return names;
  }

  template<typename DataStore>
  void profile_writes(DataStore& data_store, const ProfileConfig& config) {
    data_store.clear();
    auto start = microsec_clock::universal_time();
    auto groups = static_cast<int>(std::ceil(std::log2(
      static_cast<double>(config.m_index_count) / config.m_seed_count)));
    auto range = static_cast<int>(std::pow(2, groups));
    auto timestamp = config.m_start_time;
    auto sequences = std::unordered_map<std::string, Beam::Sequence>();
    for(auto i = 0; i < config.m_iterations; ++i) {
      auto group = std::abs(
        static_cast<int>(std::log2(1 + (std::rand() % range))) - (groups - 1));
      auto lower_index =
        config.m_seed_count * static_cast<int>(std::pow(2, group) - 1);
      auto group_size =
        config.m_seed_count * static_cast<int>(std::pow(2, group));
      auto index = lower_index + (std::rand() % group_size);
      if(index >= config.m_index_count) {
        index = lower_index + (index - config.m_index_count);
      }
      auto entry = Entry(config.m_names[index], std::rand() % 100,
        std::rand() % 10000000, std::rand() % 10000000, "dummy", timestamp);
      auto& sequence = sequences[entry.m_name];
      sequence = increment(sequence);
      auto sequenced_indexed_entry =
        SequencedValue(IndexedValue(entry, entry.m_name), sequence);
      data_store.store(sequenced_indexed_entry);
      timestamp += config.m_time_step;
    }
    data_store.close();
    auto end = microsec_clock::universal_time();
    auto elapsed = end - start;
    auto rate = config.m_iterations / elapsed.total_seconds();
    std::println("profile_writes: {} {}", to_string(elapsed), rate);
    std::fflush(stdout);
  }

  template<typename DataStore>
  void profile_reads(DataStore& data_store, const ProfileConfig& config) {
    auto end_timestamp =
      config.m_start_time + config.m_time_step * config.m_iterations;
    auto start = microsec_clock::universal_time();
    auto count = 0;
    for(auto i = 0; i < config.m_iterations; ++i) {
      auto& name = config.m_names[std::rand() % config.m_index_count];
      auto start_time = config.m_start_time + milliseconds(std::rand() %
        (end_timestamp - config.m_start_time).total_milliseconds());
      auto end_time = start_time + milliseconds(std::rand() %
        (end_timestamp - start_time).total_milliseconds());
      auto query = EntryQuery();
      query.set_index(name);
      query.set_range(start_time, end_time);
      query.set_snapshot_limit(SnapshotLimit::UNLIMITED);
      auto result = data_store.load_entries(query);
      count += result.size();
    }
    data_store.close();
    auto end = microsec_clock::universal_time();
    auto elapsed = end - start;
    auto rate = config.m_iterations / elapsed.total_seconds();
    std::println("profile_reads: {} {}", to_string(elapsed), rate);
    std::fflush(stdout);
  }

  void profile_buffered_data_store(
      const MySqlConfig& mysql_config, const ProfileConfig& profile_config) {
    std::println("BufferedDataStore");
    std::fflush(stdout);
    {
      auto mysql_data_store = MySqlProfileDataStore(
        mysql_config.m_address, mysql_config.m_schema, mysql_config.m_username,
        mysql_config.m_password);
      auto data_store = BufferedProfileDataStore(
        &mysql_data_store, profile_config.m_buffer_size);
      profile_writes(data_store, profile_config);
    }
    {
      auto mysql_data_store = MySqlProfileDataStore(
        mysql_config.m_address, mysql_config.m_schema, mysql_config.m_username,
        mysql_config.m_password);
      auto data_store = BufferedProfileDataStore(
        &mysql_data_store, profile_config.m_buffer_size);
      profile_reads(data_store, profile_config);
    }
  }

  void profile_async_data_store(
      const MySqlConfig& mysql_config, const ProfileConfig& profile_config) {
    std::println("AsyncDataStore");
    std::fflush(stdout);
    {
      auto mysql_data_store = MySqlProfileDataStore(
        mysql_config.m_address, mysql_config.m_schema, mysql_config.m_username,
        mysql_config.m_password);
      auto data_store = AsyncProfileDataStore(&mysql_data_store);
      profile_writes(data_store, profile_config);
    }
    {
      auto mysql_data_store = MySqlProfileDataStore(
        mysql_config.m_address, mysql_config.m_schema, mysql_config.m_username,
        mysql_config.m_password);
      auto data_store = AsyncProfileDataStore(&mysql_data_store);
      profile_reads(data_store, profile_config);
    }
  }
}

int main(int argc, const char** argv) {
  std::srand(static_cast<unsigned int>(std::time(nullptr)));
  try {
    auto command = TCLAP::CmdLine("");
    auto address = TCLAP::ValueArg<std::string>("a", "address",
      "Address of the MySQL database.", false, "127.0.0.1:3306", "host:port");
    auto username = TCLAP::ValueArg<std::string>(
      "u", "username", "MySQL username.", false, "spireadmin", "name");
    auto password = TCLAP::ValueArg<std::string>(
      "p", "password", "MySQL password.", true, "", "password");
    auto schema = TCLAP::ValueArg<std::string>("s", "schema",
      "MySQL schema, its entries table is cleared.", false,
      "data_store_profiler", "name");
    auto indexes = TCLAP::ValueArg<int>("", "indexes",
      "Number of names the entries are stored under.", false, 3000, "count");
    auto seeds = TCLAP::ValueArg<int>("", "seeds",
      "Number of names receiving the largest share of the entries.", false,
      100, "count");
    auto buffer = TCLAP::ValueArg<std::size_t>("", "buffer",
      "Number of entries the BufferedDataStore holds before storing them.",
      false, 100000, "count");
    auto iterations = TCLAP::ValueArg<int>("i", "iterations",
      "Number of entries to store and of queries to load.", false, 1000000,
      "count");
    auto start = TCLAP::ValueArg<std::string>("", "start",
      "Timestamp of the first entry.", false, "2016-01-01 00:00:00", "time");
    auto step = TCLAP::ValueArg<int>(
      "", "step", "Milliseconds between entries.", false, 10, "milliseconds");
    command.add(address);
    command.add(username);
    command.add(password);
    command.add(schema);
    command.add(indexes);
    command.add(seeds);
    command.add(buffer);
    command.add(iterations);
    command.add(start);
    command.add(step);
    command.parse(argc, argv);
    auto mysql_config = MySqlConfig(parse<IpAddress>(address.getValue()),
      username.getValue(), password.getValue(), schema.getValue());
    auto profile_config = ProfileConfig(
      indexes.getValue(), seeds.getValue(), buffer.getValue(),
      iterations.getValue(), time_from_string(start.getValue()),
      milliseconds(step.getValue()), make_names(indexes.getValue()));
    profile_buffered_data_store(mysql_config, profile_config);
    profile_async_data_store(mysql_config, profile_config);
  } catch(...) {
    report_current_exception();
    return -1;
  }
  return 0;
}
