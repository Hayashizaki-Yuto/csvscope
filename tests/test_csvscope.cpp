#include "csvscope/csv.hpp"
#include "csvscope/profiler.hpp"
#include "csvscope/report.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

template <typename Left, typename Right>
void check_equal(
    const Left& left,
    const Right& right,
    const char* left_expr,
    const char* right_expr,
    int line) {
  ++g_checks;
  if (!(left == right)) {
    ++g_failures;
    std::cerr << "  CHECK_EQ failed at line " << line << ": " << left_expr << " == "
              << right_expr << "\n";
  }
}

void check_near(double actual, double expected, double tolerance, const char* expr, int line) {
  ++g_checks;
  if (std::fabs(actual - expected) > tolerance) {
    ++g_failures;
    std::cerr << "  CHECK_NEAR failed at line " << line << ": " << expr << " (actual " << actual
              << ", expected " << expected << ", tolerance " << tolerance << ")\n";
  }
}

void check_contains(
    const std::string& haystack,
    const std::string& needle,
    const char* expr,
    int line) {
  ++g_checks;
  if (haystack.find(needle) == std::string::npos) {
    ++g_failures;
    std::cerr << "  CHECK_CONTAINS failed at line " << line << ": " << expr
              << " did not contain [" << needle << "]\n";
  }
}

template <typename Function>
void expect_csv_error(
    Function&& function,
    std::size_t expected_line,
    const std::string& fragment,
    int line) {
  ++g_checks;
  try {
    function();
    ++g_failures;
    std::cerr << "  expected CsvError at line " << line << ", but nothing was thrown\n";
  } catch (const csvscope::CsvError& error) {
    const std::string message = error.what();
    if (error.line() != expected_line || message.find(fragment) == std::string::npos) {
      ++g_failures;
      std::cerr << "  wrong CsvError at line " << line << ": [" << message << "] (line "
                << error.line() << ", expected line " << expected_line << " and fragment ["
                << fragment << "])\n";
    }
  } catch (const std::exception& error) {
    ++g_failures;
    std::cerr << "  wrong exception type at line " << line << ": " << error.what() << "\n";
  }
}

#define CHECK(condition)                                                           \
  do {                                                                             \
    ++g_checks;                                                                    \
    if (!(condition)) {                                                            \
      ++g_failures;                                                                \
      std::cerr << "  CHECK failed at line " << __LINE__ << ": " #condition "\n"; \
    }                                                                              \
  } while (false)

#define CHECK_EQ(left, right) check_equal((left), (right), #left, #right, __LINE__)
#define CHECK_NEAR(actual, expected, tolerance) \
  check_near((actual), (expected), (tolerance), #actual, __LINE__)
#define CHECK_CONTAINS(haystack, needle) check_contains((haystack), (needle), #haystack, __LINE__)
#define EXPECT_CSV_ERROR(function, line, fragment) \
  expect_csv_error((function), (line), (fragment), __LINE__)

csvscope::Profile profile_text(
    const std::string& text,
    csvscope::ProfileOptions options = {}) {
  std::istringstream input(text);
  return csvscope::profile_stream(input, options);
}

void run_test(const char* name, void (*function)()) {
  const int failures_before = g_failures;
  try {
    function();
  } catch (const std::exception& error) {
    ++g_failures;
    std::cerr << "  unexpected exception: " << error.what() << "\n";
  } catch (...) {
    ++g_failures;
    std::cerr << "  unexpected non-standard exception\n";
  }
  if (g_failures == failures_before) {
    std::cout << "[PASS] " << name << "\n";
  } else {
    std::cerr << "[FAIL] " << name << "\n";
  }
}

void test_parse_quoted_fields() {
  const std::string input =
      "\xEF\xBB\xBF"
      "id,note,amount\r\n"
      "1,\"hello, world\",\"10.50\"\r\n"
      "2,\"line1\r\nline2\",20\r\n"
      "3,\"say \"\"hi\"\"\",30\r\n";

  std::istringstream stream(input);
  csvscope::CsvReader reader(stream);
  csvscope::CsvRow row;

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{1});
  CHECK_EQ(row.fields.size(), std::size_t{3});
  CHECK_EQ(row.fields[0], std::string("id"));
  CHECK_EQ(row.fields[1], std::string("note"));
  CHECK_EQ(row.fields[2], std::string("amount"));

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{2});
  CHECK_EQ(row.fields[1], std::string("hello, world"));
  CHECK_EQ(row.fields[2], std::string("10.50"));

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{3});
  CHECK_EQ(row.fields[1], std::string("line1\nline2"));
  CHECK_EQ(row.fields[2], std::string("20"));

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{5});
  CHECK_EQ(row.fields[1], std::string("say \"hi\""));
  CHECK_EQ(row.fields[2], std::string("30"));

  CHECK(!reader.next(row));
  CHECK(!reader.next(row));
}

