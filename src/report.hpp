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

struct CondaPackage {
    std::string name;
    std::string version;
    bool fromCondaForge = false;
    // File names of the GDAL plugins the package installs.
    std::vector<std::string> plugins;
    // Dependencies conda has no record of, which reinstalling the package alone would not restore.
    std::vector<std::string> missing{};
};

// How the interpreter being checked was set up, which decides what can safely change it.
struct Installation {
    bool virtualEnvironment = false;
    std::optional<std::filesystem::path> condaPrefix;
    std::optional<std::filesystem::path> conda;
    std::vector<CondaPackage> packages;
};

// What building the gdal package with pip needs, checked for --pip.
struct PipBuild {
    bool windows = false;
    bool pip = false;
    bool externallyManaged = false;
    bool pythonHeaders = false;
    bool compiler = false;
    // Empty when gdal-config was not found.
    std::string gdalVersion{};
    bool gdalHeaders = false;
};

struct Report {
    std::vector<Library> libraries;
    std::vector<Database> databases;
    std::vector<Variable> variables;
    std::optional<std::filesystem::path> python;
    std::string pythonError;
    Installation installation;
    std::vector<PythonModule> modules;
    Drivers drivers;
    std::optional<DataFile> file;
    std::optional<PipBuild> pipBuild{};
};

enum class Severity { Error, Warning };

// One step of an automatic fix: either a command to run or a file to move out of the way.
struct Action {
    std::vector<std::string> command;
    std::filesystem::path disable;
};

struct Finding {
    Severity severity;
    std::string problem;
    std::string fix;
    // Empty when the fix has to be made by hand.
    std::vector<Action> actions{};
};

std::vector<Finding> diagnose(const Report& report);

}
