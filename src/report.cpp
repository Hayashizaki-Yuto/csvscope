#include "csvscope/report.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

namespace csvscope {
namespace {

bool is_combining(std::uint32_t cp) noexcept {
  return (cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) ||
         (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) ||
         (cp >= 0xFE20 && cp <= 0xFE2F);
}

bool is_wide(std::uint32_t cp) noexcept {
  return (cp >= 0x1100 && cp <= 0x115F) || cp == 0x2329 || cp == 0x232A ||
         (cp >= 0x2E80 && cp <= 0xA4CF && cp != 0x303F) || (cp >= 0xAC00 && cp <= 0xD7A3) ||
         (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE10 && cp <= 0xFE19) ||
         (cp >= 0xFE30 && cp <= 0xFE6F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
         (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F300 && cp <= 0x1FAFF) ||
         (cp >= 0x20000 && cp <= 0x3FFFD);
}

std::size_t decode_utf8(std::string_view text, std::size_t index, std::uint32_t& codepoint) noexcept {
  const auto byte_at = [&](std::size_t offset) {
    return static_cast<unsigned char>(text[index + offset]);
  };
  const auto is_continuation = [&](std::size_t offset) {
    return index + offset < text.size() && (byte_at(offset) & 0xC0U) == 0x80U;
  };

  const unsigned char first = byte_at(0);
  if (first < 0x80U) {
    codepoint = first;
    return 1;
  }
  if (first >= 0xC2U && first <= 0xDFU && is_continuation(1)) {
    codepoint = (static_cast<std::uint32_t>(first & 0x1FU) << 6U) |
                static_cast<std::uint32_t>(byte_at(1) & 0x3FU);
    return 2;
  }
  if (first >= 0xE0U && first <= 0xEFU && is_continuation(1) && is_continuation(2)) {
    const std::uint32_t value = (static_cast<std::uint32_t>(first & 0x0FU) << 12U) |
                                (static_cast<std::uint32_t>(byte_at(1) & 0x3FU) << 6U) |
                                static_cast<std::uint32_t>(byte_at(2) & 0x3FU);
    if (value >= 0x800U && !(value >= 0xD800U && value <= 0xDFFFU)) {
      codepoint = value;
      return 3;
    }
  }
  if (first >= 0xF0U && first <= 0xF4U && is_continuation(1) && is_continuation(2) &&
      is_continuation(3)) {
    const std::uint32_t value = (static_cast<std::uint32_t>(first & 0x07U) << 18U) |
                                (static_cast<std::uint32_t>(byte_at(1) & 0x3FU) << 12U) |
                                (static_cast<std::uint32_t>(byte_at(2) & 0x3FU) << 6U) |
                                static_cast<std::uint32_t>(byte_at(3) & 0x3FU);
    if (value >= 0x10000U && value <= 0x10FFFFU) {
      codepoint = value;
      return 4;
    }
  }

  codepoint = first;
  return 1;
}

std::size_t codepoint_width(std::uint32_t cp) noexcept {
  if (cp < 0x20U || (cp >= 0x7FU && cp < 0xA0U) || is_combining(cp)) {
    return 0;
  }
  return is_wide(cp) ? 2U : 1U;
}

std::size_t display_width(std::string_view text) noexcept {
  std::size_t width = 0;
  for (std::size_t i = 0; i < text.size();) {
    std::uint32_t cp = 0;
    const std::size_t length = decode_utf8(text, i, cp);
    width += codepoint_width(cp);
    i += length;
  }
  return width;
}

// Converts control characters to visible escapes and clips long values without
// splitting a UTF-8 code point.
std::string display_value(std::string_view text, std::size_t max_width = 32) {
  std::string result;
  std::size_t width = 0;
  bool clipped = false;

  for (std::size_t i = 0; i < text.size();) {
    std::uint32_t cp = 0;
    const std::size_t length = decode_utf8(text, i, cp);
    std::string token;
    if (cp == '\n') {
      token = "\\n";
    } else if (cp == '\r') {
      token = "\\r";
    } else if (cp == '\t') {
      token = "\\t";
    } else if (cp < 0x20U || (cp >= 0x7FU && cp < 0xA0U)) {
      token = "?";
    } else {
      token.assign(text.data() + i, length);
    }

    const std::size_t token_width = token == "?" ? 1U : display_width(token);
    if (width + token_width > max_width) {
      clipped = true;
      break;
    }
    result += token;
    width += token_width;
    i += length;
  }

  if (clipped) {
    result += "...";
  }
  return result;
}

std::string format_number(double value, int precision) {
  if (value == 0.0) {
    value = 0.0;  // Avoid printing "-0".
  }
  std::ostringstream output;
  output.imbue(std::locale::classic());
  output << std::setprecision(precision) << value;
  return output.str();
}

std::string format_fixed(double value, int precision) {
  if (value == 0.0) {
    value = 0.0;
  }
  std::ostringstream output;
  output.imbue(std::locale::classic());
  output << std::fixed << std::setprecision(precision) << value;
  return output.str();
}

double missing_percent(const Profile& profile, const ColumnProfile& column) {
  if (profile.rows == 0) {
    return 0.0;
  }
  return static_cast<double>(column.missing) / static_cast<double>(profile.rows) * 100.0;
}

std::string top_summary(const ColumnProfile& column) {
  if (column.top_values.empty()) {
    return "-";
  }
  std::string result = "top ";
  for (std::size_t i = 0; i < column.top_values.size(); ++i) {
    if (i != 0) {
      result += ", ";
    }
    result += display_value(column.top_values[i].value, 24);
    result += " (" + std::to_string(column.top_values[i].count) + ")";
  }
  return result;
}

std::string column_summary(const ColumnProfile& column) {
  if (column.type == ColumnType::Integer && column.int_min && column.int_max && column.mean &&
      column.median && column.stddev) {
    return "min " + std::to_string(*column.int_min) + " | median " +
           format_number(*column.median, 6) + " | mean " + format_number(*column.mean, 6) +
           " | max " + std::to_string(*column.int_max) + " | sd " +
           format_number(*column.stddev, 6);
  }
  if (column.type == ColumnType::Floating && column.min && column.max && column.mean &&
      column.median && column.stddev) {
    return "min " + format_number(*column.min, 6) + " | median " +
           format_number(*column.median, 6) + " | mean " + format_number(*column.mean, 6) +
           " | max " + format_number(*column.max, 6) + " | sd " +
           format_number(*column.stddev, 6);
  }
  if (column.type == ColumnType::Boolean || column.type == ColumnType::Text) {
    return top_summary(column);
  }
  return "-";
}

std::string pad_cell(const std::string& value, std::size_t width, bool right_aligned) {
  const std::size_t value_width = display_width(value);
  if (value_width >= width) {
    return value;
  }
  const std::string padding(width - value_width, ' ');
  return right_aligned ? padding + value : value + padding;
}

std::string json_quote(std::string_view text) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string result;
  result.reserve(text.size() + 2);
  result.push_back('"');
  for (const unsigned char c : text) {
    switch (c) {
      case '"':
        result += "\\\"";
        break;
      case '\\':
        result += "\\\\";
        break;
      case '\b':
        result += "\\b";
        break;
      case '\f':
        result += "\\f";
        break;
      case '\n':
        result += "\\n";
        break;
      case '\r':
        result += "\\r";
        break;
      case '\t':
        result += "\\t";
        break;
      default:
        if (c < 0x20U) {
          result += "\\u00";
          result.push_back(kHex[c >> 4U]);
          result.push_back(kHex[c & 0x0FU]);
        } else {
          result.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  result.push_back('"');
  return result;
}

std::string json_number(double value, int precision = 10) {
  if (!std::isfinite(value)) {
    return "null";
  }
  return format_number(value, precision);
}

std::string json_optional_number(const std::optional<double>& value, int precision = 10) {
  return value ? json_number(*value, precision) : "null";
}

std::string json_optional_integer(const std::optional<long long>& value) {
  return value ? std::to_string(*value) : "null";
}

std::string escape_markdown(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  for (const char c : text) {
    if (c == '\\' || c == '|') {
      result.push_back('\\');
    }
    result.push_back(c);
  }
  return result;
}

}  // namespace

std::string render_table(const Profile& profile) {
  std::vector<std::string> headers = {"#", "Column", "Type", "Non-empty", "Missing", "Unique", "Summary"};
  const std::vector<bool> right_aligned = {true, false, false, true, true, true, false};

  std::vector<std::vector<std::string>> rows;
  rows.reserve(profile.columns.size());
  for (std::size_t i = 0; i < profile.columns.size(); ++i) {
    const ColumnProfile& column = profile.columns[i];
    rows.push_back({
        std::to_string(i + 1),
        display_value(column.name, 48),
        to_string(column.type),
        std::to_string(column.non_missing),
        std::to_string(column.missing) + " (" + format_fixed(missing_percent(profile, column), 1) + "%)",
        std::to_string(column.unique),
        column_summary(column),
    });
  }

  std::vector<std::size_t> widths(headers.size(), 0);
  for (std::size_t j = 0; j < headers.size(); ++j) {
    widths[j] = display_width(headers[j]);
  }
  for (const auto& row : rows) {
    for (std::size_t j = 0; j < row.size(); ++j) {
      widths[j] = std::max(widths[j], display_width(row[j]));
    }
  }

  std::ostringstream output;
  output.imbue(std::locale::classic());
  output << "Source : " << display_value(profile.source.empty() ? "(input)" : profile.source, 120) << "\n";
  output << "Rows   : " << profile.rows << "\n";
  output << "Columns: " << profile.columns.size() << "\n\n";

  const auto append_row = [&](const std::vector<std::string>& row) {
    std::string line;
    for (std::size_t j = 0; j < row.size(); ++j) {
      if (j != 0) {
        line += "  ";
      }
      line += pad_cell(row[j], widths[j], right_aligned[j]);
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    output << line << "\n";
  };

  append_row(headers);
  std::string separator;
  for (std::size_t j = 0; j < widths.size(); ++j) {
    if (j != 0) {
      separator += "  ";
    }
    separator.append(widths[j], '-');
  }
  output << separator << "\n";
  for (const auto& row : rows) {
    append_row(row);
  }

  return output.str();
}

std::string render_markdown(const Profile& profile) {
  std::ostringstream output;
  output.imbue(std::locale::classic());

  const std::string source = profile.source.empty() ? "(input)" : profile.source;
  output << "# CSV profile: " << escape_markdown(display_value(source, 160)) << "\n\n";
  output << "- **Rows:** " << profile.rows << "\n";
  output << "- **Columns:** " << profile.columns.size() << "\n\n";
  output << "| # | Column | Type | Non-empty | Missing | Unique | Summary |\n";
  output << "| ---: | --- | --- | ---: | ---: | ---: | --- |\n";

  for (std::size_t i = 0; i < profile.columns.size(); ++i) {
    const ColumnProfile& column = profile.columns[i];
    const std::string missing =
        std::to_string(column.missing) + " (" + format_fixed(missing_percent(profile, column), 1) + "%)";
    output << "| " << (i + 1) << " | " << escape_markdown(display_value(column.name, 64)) << " | "
           << to_string(column.type) << " | " << column.non_missing << " | "
           << escape_markdown(missing) << " | " << column.unique << " | "
           << escape_markdown(column_summary(column)) << " |\n";
  }

  return output.str();
}

std::string render_json(const Profile& profile) {
  std::ostringstream output;
  output.imbue(std::locale::classic());

  output << "{\n";
  output << "  \"source\": " << json_quote(profile.source) << ",\n";
  output << "  \"rows\": " << profile.rows << ",\n";
  output << "  \"columns\": [";
  if (profile.columns.empty()) {
    output << "]\n}\n";
    return output.str();
  }
  output << "\n";

  for (std::size_t i = 0; i < profile.columns.size(); ++i) {
    const ColumnProfile& column = profile.columns[i];
    const bool numeric = column.type == ColumnType::Integer || column.type == ColumnType::Floating;
    output << "    {\n";
    output << "      \"name\": " << json_quote(column.name) << ",\n";
    output << "      \"type\": " << json_quote(to_string(column.type)) << ",\n";
    output << "      \"non_missing\": " << column.non_missing << ",\n";
    output << "      \"missing\": " << column.missing << ",\n";
    output << "      \"missing_percent\": "
           << json_number(missing_percent(profile, column), 4) << ",\n";
    output << "      \"unique\": " << column.unique;

    if (numeric) {
      output << ",\n";
      if (column.type == ColumnType::Integer) {
        output << "      \"min\": " << json_optional_integer(column.int_min) << ",\n";
        output << "      \"max\": " << json_optional_integer(column.int_max) << ",\n";
      } else {
        output << "      \"min\": " << json_optional_number(column.min) << ",\n";
        output << "      \"max\": " << json_optional_number(column.max) << ",\n";
      }
      output << "      \"mean\": " << json_optional_number(column.mean) << ",\n";
      output << "      \"median\": " << json_optional_number(column.median) << ",\n";
      output << "      \"stddev\": " << json_optional_number(column.stddev);
    }

    output << ",\n      \"top_values\": [";
    if (!column.top_values.empty()) {
      output << "\n";
      for (std::size_t value_index = 0; value_index < column.top_values.size(); ++value_index) {
        const ValueCount& value = column.top_values[value_index];
        output << "        {\"value\": " << json_quote(value.value) << ", \"count\": " << value.count
               << "}";
        if (value_index + 1 < column.top_values.size()) {
          output << ",";
        }
        output << "\n";
      }
      output << "      ";
    }
    output << "]\n";
    output << "    }" << (i + 1 < profile.columns.size() ? "," : "") << "\n";
  }

  output << "  ]\n";
  output << "}\n";
  return output.str();
}

}  // namespace csvscope
