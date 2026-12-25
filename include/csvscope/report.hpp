#pragma once

#include "csvscope/profiler.hpp"

#include <string>

namespace csvscope {

// Human-readable aligned text table for terminal output.
std::string render_table(const Profile& profile);

// GitHub-flavored Markdown table, suitable for reports and pull requests.
std::string render_markdown(const Profile& profile);

// Machine-readable JSON document with deterministic field ordering.
std::string render_json(const Profile& profile);

}  // namespace csvscope