void test_blank_lines_and_empty_fields() {
  std::istringstream stream("a,b,\n\n1,2,\n\n3,4,\n\n");
  csvscope::CsvReader reader(stream);
  csvscope::CsvRow row;

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{1});
  CHECK_EQ(row.fields.size(), std::size_t{3});
  CHECK_EQ(row.fields[2], std::string(""));

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{3});
  CHECK_EQ(row.fields[0], std::string("1"));
  CHECK_EQ(row.fields[2], std::string(""));

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{5});
  CHECK_EQ(row.fields[1], std::string("4"));
  CHECK_EQ(row.fields[2], std::string(""));
  CHECK(!reader.next(row));
}

void test_bare_cr_and_crlf() {
  std::istringstream stream("a,b\r1,2\r\n3,4\n");
  csvscope::CsvReader reader(stream);
  csvscope::CsvRow row;

  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{1});
  CHECK_EQ(row.fields[1], std::string("b"));
  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{2});
  CHECK_EQ(row.fields[0], std::string("1"));
  CHECK(reader.next(row));
  CHECK_EQ(row.line, std::size_t{3});
  CHECK_EQ(row.fields[1], std::string("4"));
  CHECK(!reader.next(row));
}

void test_parser_errors() {
  EXPECT_CSV_ERROR(
      [] { profile_text("a,b\n1,\"oops\n2,3\n"); }, std::size_t{2}, "unterminated quoted field");
  EXPECT_CSV_ERROR(
      [] { profile_text("a,b\n1,ab\"cd\n"); }, std::size_t{2}, "unexpected quote in unquoted field");
  EXPECT_CSV_ERROR(
      [] { profile_text("a,b\n1,\"x\"y\n"); },
      std::size_t{2},
      "unexpected character after closing quote");
}

