#pragma once

#include "csvscope/csv.hpp"

#include <cstddef>
#include <cstdint>
#include <istream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace csvscope {

enum class ColumnType {
  Empty,
  Integer,
  Floating,
  Boolean,
  Text,
};

const char* to_string(ColumnType type) noexcept;

struct ValueCount {
  std::string value;
  std::uint64_t count = 0;
};

struct ColumnProfile {
  std::string name;
  ColumnType type = ColumnType::Empty;
  std::uint64_t non_missing = 0;
  std::uint64_t missing = 0;
  std::uint64_t unique = 0;

  // Present for Integer and Floating columns. Integer columns additionally
  // expose their exact bounds in int_min and int_max.
  std::optional<long long> int_min;
  std::optional<long long> int_max;
  std::optional<double> min;
  std::optional<double> max;
  std::optional<double> mean;
  std::optional<double> median;
  std::optional<double> stddev;

  std::vector<ValueCount> top_values;
};

struct Profile {
  std::string source;
  std::uint64_t rows = 0;
  std::vector<ColumnProfile> columns;
};

struct ProfileOptions {
  char delimiter = ',';
  bool has_header = true;
  std::size_t max_values = 3;
};

// Builds column profiles for all rows in a CSV stream. The source field of the
// returned Profile is left empty so callers can supply a file name or label.
Profile profile_stream(std::istream& input, const ProfileOptions& options = {});

class Profiler {
 public:
  explicit Profiler(std::vector<std::string> columns, std::size_t max_values = 3);
  ~Profiler();

  Profiler(Profiler&&) noexcept;
  Profiler& operator=(Profiler&&) noexcept;
  Profiler(const Profiler&) = delete;
  Profiler& operator=(const Profiler&) = delete;

  void add_row(const CsvRow& row);
  Profile finish() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace csvscope
