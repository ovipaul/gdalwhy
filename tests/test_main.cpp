#include <fstream>
#include <iostream>
#include <string>

#include "formats.hpp"
#include "library.hpp"
#include "platform.hpp"
#include "projdb.hpp"
#include "report.hpp"

namespace fs = std::filesystem;
using namespace gdalwhy;

namespace {

int failures = 0;

void expect(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "line " << line << ": " << expression << "\n";
        ++failures;
    }
}

#define EXPECT(condition) expect((condition), #condition, __LINE__)

bool mentions(const std::vector<Finding>& findings, const std::string& text) {
    for (const auto& finding : findings) {
        if (finding.problem.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

Library library(Kind kind, const fs::path& path, const std::string& version, bool onSearchPath) {
    return {kind, path, version, "", onSearchPath};
}

void testClassify() {
#if defined(_WIN32)
    EXPECT(classifyLibrary("gdal309.dll") == Kind::Gdal);
    EXPECT(classifyLibrary("gdal-0a1b2c3d4e.dll") == Kind::Gdal);
    EXPECT(classifyLibrary("proj_9.dll") == Kind::Proj);
    EXPECT(!classifyLibrary("gdal_HDF5.dll"));
#elif defined(__APPLE__)
    EXPECT(classifyLibrary("libgdal.38.3.12.3.dylib") == Kind::Gdal);
    EXPECT(classifyLibrary("libproj.25.dylib") == Kind::Proj);
    EXPECT(!classifyLibrary("libgdal.a"));
#else
    EXPECT(classifyLibrary("libgdal.so.34.3.8.4") == Kind::Gdal);
    EXPECT(classifyLibrary("libgdal-0a1b2c3d.so.36") == Kind::Gdal);
    EXPECT(classifyLibrary("libproj.so.25") == Kind::Proj);
    EXPECT(!classifyLibrary("libgdal.so.debug"));
#endif
    EXPECT(!classifyLibrary("libprojectM.so"));
}

void testProjDatabase(const fs::path& fixtures) {
    const auto small = readProjDatabase(fixtures / "small" / "proj.db");
    EXPECT(small && small->layoutMajor == 1 && small->layoutMinor == 3);
    EXPECT(small && small->projVersion == "9.4.0");

    const auto large = readProjDatabase(fixtures / "large" / "proj.db");
    EXPECT(large && large->layoutMinor == 4 && large->projVersion == "9.4.0");

    const fs::path junk = fixtures / "junk.db";
    std::ofstream(junk) << std::string(4096, 'a');
    EXPECT(!readProjDatabase(junk));
    EXPECT(!readProjDatabase(fixtures / "missing.db"));
}

Report projReport(const fs::path& libraryPath, const fs::path& databasePath) {
    Report report;
    report.libraries.push_back(library(Kind::Gdal, "/opt/a/lib/libgdal.so", "3.9.0", true));
    report.libraries.push_back(library(Kind::Proj, libraryPath, "9.4.0", true));
    report.databases.push_back({databasePath, ProjDatabase{1, 3, "9.4.0"}});
    report.variables.push_back({"PROJ_LIB", "/old", true, true, ProjDatabase{1, 0, "8.0.0"}});
    return report;
}

void testOlderDatabase() {
    EXPECT(mentions(diagnose(projReport("/opt/a/lib/libproj.so", "/opt/a/share/proj/proj.db")),
                    "older database"));
    EXPECT(mentions(diagnose(projReport("/usr/lib/x86_64-linux-gnu/libproj.so",
                                        "/usr/share/proj/proj.db")),
                    "older database"));
    EXPECT(mentions(diagnose(projReport("/site/pyproj.libs/libproj.so",
                                        "/site/pyproj/proj_dir/share/proj/proj.db")),
                    "older database"));
    EXPECT(!mentions(diagnose(projReport("/opt/b/lib/libproj.so", "/opt/a/share/proj/proj.db")),
                     "older database"));
}

void testModules() {
    Report report;
    report.libraries.push_back(library(Kind::Gdal, "/opt/a/lib/libgdal.so", "3.9.0", false));
    report.modules.push_back({"osgeo", true, "", "3.8.4", {"/opt/a/lib/libgdal.so"}});
    EXPECT(mentions(diagnose(report), "Python package is 3.8.4"));

    report.modules[0].packageVersion = "3.9.1";
    EXPECT(diagnose(report).empty());

    report.modules[0].error = "DLL load failed";
    EXPECT(mentions(diagnose(report), "cannot import osgeo"));
}

void testArraySupport() {
    Report report;
    report.libraries.push_back(library(Kind::Gdal, "/opt/a/lib/libgdal.so", "3.8.4", false));
    report.modules.push_back({"osgeo", true, "", "3.8.4", {"/opt/a/lib/libgdal.so"}, "2.1.0", ""});
    EXPECT(diagnose(report).empty());

    report.modules[0].arrayError = "cannot import name '_gdal_array'";
    const auto findings = diagnose(report);
    EXPECT(mentions(findings, "NumPy 2.1.0"));
    EXPECT(findings.size() == 1 && findings[0].fix.find("gdal==3.8.4") != std::string::npos);
}

void testDrivers() {
    EXPECT(formatFor("data/a.NC") && formatFor("data/a.NC")->name == "netCDF");
    EXPECT(!formatFor("a.unknown"));

    Report report;
    report.libraries.push_back(library(Kind::Gdal, "/a/libgdal.so", "3.9.0", false));
    report.drivers.checked = true;
    report.drivers.names = {"GTiff", "JP2KAK"};
    report.file = DataFile{"a.nc", true, false, "not recognized"};
    EXPECT(mentions(diagnose(report), "no netCDF driver"));

    report.file = DataFile{"a.jp2", true, true, ""};
    EXPECT(diagnose(report).empty());

    report.file = DataFile{"a.tif", true, false, "truncated"};
    EXPECT(mentions(diagnose(report), "cannot open a.tif: truncated"));

    report.file = DataFile{"a.tif", false, false, ""};
    EXPECT(mentions(diagnose(report), "does not exist"));

    report.file.reset();
    report.drivers.brokenPlugins.push_back({"/p/gdal_netCDF.so", "libnetcdf.so is missing"});
    EXPECT(mentions(diagnose(report), "gdal_netCDF.so cannot be loaded"));
}

void testCollisions() {
    Report report;
    report.libraries.push_back(library(Kind::Gdal, "/env/Library/bin/gdal.dll", "3.12.0", false));
    report.libraries.push_back(library(Kind::Gdal, "/env/site/osgeo/gdal.dll", "3.6.0", false));
    report.modules.push_back({"osgeo", true, "DLL load failed while importing _gdal", "", {}});
    EXPECT(mentions(diagnose(report), "sits inside the osgeo package"));

    report.libraries[1].path = "/other/gdal.dll";
    EXPECT(mentions(diagnose(report), "could be colliding"));

    report.modules[0].error = "No module named numpy";
    EXPECT(!mentions(diagnose(report), "could be colliding"));
}

void testCopies() {
    Report report;
    report.libraries.push_back(library(Kind::Gdal, "/a/libgdal.so", "3.9.0", true));
    report.libraries.push_back(library(Kind::Gdal, "/b/libgdal.so", "3.4.1", false));
    EXPECT(diagnose(report).empty());

    report.libraries[1].onSearchPath = true;
    EXPECT(mentions(diagnose(report), "3.4.1, 3.9.0"));

    EXPECT(mentions(diagnose(Report{}), "No GDAL library"));
}

void testRun(const fs::path& self) {
    const CommandResult result = run({self.string(), "--echo", "two words"});
    EXPECT(result.status == 3);
    EXPECT(result.output.find("two words") != std::string::npos);
}

}

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--echo") {
        std::cout << argv[2] << "\n";
        return 3;
    }
    if (argc != 2) {
        std::cerr << "usage: gdalwhy_tests FIXTURE_DIR\n";
        return 2;
    }
    testClassify();
    testProjDatabase(argv[1]);
    testOlderDatabase();
    testModules();
    testArraySupport();
    testDrivers();
    testCollisions();
    testCopies();
    testRun(selfPath(argv[0]));
    return failures == 0 ? 0 : 1;
}