void test_profiler_inference_and_stats() {
  const std::string input =
      "id,score,active,region,blank,mixed\n"
      "1,10.5,true,North,,1\n"
      "2,20.5,FALSE,South,,x\n"
      "3,,true,North,,3\n"
      "4,40.5,false,East,,4\n";

  const csvscope::Profile profile = profile_text(input);
  CHECK_EQ(profile.rows, std::uint64_t{4});
  CHECK_EQ(profile.columns.size(), std::size_t{6});
  if (profile.columns.size() != 6) {
    return;
  }

  const csvscope::ColumnProfile& id = profile.columns[0];
  CHECK_EQ(id.name, std::string("id"));
  CHECK(id.type == csvscope::ColumnType::Integer);
  CHECK_EQ(id.non_missing, std::uint64_t{4});
  CHECK_EQ(id.missing, std::uint64_t{0});
  CHECK_EQ(id.unique, std::uint64_t{4});
  CHECK(id.int_min.has_value() && *id.int_min == 1);
  CHECK(id.int_max.has_value() && *id.int_max == 4);
  CHECK(id.mean.has_value());
  CHECK_NEAR(id.mean.value_or(0.0), 2.5, 1e-9);
  CHECK(id.median.has_value());
  CHECK_NEAR(id.median.value_or(0.0), 2.5, 1e-9);
  CHECK(id.stddev.has_value());
  CHECK_NEAR(id.stddev.value_or(0.0), 1.118033988749895, 1e-9);

  const csvscope::ColumnProfile& score = profile.columns[1];
  CHECK(score.type == csvscope::ColumnType::Floating);
  CHECK_EQ(score.non_missing, std::uint64_t{3});
  CHECK_EQ(score.missing, std::uint64_t{1});
  CHECK_EQ(score.unique, std::uint64_t{3});
  CHECK(!score.int_min.has_value());
  CHECK(score.mean.has_value());
  CHECK_NEAR(score.mean.value_or(0.0), 23.833333333333332, 1e-9);
  CHECK(score.median.has_value());
  CHECK_NEAR(score.median.value_or(0.0), 20.5, 1e-9);
  CHECK(score.stddev.has_value());
  CHECK_NEAR(score.stddev.value_or(0.0), 12.47219128924657, 1e-9);
  CHECK(score.min.has_value() && score.max.has_value());
  CHECK_NEAR(score.min.value_or(0.0), 10.5, 1e-9);
  CHECK_NEAR(score.max.value_or(0.0), 40.5, 1e-9);

  const csvscope::ColumnProfile& active = profile.columns[2];
  CHECK(active.type == csvscope::ColumnType::Boolean);
  CHECK_EQ(active.unique, std::uint64_t{2});
  CHECK(!active.mean.has_value());
  CHECK_EQ(active.top_values.size(), std::size_t{2});
  if (active.top_values.size() == 2) {
    CHECK_EQ(active.top_values[0].value, std::string("false"));
    CHECK_EQ(active.top_values[0].count, std::uint64_t{2});
    CHECK_EQ(active.top_values[1].value, std::string("true"));
    CHECK_EQ(active.top_values[1].count, std::uint64_t{2});
  }

  const csvscope::ColumnProfile& region = profile.columns[3];
  CHECK(region.type == csvscope::ColumnType::Text);
  CHECK_EQ(region.unique, std::uint64_t{3});
  CHECK_EQ(region.top_values.size(), std::size_t{3});
  if (region.top_values.size() == 3) {
    CHECK_EQ(region.top_values[0].value, std::string("North"));
    CHECK_EQ(region.top_values[0].count, std::uint64_t{2});
    CHECK_EQ(region.top_values[1].value, std::string("East"));
    CHECK_EQ(region.top_values[2].value, std::string("South"));
  }

  const csvscope::ColumnProfile& blank = profile.columns[4];
  CHECK(blank.type == csvscope::ColumnType::Empty);
  CHECK_EQ(blank.non_missing, std::uint64_t{0});
  CHECK_EQ(blank.missing, std::uint64_t{4});
  CHECK_EQ(blank.unique, std::uint64_t{0});
  CHECK(!blank.mean.has_value());
  CHECK(blank.top_values.empty());

  const csvscope::ColumnProfile& mixed = profile.columns[5];
  CHECK(mixed.type == csvscope::ColumnType::Text);
  CHECK_EQ(mixed.unique, std::uint64_t{4});
  CHECK(!mixed.mean.has_value());
  CHECK_EQ(mixed.top_values.size(), std::size_t{3});
  if (mixed.top_values.size() == 3) {
    CHECK_EQ(mixed.top_values[0].value, std::string("1"));
    CHECK_EQ(mixed.top_values[1].value, std::string("3"));
    CHECK_EQ(mixed.top_values[2].value, std::string("4"));
  }
}

void test_no_header_and_semicolon_delimiter() {
  csvscope::ProfileOptions options;
  options.delimiter = ';';
  options.has_header = false;
  options.max_values = 1;

  const csvscope::Profile profile = profile_text("1;2.5\n3;4.5\n", options);
  CHECK_EQ(profile.rows, std::uint64_t{2});
  CHECK_EQ(profile.columns.size(), std::size_t{2});
  if (profile.columns.size() != 2) {
    return;
  }

  CHECK_EQ(profile.columns[0].name, std::string("column_1"));
  CHECK(profile.columns[0].type == csvscope::ColumnType::Integer);
  CHECK(profile.columns[0].mean.has_value());
  CHECK_NEAR(profile.columns[0].mean.value_or(0.0), 2.0, 1e-9);
  CHECK_EQ(profile.columns[0].top_values.size(), std::size_t{1});

  CHECK_EQ(profile.columns[1].name, std::string("column_2"));
  CHECK(profile.columns[1].type == csvscope::ColumnType::Floating);
  CHECK(profile.columns[1].mean.has_value());
  CHECK_NEAR(profile.columns[1].mean.value_or(0.0), 3.5, 1e-9);
}

void test_header_normalization() {
  const csvscope::Profile profile =
      profile_text(", region ,region,region_2\n1,North,North,West\n");
  CHECK_EQ(profile.columns.size(), std::size_t{4});
  if (profile.columns.size() != 4) {
    return;
  }
  CHECK_EQ(profile.columns[0].name, std::string("column_1"));
  CHECK_EQ(profile.columns[1].name, std::string("region"));
  CHECK_EQ(profile.columns[2].name, std::string("region_2"));
  CHECK_EQ(profile.columns[3].name, std::string("region_2_2"));
}

