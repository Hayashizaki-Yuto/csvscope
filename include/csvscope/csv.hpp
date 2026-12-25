#pragma once

#include <cstddef>
#include <istream>
#include <stdexcept>
#include <string>
#include <vector>

namespace csvscope {

class CsvError : public std::runtime_error {
 public:
  CsvError(std::size_t line, const std::string& message);

  std::size_t line() const noexcept;

 private:
  std::size_t line_;
};

struct CsvRow {
  std::vector<std::string> fields;
  std::size_t line = 0;
};

// Incremental CSV reader with RFC 4180-style quoting.
//
// - Comma is only the default delimiter; any single non-quote character works.
// - Quoted fields may contain delimiters, doubled quotes, and line breaks.
// - CRLF, LF, and bare CR record separators are accepted.
// - A UTF-8 BOM at the start of the stream is ignored.
// - Completely empty lines between records are skipped.
class CsvReader {
 public:
  explicit CsvReader(std::istream& input, char delimiter = ',');

  // Reads the next record into row. Returns false when the input is exhausted.
  // Throws CsvError for malformed quoting.
  bool next(CsvRow& row);

 private:
  bool peek_char(char& out);
  bool read_char(char& out);
  void skip_bom();
  void consume_line_break(char first);

  std::istream& input_;
  char delimiter_;
  std::vector<char> buffer_;
  std::size_t cursor_ = 0;
  std::size_t line_ = 1;
  bool bom_checked_ = false;
};

}  // namespace csvscope
