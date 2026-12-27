#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include "report.hpp"

namespace gdalwhy {

struct Options {
    std::optional<std::filesystem::path> python;
    std::vector<std::filesystem::path> extraPaths;
    std::optional<std::filesystem::path> file;
    bool pip = false;
};

Report scan(const Options& options, const std::filesystem::path& self);

}
