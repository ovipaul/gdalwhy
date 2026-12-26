#include "report.hpp"

#include <algorithm>
#include <set>

#include "formats.hpp"

namespace fs = std::filesystem;

namespace gdalwhy {

namespace {

std::string majorMinor(const std::string& version) {
    const auto first = version.find('.');
    if (first == std::string::npos) {
        return version;
    }
    return version.substr(0, version.find('.', first + 1));
}

bool olderLayout(const ProjDatabase& a, const ProjDatabase& b) {
    return a.layoutMajor != b.layoutMajor ? a.layoutMajor < b.layoutMajor
                                          : a.layoutMinor < b.layoutMinor;
}

std::string layout(const ProjDatabase& database) {
    return std::to_string(database.layoutMajor) + "." + std::to_string(database.layoutMinor);
}

// The proj.db installed alongside a library, at <prefix>/share/proj or a wheel's proj_data.
const Database* databaseFor(const Report& report, const fs::path& library) {
    const fs::path directory = library.parent_path();
    std::vector<fs::path> expected = {
        directory.parent_path() / "share" / "proj",
        directory.parent_path() / "proj_data",
        directory.parent_path() / "proj_dir" / "share" / "proj",
        // Debian-style multiarch: /usr/lib/<triplet>/libproj.so uses /usr/share/proj.
        directory.parent_path().parent_path() / "share" / "proj",
    };
    // auditwheel and delvewheel put libraries in <package>.libs, next to the package.
    if (directory.extension() == ".libs") {
        const fs::path package = directory.parent_path() / directory.stem();
        expected.push_back(package / "proj_data");
        expected.push_back(package / "proj_dir" / "share" / "proj");
    }
    for (const auto& candidate : expected) {
        for (const auto& database : report.databases) {
            if (database.path.parent_path() == candidate) {
                return &database;
            }
        }
    }
    return nullptr;
}

const Library* libraryAt(const Report& report, const fs::path& path) {
    for (const auto& library : report.libraries) {
        if (library.path == path) {
            return &library;
        }
    }
    return nullptr;
}

std::vector<const Library*> librariesInUse(const Report& report) {
    std::vector<const Library*> used;
    for (const auto& module : report.modules) {
        for (const auto& path : module.loaded) {
            if (const Library* library = libraryAt(report, path)) {
                used.push_back(library);
            }
        }
    }
    for (const auto& library : report.libraries) {
        if (library.onSearchPath) {
            used.push_back(&library);
        }
    }
    return used;
}

void checkVariables(const Report& report, std::vector<Finding>& findings) {
    for (const auto& variable : report.variables) {
        const std::string unset = "Unset " + variable.name + ", or point it at the matching directory.";
        if (!variable.directoryExists) {
            findings.push_back({Severity::Error,
                                variable.name + " points to " + variable.value + ", which does not exist.",
                                unset});
            continue;
        }
        if (variable.name != "PROJ_DATA" && variable.name != "PROJ_LIB") {
            continue;
        }
        if (!variable.hasProjDatabase) {
            findings.push_back({Severity::Error,
                                variable.name + " points to " + variable.value + ", which has no proj.db.",
                                unset});
            continue;
        }
        if (!variable.database) {
            findings.push_back({Severity::Error,
                                "The proj.db in " + variable.name + " cannot be read.",
                                unset});
            continue;
        }
        for (const Library* library : librariesInUse(report)) {
            const Database* own = databaseFor(report, library->path);
            if (library->kind != Kind::Proj || own == nullptr || !own->contents) {
                continue;
            }
            if (olderLayout(*variable.database, *own->contents)) {
                findings.push_back(
                    {Severity::Error,
                     variable.name + " selects a proj.db with layout " + layout(*variable.database) +
                         ", but " + library->path.string() + " ships with layout " +
                         layout(*own->contents) + ". PROJ will reject the older database.",
                     unset});
                break;
            }
        }
    }
}

void checkCopies(const Report& report, Kind kind, std::vector<Finding>& findings) {
    const std::string name = kind == Kind::Gdal ? "GDAL" : "PROJ";
    std::set<std::string> onPath;
    for (const auto& library : report.libraries) {
        if (library.kind == kind && library.onSearchPath && !library.version.empty()) {
            onPath.insert(library.version);
        }
    }
    if (onPath.size() > 1) {
        std::string versions;
        for (const auto& version : onPath) {
            versions += (versions.empty() ? "" : ", ") + version;
        }
        findings.push_back({Severity::Warning,
                            "Your search paths expose several " + name + " versions: " + versions + ".",
                            "Keep one installation on PATH and the library path."});
    }
}

// Bindings compiled without NumPy, or against a different major version, import as osgeo.gdal
// but fail on osgeo.gdal_array.
void checkArraySupport(const Report& report, const PythonModule& module, const std::string& python,
                       std::vector<Finding>& findings) {
    if (module.arrayError.empty()) {
        return;
    }
    std::string requirement = "gdal";
    for (const auto& path : module.loaded) {
        const Library* library = libraryAt(report, path);
        if (library != nullptr && library->kind == Kind::Gdal && !library->version.empty()) {
            requirement += "==" + library->version;
        }
    }
    findings.push_back(
        {Severity::Error,
         "osgeo.gdal_array cannot be imported with NumPy " + module.numpyVersion + ": " +
             module.arrayError,
         "Rebuild the bindings against this NumPy: " + python +
             " -m pip install setuptools wheel, then " + python +
             " -m pip install --force-reinstall --no-deps --no-cache-dir --no-build-isolation " +
             requirement + ". If GDAL came from conda or a system package, reinstall it with that "
             "tool instead."});
}

// An import that fails in the dynamic loader usually means the wrong copy of a library was found.
bool isLoaderError(const std::string& error) {
    for (const char* text : {"DLL load failed", "undefined symbol", "Symbol not found"}) {
        if (error.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void checkCollisions(const Report& report, std::vector<Finding>& findings) {
    std::vector<const Library*> copies;
    for (const auto& library : report.libraries) {
        if (library.kind == Kind::Gdal) {
            copies.push_back(&library);
        }
    }
    if (copies.size() < 2) {
        return;
    }
    for (const Library* copy : copies) {
        if (copy->path.parent_path().filename() == "osgeo") {
            findings.push_back(
                {Severity::Error,
                 copy->path.string() + " sits inside the osgeo package, so it is loaded in place of "
                                       "the GDAL the package was installed with.",
                 "Move or delete that file, or reinstall the GDAL package."});
            return;
        }
    }
    std::string list;
    for (const Library* copy : copies) {
        list += (list.empty() ? "" : ", ") + copy->path.string();
        if (!copy->version.empty()) {
            list += " (" + copy->version + ")";
        }
    }
    findings.push_back({Severity::Warning, "Several GDAL libraries could be colliding: " + list + ".",
                        "Keep only the copy that matches the Python package."});
}

void checkModules(const Report& report, std::vector<Finding>& findings) {
    for (const auto& module : report.modules) {
        if (!module.installed) {
            continue;
        }
        const std::string python = report.python ? report.python->string() : "python";
        if (!module.error.empty()) {
            findings.push_back({Severity::Error,
                                "Python cannot import " + module.name + ": " + module.error,
                                "Reinstall it into this interpreter: " + python +
                                    " -m pip install --force-reinstall --no-cache-dir " +
                                    (module.name == "osgeo" ? "gdal" : module.name)});
            if (module.name == "osgeo" && isLoaderError(module.error)) {
                checkCollisions(report, findings);
            }
            continue;
        }
        if (module.name == "osgeo") {
            checkArraySupport(report, module, python, findings);
        }
        if (module.name != "osgeo" || module.packageVersion.empty()) {
            continue;
        }
        for (const auto& path : module.loaded) {
            const Library* library = libraryAt(report, path);
            if (library == nullptr || library->kind != Kind::Gdal || library->version.empty()) {
                continue;
            }
            if (majorMinor(library->version) != majorMinor(module.packageVersion)) {
                findings.push_back(
                    {Severity::Error,
                     "The GDAL Python package is " + module.packageVersion + " but it loads GDAL " +
                         library->version + " from " + library->path.string() + ".",
                     python + " -m pip install --force-reinstall --no-cache-dir gdal==" + library->version});
            }
        }
    }
}

void checkDrivers(const Report& report, std::vector<Finding>& findings) {
    for (const auto& plugin : report.drivers.brokenPlugins) {
        findings.push_back({Severity::Error,
                            "GDAL plugin " + plugin.path.string() + " cannot be loaded: " + plugin.error,
                            "Reinstall the package that provides this plugin and its dependencies."});
    }
    if (!report.drivers.error.empty()) {
        findings.push_back({Severity::Error, "GDAL drivers could not be checked: " + report.drivers.error,
                            "Check the GDAL plugins in this installation."});
    }
}

void checkFile(const Report& report, std::vector<Finding>& findings) {
    if (!report.file) {
        return;
    }
    const std::string path = report.file->path.string();
    if (!report.file->exists) {
        findings.push_back({Severity::Error, path + " does not exist.", "Check the path."});
        return;
    }
    if (!report.drivers.checked) {
        findings.push_back({Severity::Error, path + " could not be checked, because osgeo is not usable.",
                            "Pass --python with an interpreter that can import osgeo."});
        return;
    }
    const auto format = formatFor(report.file->path);
    if (format) {
        const auto& names = report.drivers.names;
        const bool available =
            std::any_of(format->drivers.begin(), format->drivers.end(), [&](const std::string& driver) {
                return std::find(names.begin(), names.end(), driver) != names.end();
            });
        if (!available) {
            findings.push_back({Severity::Error,
                                "This GDAL has no " + format->name + " driver, which " + path + " needs.",
                                format->fix});
            return;
        }
    }
    if (!report.file->opened) {
        findings.push_back({Severity::Error, "GDAL cannot open " + path + ": " + report.file->error,
                            "Check that the file is complete and really is the format its name suggests."});
    }
}

}

std::vector<Finding> diagnose(const Report& report) {
    std::vector<Finding> findings;
    checkVariables(report, findings);
    checkModules(report, findings);
    checkDrivers(report, findings);
    checkFile(report, findings);
    checkCopies(report, Kind::Gdal, findings);
    checkCopies(report, Kind::Proj, findings);

    for (const auto& library : report.libraries) {
        if (!library.error.empty()) {
            findings.push_back({library.onSearchPath ? Severity::Error : Severity::Warning,
                                library.path.string() + " cannot be loaded: " + library.error,
                                "Reinstall the package that provides this file, or remove it."});
        }
    }

    const bool hasGdal = std::any_of(report.libraries.begin(), report.libraries.end(),
                                     [](const Library& l) { return l.kind == Kind::Gdal; });
    if (!hasGdal) {
        findings.push_back({Severity::Warning, "No GDAL library was found.",
                            "Install GDAL, or pass its location with --path."});
    }
    std::stable_sort(findings.begin(), findings.end(), [](const Finding& a, const Finding& b) {
        return a.severity < b.severity;
    });
    return findings;
}

}
