#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace gdalwhy {

enum class Kind { Gdal, Proj };

std::optional<Kind> classifyLibrary(const std::string& fileName);
const char* kindName(Kind kind);

// Loads the library in this process and prints its version. A broken library can crash
// the caller, so only the hidden --probe mode uses this.
int probeLibrary(Kind kind, const std::filesystem::path& file);

}