void test_numeric_edge_cases() {
  const std::string input =
      "big,plus,spaced,leading,intish,booleany\n"
      "9223372036854775808,+42, 7 ,007,1.0,TRUE\n"
      "18446744073709551616,  -3 ,8,008,2.5,FALSE\n";
  const csvscope::Profile profile = profile_text(input);
  CHECK_EQ(profile.columns.size(), std::size_t{6});
  if (profile.columns.size() != 6) {
    return;
  }

  CHECK(profile.columns[0].type == csvscope::ColumnType::Floating);
  CHECK(profile.columns[1].type == csvscope::ColumnType::Integer);
  CHECK(profile.columns[1].mean.has_value());
  CHECK_NEAR(profile.columns[1].mean.value_or(0.0), 19.5, 1e-9);
  CHECK(profile.columns[1].int_min.has_value() && *profile.columns[1].int_min == -3);
  CHECK(profile.columns[1].int_max.has_value() && *profile.columns[1].int_max == 42);
  CHECK(profile.columns[2].type == csvscope::ColumnType::Integer);
  CHECK_NEAR(profile.columns[2].mean.value_or(0.0), 7.5, 1e-9);
  CHECK(profile.columns[3].type == csvscope::ColumnType::Integer);
  CHECK(profile.columns[3].int_min.has_value() && *profile.columns[3].int_min == 7);
  CHECK(profile.columns[4].type == csvscope::ColumnType::Floating);
  CHECK_NEAR(profile.columns[4].mean.value_or(0.0), 1.75, 1e-9);
  CHECK(profile.columns[5].type == csvscope::ColumnType::Boolean);
}

void test_scientific_and_non_finite_values() {
  const csvscope::Profile profile = profile_text(
      "sci,bad\n"
      "1e3,nan\n"
      "-2.5e-1,1\n"
      "3.5E+2,inf\n");
  CHECK_EQ(profile.columns.size(), std::size_t{2});
  if (profile.columns.size() != 2) {
    return;
  }

  CHECK(profile.columns[0].type == csvscope::ColumnType::Floating);
  CHECK_NEAR(profile.columns[0].mean.value_or(0.0), 449.9166666666667, 1e-9);
  CHECK(profile.columns[0].min.has_value() && profile.columns[0].max.has_value());
  CHECK_NEAR(profile.columns[0].min.value_or(0.0), -0.25, 1e-12);
  CHECK_NEAR(profile.columns[0].max.value_or(0.0), 1000.0, 1e-12);

  CHECK(profile.columns[1].type == csvscope::ColumnType::Text);
  CHECK_EQ(profile.columns[1].unique, std::uint64_t{3});
  CHECK(!profile.columns[1].mean.has_value());
}

void test_ragged_rows() {
  EXPECT_CSV_ERROR(
      [] { profile_text("a,b\n1,2,3\n"); }, std::size_t{2}, "expected 2 fields, got 3");
}

void test_empty_inputs_and_header_only() {
  EXPECT_CSV_ERROR([] { profile_text(""); }, std::size_t{1}, "CSV input is empty");
  EXPECT_CSV_ERROR([] { profile_text("\n\n\r\n"); }, std::size_t{1}, "CSV input is empty");

  const csvscope::Profile profile = profile_text("a,b\n");
  CHECK_EQ(profile.rows, std::uint64_t{0});
  CHECK_EQ(profile.columns.size(), std::size_t{2});
  if (profile.columns.size() != 2) {
    return;
  }
  CHECK(profile.columns[0].type == csvscope::ColumnType::Empty);
  CHECK_EQ(profile.columns[0].non_missing, std::uint64_t{0});
  CHECK_EQ(profile.columns[0].missing, std::uint64_t{0});
  CHECK_EQ(profile.columns[0].unique, std::uint64_t{0});

  const std::string table = csvscope::render_table(profile);
  CHECK_CONTAINS(table, "Rows   : 0");
  CHECK_CONTAINS(table, "Columns: 2");
  const std::string json = csvscope::render_json(profile);
  CHECK_CONTAINS(json, R"("rows": 0)");
  CHECK_CONTAINS(json, R"("missing_percent": 0)");
  CHECK_CONTAINS(csvscope::render_markdown(profile), "**Rows:** 0");
}

