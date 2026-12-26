#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "library.hpp"
#include "projdb.hpp"

namespace gdalwhy {

struct Library {
    Kind kind;
    std::filesystem::path path;
    std::string version;
    std::string error;
    bool onSearchPath = false;
};

struct Database {
    std::filesystem::path path;
    std::optional<ProjDatabase> contents;
};

struct Variable {
    std::string name;
    std::string value;
    bool directoryExists = false;
    bool hasProjDatabase = false;
    std::optional<ProjDatabase> database;
};

struct PythonModule {
    std::string name;
    bool installed = false;
    std::string error;
    std::string packageVersion;
    std::vector<std::filesystem::path> loaded;
    // Only filled in for osgeo, whose array support needs NumPy.
    std::string numpyVersion{};
    std::string arrayError{};
};

struct BrokenPlugin {
    std::filesystem::path path;
    std::string error;
};

struct Drivers {
    bool checked = false;
    std::vector<std::string> names;
    std::vector<BrokenPlugin> brokenPlugins;
    std::string error;
};

// The data file given with --file.
struct DataFile {
    std::filesystem::path path;
    bool exists = false;
    bool opened = false;
    std::string error;
};

struct Report {
    std::vector<Library> libraries;
    std::vector<Database> databases;
    std::vector<Variable> variables;
    std::optional<std::filesystem::path> python;
    std::string pythonError;
    std::vector<PythonModule> modules;
    Drivers drivers;
    std::optional<DataFile> file;
};

enum class Severity { Error, Warning };

struct Finding {
    Severity severity;
    std::string problem;
    std::string fix;
};

std::vector<Finding> diagnose(const Report& report);

}
