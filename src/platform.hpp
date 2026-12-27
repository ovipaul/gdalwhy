#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace gdalwhy {

struct CommandResult {
    int status;
    std::string output;
};

std::optional<std::string> env(const std::string& name);
std::vector<std::filesystem::path> splitPathList(const std::string& value);
std::filesystem::path selfPath(const char* argv0);
std::optional<std::filesystem::path> findOnPath(const std::string& program);
CommandResult run(const std::vector<std::string>& arguments);
// Runs with this program's input and output, and returns whether it succeeded.
bool runAttached(const std::vector<std::string>& arguments);

}