void test_top_values_zero_limit() {
  csvscope::ProfileOptions options;
  options.max_values = 0;
  const csvscope::Profile profile = profile_text("kind\nA\nB\nA\n", options);
  CHECK_EQ(profile.columns.size(), std::size_t{1});
  if (profile.columns.empty()) {
    return;
  }
  CHECK_EQ(profile.columns[0].unique, std::uint64_t{2});
  CHECK(profile.columns[0].top_values.empty());
  CHECK_CONTAINS(csvscope::render_json(profile), R"("top_values": [])");
  const std::string table = csvscope::render_table(profile);
  const std::size_t last = table.find_last_not_of(" \r\n\t");
  CHECK(last != std::string::npos && table[last] == '-');
}

void test_json_rendering() {
  const std::string input =
      "name,score,flag\n"
      "\"A\"\"B\",1.5,true\n"
      "\"A\\B\",2.5,false\n";
  csvscope::Profile profile = profile_text(input);
  profile.source = "demo \"one\".csv";
  const std::string json = csvscope::render_json(profile);

  CHECK_CONTAINS(json, R"("source": "demo \"one\".csv",)");
  CHECK_CONTAINS(json, R"("name": "name",)");
  CHECK_CONTAINS(json, R"("type": "float")");
  CHECK_CONTAINS(json, R"("name": "flag",)");
  CHECK_CONTAINS(json, R"("type": "boolean")");
  CHECK_CONTAINS(json, R"("value": "A\"B", "count": 1)");
  CHECK_CONTAINS(json, R"("value": "A\\B", "count": 1)");
  CHECK_CONTAINS(json, R"("mean": 2,)");
  CHECK_CONTAINS(json, R"("median": 2,)");
  CHECK_CONTAINS(json, R"("stddev": 0.5)");
  CHECK_CONTAINS(json, R"("missing_percent": 0,)");
}

void test_table_and_markdown_escaping() {
  const std::string input =
      "\"a|b\",城市\n"
      "\"x|y\",上海\n"
      "line,北京\n";
  csvscope::Profile profile = profile_text(input);
  profile.source = "demo|file.csv";

  const std::string markdown = csvscope::render_markdown(profile);
  CHECK_CONTAINS(markdown, "# CSV profile: demo\\|file.csv");
  CHECK_CONTAINS(markdown, "a\\|b");
  CHECK_CONTAINS(markdown, "城市");
  CHECK_CONTAINS(markdown, "上海");
  CHECK_CONTAINS(markdown, "x\\|y");

  const std::string table = csvscope::render_table(profile);
  CHECK_CONTAINS(table, "Source : demo|file.csv");
  CHECK_CONTAINS(table, "Rows   : 2");
  CHECK_CONTAINS(table, "Columns: 2");
  CHECK_CONTAINS(table, "a|b");
  CHECK_CONTAINS(table, "城市");
  CHECK_CONTAINS(table, "Non-empty");
}

}  // namespace

int main() {
  run_test("parse quoted fields, escaped quotes, BOM, and CRLF", test_parse_quoted_fields);
  run_test("skip blank lines while keeping empty fields", test_blank_lines_and_empty_fields);
  run_test("handle bare CR and CRLF record separators", test_bare_cr_and_crlf);
  run_test("report malformed CSV quoting with line numbers", test_parser_errors);
  run_test("infer types and calculate statistics", test_profiler_inference_and_stats);
  run_test("support --no-header and custom delimiters", test_no_header_and_semicolon_delimiter);
  run_test("normalize empty and duplicate header names", test_header_normalization);
  run_test("handle integer overflow, leading signs, and whitespace", test_numeric_edge_cases);
  run_test("handle scientific notation and reject non-finite numbers", test_scientific_and_non_finite_values);
  run_test("reject rows with the wrong number of fields", test_ragged_rows);
  run_test("handle empty input and header-only input", test_empty_inputs_and_header_only);
  run_test("respect a zero top-values limit", test_top_values_zero_limit);
  run_test("render valid escaped JSON fields", test_json_rendering);
  run_test("escape Markdown tables and align UTF-8 names", test_table_and_markdown_escaping);

  if (g_failures == 0) {
    std::cout << "\nAll tests passed (" << g_checks << " checks).\n";
    return 0;
  }
  std::cerr << "\n" << g_failures << " of " << g_checks << " checks failed.\n";
  return 1;
}
