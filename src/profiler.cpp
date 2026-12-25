#include "csvscope/profiler.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace csvscope {
namespace {

bool is_ascii_space(char c) noexcept {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

std::string_view trim_ascii(std::string_view text) noexcept {
  while (!text.empty() && is_ascii_space(text.front())) {
    text.remove_prefix(1);
  }
  while (!text.empty() && is_ascii_space(text.back())) {
    text.remove_suffix(1);
  }
  return text;
}

bool parse_integer(std::string_view text, long long& out) {
  if (text.empty()) {
    return false;
  }
  if (text.front() == '+') {
    text.remove_prefix(1);
    if (text.empty() || text.front() == '+' || text.front() == '-') {
      return false;
    }
  }

  long long value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value, 10);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return false;
  }
  out = value;
  return true;
}

bool parse_number(std::string_view text, double& out) {
  if (text.empty()) {
    return false;
  }
  if (text.front() == '+') {
    text.remove_prefix(1);
    if (text.empty() || text.front() == '+' || text.front() == '-') {
      return false;
    }
  }

  double value = 0.0;
  const auto result = std::from_chars(
      text.data(), text.data() + text.size(), value, std::chars_format::general);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
      !std::isfinite(value)) {
    return false;
  }
  out = value;
  return true;
}

bool ascii_iequals(std::string_view left, std::string_view right) noexcept {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.size(); ++i) {
    char a = left[i];
    char b = right[i];
    if (a >= 'A' && a <= 'Z') {
      a = static_cast<char>(a - 'A' + 'a');
    }
    if (b >= 'A' && b <= 'Z') {
      b = static_cast<char>(b - 'A' + 'a');
    }
    if (a != b) {
      return false;
    }
  }
  return true;
}

bool is_boolean(std::string_view text) noexcept {
  return ascii_iequals(text, "true") || ascii_iequals(text, "false");
}

std::vector<std::string> normalize_headers(const std::vector<std::string>& raw) {
  std::vector<std::string> headers;
  headers.reserve(raw.size());
  std::unordered_set<std::string> used;

  for (std::size_t i = 0; i < raw.size(); ++i) {
    std::string base(trim_ascii(raw[i]));
    if (base.empty()) {
      base = "column_" + std::to_string(i + 1);
    }

    std::string candidate = base;
    std::size_t suffix = 2;
    while (!used.insert(candidate).second) {
      candidate = base + "_" + std::to_string(suffix);
      ++suffix;
    }
    headers.push_back(std::move(candidate));
  }

  return headers;
}

struct ColumnAccumulator {
  explicit ColumnAccumulator(std::string column_name) : name(std::move(column_name)) {}

  void add(const std::string& raw) {
    ++total;
    const std::string_view trimmed = trim_ascii(raw);
    if (trimmed.empty()) {
      ++missing;
      return;
    }

    ++non_missing;
    ++frequencies[raw];

    long long integer = 0;
    if (parse_integer(trimmed, integer)) {
      if (!int_bounds_set) {
        int_min = integer;
        int_max = integer;
        int_bounds_set = true;
      } else {
        int_min = std::min(int_min, integer);
        int_max = std::max(int_max, integer);
      }
    } else {
      all_integer = false;
    }

    double number = 0.0;
    if (parse_number(trimmed, number)) {
      if (!number_bounds_set) {
        min_number = number;
        max_number = number;
        number_bounds_set = true;
      } else {
        min_number = std::min(min_number, number);
        max_number = std::max(max_number, number);
      }

      numbers.push_back(number);
      const long double count = static_cast<long double>(numbers.size());
      const long double x = static_cast<long double>(number);
      const long double delta = x - mean;
      mean += delta / count;
      m2 += delta * (x - mean);
    } else {
      all_number = false;
    }

    if (is_boolean(trimmed)) {
      ++boolean_frequencies[ascii_iequals(trimmed, "true") ? "true" : "false"];
    } else {
      all_boolean = false;
    }
  }

