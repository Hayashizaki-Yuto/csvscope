#include "csvscope/csv.hpp"

#include <algorithm>
#include <utility>

namespace csvscope {
namespace {

std::string with_line(std::size_t line, const std::string& message) {
  return "line " + std::to_string(line) + ": " + message;
}

}  // namespace

CsvError::CsvError(std::size_t line, const std::string& message)
    : std::runtime_error(with_line(line, message)), line_(line) {}

std::size_t CsvError::line() const noexcept {
  return line_;
}

CsvReader::CsvReader(std::istream& input, char delimiter)
    : input_(input), delimiter_(delimiter) {
  if (delimiter == '"' || delimiter == '\r' || delimiter == '\n' || delimiter == '\0') {
    throw std::invalid_argument("delimiter must be a visible character or a tab");
  }
}

bool CsvReader::peek_char(char& out) {
  if (cursor_ >= buffer_.size()) {
    buffer_.clear();
    cursor_ = 0;
    char next = '\0';
    if (!input_.get(next)) {
      return false;
    }
    buffer_.push_back(next);
  }
  out = buffer_[cursor_];
  return true;
}

bool CsvReader::read_char(char& out) {
  if (!peek_char(out)) {
    return false;
  }
  ++cursor_;
  if (out == '\n') {
    ++line_;
  }
  return true;
}

void CsvReader::skip_bom() {
  if (bom_checked_) {
    return;
  }
  bom_checked_ = true;

  char bytes[3] = {'\0', '\0', '\0'};
  std::size_t count = 0;
  while (count < 3 && input_.get(bytes[count])) {
    ++count;
  }

  const bool has_bom =
      count == 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
      static_cast<unsigned char>(bytes[1]) == 0xBB &&
      static_cast<unsigned char>(bytes[2]) == 0xBF;

  if (!has_bom) {
    buffer_.assign(bytes, bytes + count);
    cursor_ = 0;
  }
}

void CsvReader::consume_line_break(char first) {
  if (first == '\r') {
    char next = '\0';
    if (peek_char(next) && next == '\n') {
      char consumed = '\0';
      read_char(consumed);
    } else {
      // A bare CR is also a record separator and advances the line counter.
      ++line_;
    }
  }
  // A bare LF has already advanced line_ in read_char().
}

bool CsvReader::next(CsvRow& row) {
  skip_bom();
  row.fields.clear();
  row.line = 0;

  // Empty lines between records are ignored. A line containing delimiters is
  // not empty (for example ",," is a record with three empty fields).
  for (;;) {
    char next = '\0';
    if (!peek_char(next)) {
      return false;
    }
    if (next != '\r' && next != '\n') {
      break;
    }
    char consumed = '\0';
    read_char(consumed);
    consume_line_break(consumed);
  }

  row.line = line_;
  row.fields.emplace_back();
  bool in_quotes = false;
  bool after_quote = false;

  for (;;) {
    char c = '\0';
    if (!read_char(c)) {
      if (in_quotes) {
        throw CsvError(row.line, "unterminated quoted field");
      }
      return true;
    }

    if (in_quotes) {
      if (c == '"') {
        char next = '\0';
        if (peek_char(next) && next == '"') {
          char consumed = '\0';
          read_char(consumed);
          row.fields.back().push_back('"');
        } else {
          in_quotes = false;
          after_quote = true;
        }
      } else if (c == '\r') {
        consume_line_break(c);
        row.fields.back().push_back('\n');
      } else if (c == '\n') {
        row.fields.back().push_back('\n');
      } else {
        row.fields.back().push_back(c);
      }
    } else if (after_quote) {
      if (c == delimiter_) {
        row.fields.emplace_back();
        after_quote = false;
      } else if (c == '\r' || c == '\n') {
        consume_line_break(c);
        return true;
      } else {
        throw CsvError(line_, "unexpected character after closing quote");
      }
    } else {
      if (c == '"') {
        if (row.fields.back().empty()) {
          in_quotes = true;
        } else {
          throw CsvError(line_, "unexpected quote in unquoted field");
        }
      } else if (c == delimiter_) {
        row.fields.emplace_back();
      } else if (c == '\r' || c == '\n') {
        consume_line_break(c);
        return true;
      } else {
        row.fields.back().push_back(c);
      }
    }
  }
}

}  // namespace csvscope
