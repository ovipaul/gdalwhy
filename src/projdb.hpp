#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace gdalwhy {

struct ProjDatabase {
    int layoutMajor = 0;
    int layoutMinor = 0;
    std::string projVersion;
};

// Reads the metadata table straight from the SQLite file, so gdalwhy needs no SQLite library.
std::optional<ProjDatabase> readProjDatabase(const std::filesystem::path& file);

}
