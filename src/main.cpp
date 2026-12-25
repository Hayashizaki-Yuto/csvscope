#include "csvscope/csv.hpp"
#include "csvscope/profiler.hpp"
#include "csvscope/report.hpp"
#include "csvscope/version.hpp"

#include <charconv>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

class CliError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct CliOptions {
  csvscope::ProfileOptions profile;
  std::string format = "table";
  std::string input;
  bool help = false;
  bool version = false;
};

void print_help(std::ostream& output) {
  output << "csvscope - a small, dependency-free CSV profiler\n"
         << "\n"
         << "Usage:\n"
         << "  csvscope [options] <file>\n"
         << "  csvscope [options] -            read CSV from standard input\n"
         << "\n"
         << "Options:\n"
         << "  -d, --delimiter <char>   Field delimiter (default: ,; use \\t for tab)\n"
         << "  -f, --format <name>      Output: table, markdown, json (default: table)\n"
         << "  -n, --max-values <n>     Top values kept per column, 0-1000 (default: 3)\n"
         << "      --no-header          Treat the first row as data\n"
         << "  -h, --help               Show this help and exit\n"
         << "      --version            Show version and exit\n"
         << "\n"
         << "Examples:\n"
         << "  csvscope samples/sales.csv\n"
         << "  csvscope --format json --max-values 5 samples/sales.csv\n"
         << "  csvscope --delimiter ';' --no-header data.csv\n"
         << "  cat data.csv | csvscope --format markdown -\n";
}

std::size_t parse_max_values(std::string_view text) {
  if (text.empty()) {
    throw CliError("--max-values requires a number between 0 and 1000");
  }
  unsigned long long value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value > 1000ULL) {
    throw CliError("--max-values must be a whole number between 0 and 1000");
  }
  return static_cast<std::size_t>(value);
}

char parse_delimiter(std::string_view text) {
  if (text == "\\t" || text == "tab") {
    return '\t';
  }
  if (text == "comma") {
    return ',';
  }
  if (text == "semicolon") {
    return ';';
  }
  if (text == "pipe") {
    return '|';
  }
  if (text.size() != 1) {
    throw CliError("delimiter must be a single character, or one of: \\t, comma, semicolon, pipe");
  }
  const char delimiter = text.front();
  if (delimiter == '"' || delimiter == '\r' || delimiter == '\n' || delimiter == '\0') {
    throw CliError("delimiter cannot be a quote or a line break");
  }
  return delimiter;
}

CliOptions parse_args(int argc, char** argv) {
  CliOptions options;
  bool end_of_options = false;

  for (int i = 1; i < argc; ++i) {
    const std::string argument = argv[i];

    if (!end_of_options && argument == "--") {
      end_of_options = true;
      continue;
    }
    if (!end_of_options && (argument == "-h" || argument == "--help")) {
      options.help = true;
      continue;
    }
    if (!end_of_options && argument == "--version") {
      options.version = true;
      continue;
    }
    if (!end_of_options && argument == "--no-header") {
      options.profile.has_header = false;
      continue;
    }

    if (!end_of_options && argument.size() > 1 && argument.front() == '-' && argument != "-") {
      std::string name = argument;
      std::string inline_value;
      bool has_inline_value = false;
      const std::size_t equals = argument.find('=');
      if (equals != std::string::npos && argument.rfind("--", 0) == 0) {
        name = argument.substr(0, equals);
        inline_value = argument.substr(equals + 1);
        has_inline_value = true;
      }

      const auto read_value = [&](const std::string& option_name) {
        if (has_inline_value) {
          return inline_value;
        }
        if (i + 1 >= argc) {
          throw CliError("option " + option_name + " requires a value");
        }
        return std::string(argv[++i]);
      };

      if (name == "-d" || name == "--delimiter") {
        options.profile.delimiter = parse_delimiter(read_value(name));
      } else if (name == "-f" || name == "--format") {
        std::string format = read_value(name);
        if (format == "md") {
          format = "markdown";
        }
        if (format != "table" && format != "markdown" && format != "json") {
          throw CliError("unknown format '" + format + "' (expected table, markdown, or json)");
        }
        options.format = format;
      } else if (name == "-n" || name == "--max-values") {
        options.profile.max_values = parse_max_values(read_value(name));
      } else {
        throw CliError("unknown option '" + name + "'");
      }
      continue;
    }

    if (!options.input.empty()) {
      throw CliError("multiple input files provided");
    }
    options.input = argument;
  }

  if (!options.help && !options.version && options.input.empty()) {
    throw CliError("missing input file");
  }
  return options;
}

int run(const CliOptions& options) {
  if (options.help) {
    print_help(std::cout);
    return 0;
  }
  if (options.version) {
    std::cout << "csvscope " << csvscope::kVersion << "\n";
    return 0;
  }

  csvscope::Profile profile;
  if (options.input == "-") {
    profile = csvscope::profile_stream(std::cin, options.profile);
    profile.source = "(stdin)";
  } else {
    std::ifstream input(options.input, std::ios::binary);
    if (!input) {
      throw CliError("cannot open input file '" + options.input + "'");
    }
    profile = csvscope::profile_stream(input, options.profile);
    profile.source = options.input;
  }

  if (options.format == "markdown") {
    std::cout << csvscope::render_markdown(profile);
  } else if (options.format == "json") {
    std::cout << csvscope::render_json(profile);
  } else {
    std::cout << csvscope::render_table(profile);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);

  try {
    return run(parse_args(argc, argv));
  } catch (const CliError& error) {
    std::cerr << "csvscope: " << error.what() << "\n";
    std::cerr << "Try 'csvscope --help' for usage.\n";
    return 2;
  } catch (const csvscope::CsvError& error) {
    std::cerr << "csvscope: " << error.what() << "\n";
    return 1;
  } catch (const std::exception& error) {
    std::cerr << "csvscope: " << error.what() << "\n";
    return 1;
  }
}
