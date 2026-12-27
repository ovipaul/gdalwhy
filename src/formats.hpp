#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace gdalwhy {

struct Format {
    std::string name;
    // Any one of these drivers can read the format.
    std::vector<std::string> drivers;
    std::string fix;
    // The conda-forge package that adds the driver, if there is one.
    std::string package{};
};

std::optional<Format> formatFor(const std::filesystem::path& file);

}