  ColumnProfile finish(std::size_t max_values) const {
    ColumnProfile result;
    result.name = name;
    result.non_missing = non_missing;
    result.missing = missing;

    if (non_missing == 0) {
      result.type = ColumnType::Empty;
    } else if (all_integer) {
      result.type = ColumnType::Integer;
    } else if (all_number) {
      result.type = ColumnType::Floating;
    } else if (all_boolean) {
      result.type = ColumnType::Boolean;
    } else {
      result.type = ColumnType::Text;
    }

    const auto& used_frequencies =
        result.type == ColumnType::Boolean ? boolean_frequencies : frequencies;
    result.unique = static_cast<std::uint64_t>(used_frequencies.size());

    if (result.type == ColumnType::Integer || result.type == ColumnType::Floating) {
      result.min = min_number;
      result.max = max_number;
      result.mean = static_cast<double>(mean);
      result.stddev =
          numbers.empty()
              ? 0.0
              : std::sqrt(std::max(0.0, static_cast<double>(m2 / static_cast<long double>(numbers.size()))));

      std::vector<double> sorted = numbers;
      std::sort(sorted.begin(), sorted.end());
      if (!sorted.empty()) {
        const std::size_t middle = sorted.size() / 2;
        if (sorted.size() % 2 == 0) {
          result.median = (sorted[middle - 1] + sorted[middle]) / 2.0;
        } else {
          result.median = sorted[middle];
        }
      }
    }

    if (result.type == ColumnType::Integer && int_bounds_set) {
      result.int_min = int_min;
      result.int_max = int_max;
    }

    std::vector<ValueCount> values;
    values.reserve(used_frequencies.size());
    for (const auto& entry : used_frequencies) {
      values.push_back(ValueCount{entry.first, entry.second});
    }
    std::sort(values.begin(), values.end(), [](const ValueCount& left, const ValueCount& right) {
      if (left.count != right.count) {
        return left.count > right.count;
      }
      return left.value < right.value;
    });
    if (values.size() > max_values) {
      values.resize(max_values);
    }
    result.top_values = std::move(values);
    return result;
  }

  std::string name;
  std::uint64_t total = 0;
  std::uint64_t non_missing = 0;
  std::uint64_t missing = 0;

  bool all_integer = true;
  bool all_number = true;
  bool all_boolean = true;

  bool int_bounds_set = false;
  long long int_min = 0;
  long long int_max = 0;

  bool number_bounds_set = false;
  double min_number = 0.0;
  double max_number = 0.0;

  std::vector<double> numbers;
  long double mean = 0.0L;
  long double m2 = 0.0L;

  std::unordered_map<std::string, std::uint64_t> frequencies;
  std::unordered_map<std::string, std::uint64_t> boolean_frequencies;
};

}  // namespace

const char* to_string(ColumnType type) noexcept {
  switch (type) {
    case ColumnType::Empty:
      return "empty";
    case ColumnType::Integer:
      return "integer";
    case ColumnType::Floating:
      return "float";
    case ColumnType::Boolean:
      return "boolean";
    case ColumnType::Text:
      return "text";
  }
  return "text";
}

struct Profiler::Impl {
  explicit Impl(std::size_t max_values_in) : max_values(max_values_in) {}

  std::vector<ColumnAccumulator> columns;
  std::size_t max_values;
  std::uint64_t rows = 0;
};

Profiler::Profiler(std::vector<std::string> columns, std::size_t max_values)
    : impl_(std::make_unique<Impl>(max_values)) {
  impl_->columns.reserve(columns.size());
  for (const std::string& column : columns) {
    impl_->columns.emplace_back(column);
  }
}

Profiler::~Profiler() = default;
Profiler::Profiler(Profiler&&) noexcept = default;
Profiler& Profiler::operator=(Profiler&&) noexcept = default;

void Profiler::add_row(const CsvRow& row) {
  if (row.fields.size() != impl_->columns.size()) {
    throw CsvError(
        row.line,
        "expected " + std::to_string(impl_->columns.size()) + " fields, got " +
            std::to_string(row.fields.size()));
  }
  for (std::size_t i = 0; i < row.fields.size(); ++i) {
    impl_->columns[i].add(row.fields[i]);
  }
  ++impl_->rows;
}

Profile Profiler::finish() const {
  Profile result;
  result.rows = impl_->rows;
  result.columns.reserve(impl_->columns.size());
  for (const ColumnAccumulator& column : impl_->columns) {
    result.columns.push_back(column.finish(impl_->max_values));
  }
  return result;
}

Profile profile_stream(std::istream& input, const ProfileOptions& options) {
  CsvReader reader(input, options.delimiter);
  CsvRow row;
  if (!reader.next(row)) {
    throw CsvError(1, "CSV input is empty");
  }

  std::vector<std::string> headers;
  if (options.has_header) {
    headers = normalize_headers(row.fields);
  } else {
    headers.reserve(row.fields.size());
    for (std::size_t i = 0; i < row.fields.size(); ++i) {
      headers.push_back("column_" + std::to_string(i + 1));
    }
  }

  Profiler profiler(std::move(headers), options.max_values);
  if (!options.has_header) {
    profiler.add_row(row);
  }
  while (reader.next(row)) {
    profiler.add_row(row);
  }
  return profiler.finish();
}

}  // namespace csvscope
