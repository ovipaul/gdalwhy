#include <algorithm>
#include <cstdio>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include "fix.hpp"
#include "library.hpp"
#include "platform.hpp"
#include "report.hpp"
#include "scan.hpp"

namespace {

using namespace gdalwhy;

constexpr const char* usage =
    "Usage: gdalwhy [--python PATH] [--path DIR]... [--file FILE] [--formats] [--pip] [--fix]\n"
    "\n"
    "Finds GDAL and PROJ installations and explains what is wrong with them.\n"
    "\n"
    "  --python PATH  check this interpreter instead of the first one on PATH\n"
    "  --path DIR     also search this directory or installation prefix\n"
    "  --file FILE    explain why GDAL cannot open this file\n"
    "  --formats      list the drivers this GDAL has\n"
    "  --pip          check whether pip can install the gdal package\n"
    "  --fix          offer to apply fixes, asking before each one\n"
    "  --version      print the version\n"
    "  --help         print this help\n"
    "\n"
    "Exit status: 0 if no errors were found, 1 if there are errors, 2 for bad usage.\n";

void printLibraries(const Report& report, Kind kind) {
    std::set<std::filesystem::path> imported;
    for (const auto& module : report.modules) {
        imported.insert(module.loaded.begin(), module.loaded.end());
    }
    std::cout << (kind == Kind::Gdal ? "GDAL libraries\n" : "\nPROJ libraries\n");
    bool any = false;
    for (const auto& library : report.libraries) {
        if (library.kind != kind) {
            continue;
        }
        any = true;
        std::cout << "  " << (library.version.empty() ? "unknown" : library.version) << "  "
                  << library.path.string();
        if (library.onSearchPath) {
            std::cout << "  [search path]";
        }
        if (imported.count(library.path) != 0) {
            std::cout << "  [loaded by Python]";
        }
        std::cout << "\n";
    }
    if (!any) {
        std::cout << "  none found\n";
    }
}

void printFindings(const std::vector<Finding>& findings) {
    if (findings.empty()) {
        std::cout << "No problems found.\n";
        return;
    }
    for (const auto& finding : findings) {
        std::cout << (finding.severity == Severity::Error ? "ERROR: " : "WARNING: ")
                  << finding.problem << "\n  Fix: " << finding.fix << "\n";
    }
}

void print(const Report& report, const std::vector<Finding>& findings, bool listFormats) {
    printLibraries(report, Kind::Gdal);
    printLibraries(report, Kind::Proj);

    std::cout << "\nPROJ databases\n";
    for (const auto& database : report.databases) {
        std::cout << "  ";
        if (database.contents) {
            std::cout << "layout " << database.contents->layoutMajor << "."
                      << database.contents->layoutMinor << ", PROJ " << database.contents->projVersion;
        } else {
            std::cout << "unreadable";
        }
        std::cout << "  " << database.path.string() << "\n";
    }
    if (report.databases.empty()) {
        std::cout << "  none found\n";
    }

    std::cout << "\nEnvironment\n";
    for (const auto& variable : report.variables) {
        std::cout << "  " << variable.name << "=" << variable.value << "\n";
    }
    if (report.variables.empty()) {
        std::cout << "  no GDAL or PROJ variables set\n";
    }

    std::cout << "\nPython\n";
    if (!report.python) {
        std::cout << "  no interpreter found\n";
    } else {
        std::cout << "  " << report.python->string() << "\n";
        if (!report.pythonError.empty()) {
            std::cout << "  could not run: " << report.pythonError << "\n";
        }
        for (const auto& module : report.modules) {
            if (module.installed) {
                std::cout << "  " << module.name << " " << module.packageVersion
                          << (module.error.empty() ? "" : "  import failed") << "\n";
                if (!module.numpyVersion.empty()) {
                    std::cout << "  numpy " << module.numpyVersion
                              << (module.arrayError.empty() ? "" : "  array support failed") << "\n";
                }
            }
        }
    }

    if (report.drivers.checked) {
        std::cout << "\nGDAL drivers: " << report.drivers.names.size() << "\n";
        if (listFormats) {
            for (const auto& name : report.drivers.names) {
                std::cout << "  " << name << "\n";
            }
        }
    } else if (listFormats) {
        std::cout << "\nGDAL drivers: not available without a working osgeo\n";
    }
    if (report.file && report.file->opened) {
        std::cout << "\nGDAL opened " << report.file->path.string() << "\n";
    }

    const bool works = std::any_of(report.modules.begin(), report.modules.end(), [](const auto& m) {
        return m.name == "osgeo" && m.installed && m.error.empty();
    });
    if (report.pipBuild && works) {
        std::cout << "\nThe gdal package is already installed and imports.\n";
    }

    std::cout << "\n";
    printFindings(findings);
}

bool hasErrors(const std::vector<Finding>& findings) {
    return std::any_of(findings.begin(), findings.end(), [](const Finding& finding) {
        return finding.severity == Severity::Error;
    });
}

}

int main(int argc, char** argv) {
    const std::vector<std::string> arguments(argv + 1, argv + argc);

    if (arguments.size() == 3 && arguments[0] == "--probe") {
        const Kind kind = arguments[1] == "gdal" ? Kind::Gdal : Kind::Proj;
        return probeLibrary(kind, arguments[2]);
    }

    Options options;
    bool listFormats = false;
    bool fix = false;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--help") {
            std::cout << usage;
            return 0;
        }
        if (argument == "--version") {
            std::cout << "gdalwhy " << GDALWHY_VERSION << "\n";
            return 0;
        }
        if (argument == "--python" && i + 1 < arguments.size()) {
            options.python = arguments[++i];
        } else if (argument == "--path" && i + 1 < arguments.size()) {
            options.extraPaths.emplace_back(arguments[++i]);
        } else if (argument == "--file" && i + 1 < arguments.size()) {
            options.file = arguments[++i];
        } else if (argument == "--formats") {
            listFormats = true;
        } else if (argument == "--pip") {
            options.pip = true;
        } else if (argument == "--fix") {
            fix = true;
        } else {
            std::cerr << "gdalwhy: bad argument: " << argument << "\n\n" << usage;
            return 2;
        }
    }

    // Leaves unread answers in the pipe for a command that prompts, such as conda.
    std::setvbuf(stdin, nullptr, _IONBF, 0);

    try {
        const Report report = scan(options, selfPath(argv[0]));
        std::vector<Finding> findings = diagnose(report);
        print(report, findings, listFormats);
        const auto fixable = std::count_if(findings.begin(), findings.end(),
                                           [](const Finding& f) { return !f.actions.empty(); });
        if (fix && applyFixes(findings, std::cin, std::cout)) {
            findings = diagnose(scan(options, selfPath(argv[0])));
            std::cout << "\nAfter fixing:\n";
            printFindings(findings);
        } else if (!fix && fixable > 0) {
            std::cout << "\nRun with --fix to apply " << fixable << " of these fixes.\n";
        } else if (fix && fixable == 0 && !findings.empty()) {
            std::cout << "\nNone of these can be fixed automatically.\n";
        }
        return hasErrors(findings) ? 1 : 0;
    } catch (const std::exception& error) {
        std::cerr << "gdalwhy: " << error.what() << "\n";
        return 2;
    }
}
