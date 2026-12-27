#include "scan.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <set>
#include <sstream>

#include "platform.hpp"

namespace fs = std::filesystem;

namespace gdalwhy {

namespace {

// Runs in the user's interpreter so that a crashing import cannot take gdalwhy down.
constexpr const char* pythonScript = R"PY(import ctypes, importlib, importlib.util, os, sys, sysconfig

def loaded():
    if sys.platform.startswith("linux"):
        with open("/proc/self/maps") as maps:
            return sorted({line.split(None, 5)[5].strip() for line in maps if "/" in line})
    if sys.platform == "darwin":
        dyld = ctypes.CDLL(None)
        dyld._dyld_get_image_name.restype = ctypes.c_char_p
        return [os.fsdecode(dyld._dyld_get_image_name(i)) for i in range(dyld._dyld_image_count())]
    from ctypes import wintypes
    psapi = ctypes.WinDLL("psapi")
    kernel = ctypes.WinDLL("kernel32")
    kernel.GetCurrentProcess.restype = wintypes.HANDLE
    psapi.EnumProcessModules.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.HMODULE), wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    kernel.GetModuleFileNameW.argtypes = [wintypes.HMODULE, wintypes.LPWSTR, wintypes.DWORD]
    modules = (wintypes.HMODULE * 1024)()
    needed = wintypes.DWORD()
    psapi.EnumProcessModules(kernel.GetCurrentProcess(), modules, ctypes.sizeof(modules), ctypes.byref(needed))
    names = []
    for module in modules[:needed.value // ctypes.sizeof(wintypes.HMODULE)]:
        buffer = ctypes.create_unicode_buffer(32768)
        kernel.GetModuleFileNameW(module, buffer, len(buffer))
        names.append(buffer.value)
    return names

# A failed fallback import can hide the loader error that came first, so report the whole chain.
def describe(error):
    messages = []
    while error is not None:
        messages.insert(0, " ".join(str(error).split()))
        error = error.__cause__ or error.__context__
    return "; then ".join(messages)

name = sys.argv[1]
if name == "array":
    if importlib.util.find_spec("numpy") is None:
        sys.exit()
    try:
        from importlib.metadata import version
        print("numpy=" + version("numpy"), flush=True)
    except Exception:
        print("numpy=unknown", flush=True)
    try:
        importlib.import_module("osgeo.gdal_array")
    except BaseException as error:
        print("error=" + describe(error))
    sys.exit()
if name == "site":
    print("site=" + sysconfig.get_paths()["purelib"])
    print("site=" + sysconfig.get_paths()["platlib"])
    print("prefix=" + sys.prefix)
    sys.exit()
if name == "build":
    if importlib.util.find_spec("pip") is not None:
        print("pip=1")
    marker = os.path.join(sysconfig.get_path("stdlib"), "EXTERNALLY-MANAGED")
    if sys.prefix == sys.base_prefix and os.path.exists(marker):
        print("managed=1")
    if os.path.exists(os.path.join(sysconfig.get_paths()["include"], "Python.h")):
        print("headers=1")
    sys.exit()
if name == "drivers":
    from osgeo import gdal
    gdal.AllRegister()
    for index in range(gdal.GetDriverCount()):
        print("driver=" + gdal.GetDriver(index).ShortName)
    if len(sys.argv) > 2:
        gdal.UseExceptions()
        try:
            gdal.OpenEx(sys.argv[2])
            print("opened=1")
        except Exception as error:
            print("open_error=" + " ".join(str(error).split()))
    sys.stdout.flush()
    configured = os.environ.get("GDAL_DRIVER_PATH")
    directories = []
    if configured and configured != "disable":
        directories = configured.split(os.pathsep)
    elif not configured:
        for library in loaded():
            if os.path.basename(library).lower().startswith(("libgdal", "gdal")):
                parent = os.path.dirname(library)
                directories.append(os.path.join(parent, "gdalplugins"))
                directories.append(os.path.join(os.path.dirname(parent), "lib", "gdalplugins"))
    options = {"winmode": 0} if sys.platform == "win32" else {}
    for directory in sorted({os.path.realpath(d) for d in directories if os.path.isdir(d)}):
        for file in sorted(os.listdir(directory)):
            if file.endswith((".so", ".dll", ".dylib")):
                path = os.path.join(directory, file)
                try:
                    ctypes.CDLL(path, **options)
                except OSError as error:
                    print("broken=" + path + "\t" + " ".join(str(error).split()))
    sys.exit()
if importlib.util.find_spec(name) is None:
    sys.exit()
print("installed=1")
try:
    from importlib.metadata import version
    print("package=" + version("gdal" if name == "osgeo" else name))
except Exception:
    pass
try:
    importlib.import_module("osgeo.gdal" if name == "osgeo" else name)
except BaseException as error:
    print("error=" + describe(error))
for path in loaded():
    print("loaded=" + path)
)PY";

std::vector<std::pair<std::string, std::string>> keyValues(const std::string& output) {
    std::vector<std::pair<std::string, std::string>> pairs;
    std::istringstream lines(output);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto equals = line.find('=');
        if (equals != std::string::npos) {
            pairs.emplace_back(line.substr(0, equals), line.substr(equals + 1));
        }
    }
    return pairs;
}

fs::path resolved(const fs::path& path) {
    std::error_code error;
    fs::path result = fs::weakly_canonical(path, error);
    return error ? path : result;
}

std::vector<fs::path> children(const fs::path& directory) {
    std::vector<fs::path> entries;
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        entries.push_back(it->path());
    }
    std::sort(entries.begin(), entries.end());
    return entries;
}

class Scanner {
public:
    explicit Scanner(Report& report) : report_(report) {}

    void directory(const fs::path& path, bool onSearchPath) {
        for (const auto& entry : children(path)) {
            const auto kind = classifyLibrary(entry.filename().string());
            std::error_code error;
            if (kind && fs::is_regular_file(entry, error)) {
                library(*kind, resolved(entry), onSearchPath);
            }
        }
    }

    void database(const fs::path& directory) {
        const fs::path file = resolved(directory / "proj.db");
        std::error_code error;
        if (fs::is_regular_file(file, error) && databases_.insert(file).second) {
            report_.databases.push_back({file, readProjDatabase(file)});
        }
    }

    // An installation prefix such as /usr/local or a conda environment.
    void prefix(const fs::path& root, bool onSearchPath) {
        directory(root / "lib", onSearchPath);
        directory(root / "lib64", onSearchPath);
        directory(root / "bin", onSearchPath);
        database(root / "share" / "proj");
    }

    void sitePackages(const fs::path& site) {
        for (const char* wheel : {"rasterio", "fiona", "pyogrio", "pyproj", "osgeo"}) {
            const fs::path package = site / wheel;
            directory(site / (std::string(wheel) + ".libs"), false);
            directory(package, false);
            directory(package / ".dylibs", false);
            database(package / "proj_data");
            database(package / "proj_dir" / "share" / "proj");
            database(package / "data" / "proj");
        }
    }

private:
    void library(Kind kind, const fs::path& path, bool onSearchPath) {
        for (auto& existing : report_.libraries) {
            if (existing.path == path) {
                existing.onSearchPath = existing.onSearchPath || onSearchPath;
                return;
            }
        }
        report_.libraries.push_back({kind, path, "", "", onSearchPath});
    }

    Report& report_;
    std::set<fs::path> databases_;
};

void scanSystem(Scanner& scanner, const Options& options) {
    for (const char* name : {"LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH"}) {
        if (const auto value = env(name)) {
            for (const auto& directory : splitPathList(*value)) {
                scanner.directory(directory, true);
            }
        }
    }
    if (const auto value = env("PATH")) {
        for (const auto& directory : splitPathList(*value)) {
            if (directory.filename() == "bin") {
                scanner.prefix(directory.parent_path(), true);
            } else {
                scanner.directory(directory, true);
            }
        }
    }
    if (const auto conda = env("CONDA_PREFIX")) {
        scanner.prefix(*conda, true);
        scanner.prefix(fs::path(*conda) / "Library", true);
    }

#if defined(_WIN32)
    scanner.prefix("C:\\OSGeo4W", false);
    scanner.prefix("C:\\OSGeo4W64", false);
    for (const auto& program : children("C:\\Program Files")) {
        const std::string name = program.filename().string();
        if (name.rfind("QGIS", 0) == 0 || name == "GDAL") {
            scanner.prefix(program, false);
        }
    }
#elif defined(__APPLE__)
    for (const char* root : {"/usr/local", "/opt/homebrew", "/opt/local",
                             "/Library/Frameworks/GDAL.framework/Versions/Current",
                             "/Applications/QGIS.app/Contents/MacOS"}) {
        scanner.prefix(root, false);
    }
    scanner.directory("/Applications/QGIS.app/Contents/Frameworks", false);
#else
    for (const char* directory : {"/usr/lib", "/usr/lib64", "/usr/lib/x86_64-linux-gnu",
                                  "/usr/lib/aarch64-linux-gnu"}) {
        scanner.directory(directory, true);
    }
    scanner.database("/usr/share/proj");
    scanner.prefix("/usr/local", true);
#endif

    for (const auto& path : options.extraPaths) {
        scanner.directory(path, false);
        scanner.prefix(path, false);
    }
}

void checkArraySupport(const std::string& python, const fs::path& script, PythonModule& module) {
    const CommandResult result = run({python, script.string(), "array"});
    for (const auto& [key, value] : keyValues(result.output)) {
        if (key == "numpy") {
            module.numpyVersion = value;
        } else if (key == "error") {
            module.arrayError = value;
        }
    }
    if (result.status != 0 && module.arrayError.empty()) {
        module.arrayError = "the interpreter crashed during import";
    }
}

void checkDrivers(Report& report, const std::string& python, const fs::path& script) {
    std::vector<std::string> command = {python, script.string(), "drivers"};
    if (report.file && report.file->exists) {
        command.push_back(report.file->path.string());
    }
    const CommandResult result = run(command);
    for (const auto& [key, value] : keyValues(result.output)) {
        if (key == "driver") {
            report.drivers.names.push_back(value);
        } else if (key == "opened") {
            report.file->opened = true;
        } else if (key == "open_error") {
            report.file->error = value;
        } else if (key == "broken") {
            const auto tab = value.find('\t');
            report.drivers.brokenPlugins.push_back(
                {value.substr(0, tab), tab == std::string::npos ? "" : value.substr(tab + 1)});
        }
    }
    report.drivers.checked = !report.drivers.names.empty();
    if (result.status != 0) {
        report.drivers.error = "the interpreter failed while checking drivers";
    }
}

std::string jsonString(const std::string& json, const std::string& key) {
    const auto name = json.find("\"" + key + "\":");
    if (name == std::string::npos) {
        return "";
    }
    const auto open = json.find('"', name + key.size() + 3);
    const auto close = json.find('"', open + 1);
    return close == std::string::npos ? "" : json.substr(open + 1, close - open - 1);
}

// The package names in a record's "depends" list, without virtual packages such as __glibc.
std::vector<std::string> dependencies(const std::string& json) {
    std::vector<std::string> names;
    const auto key = json.find("\"depends\":");
    const auto end = json.find(']', key);
    if (key == std::string::npos || end == std::string::npos) {
        return names;
    }
    for (auto open = json.find('"', key + 10); open < end;) {
        const auto close = json.find('"', open + 1);
        if (close == std::string::npos) {
            break;
        }
        const std::string spec = json.substr(open + 1, close - open - 1);
        const std::string name = spec.substr(0, spec.find(' '));
        if (name.rfind("__", 0) != 0) {
            names.push_back(name);
        }
        open = json.find('"', close + 1);
    }
    return names;
}

// GDAL's packages, from the records conda keeps as conda-meta/<name>-<version>-<build>.json.
std::vector<CondaPackage> condaPackages(const fs::path& prefix) {
    std::vector<CondaPackage> packages;
    std::set<std::string> installed;
    for (const auto& file : children(prefix / "conda-meta")) {
        std::string stem = file.stem().string();
        const auto build = stem.rfind('-');
        const auto version = build == std::string::npos ? build : stem.rfind('-', build - 1);
        if (file.extension() != ".json" || version == std::string::npos) {
            continue;
        }
        CondaPackage package;
        package.name = stem.substr(0, version);
        package.version = stem.substr(version + 1, build - version - 1);
        installed.insert(package.name);
        if (package.name != "gdal" && package.name.rfind("libgdal", 0) != 0) {
            continue;
        }
        std::ifstream input(file);
        std::ostringstream content;
        content << input.rdbuf();
        const std::string json = content.str();
        package.fromCondaForge = jsonString(json, "channel").find("conda-forge") != std::string::npos;
        const std::string folder = "gdalplugins/";
        for (auto at = json.find(folder); at != std::string::npos; at = json.find(folder, at + 1)) {
            const auto start = at + folder.size();
            const auto end = json.find('"', start);
            if (end != std::string::npos) {
                package.plugins.push_back(json.substr(start, end - start));
            }
        }
        package.missing = dependencies(json);
        packages.push_back(package);
    }
    for (auto& package : packages) {
        auto& missing = package.missing;
        missing.erase(std::remove_if(missing.begin(), missing.end(),
                                     [&](const std::string& name) { return installed.count(name) != 0; }),
                      missing.end());
    }
    return packages;
}

void readInstallation(Installation& installation, const fs::path& prefix) {
    std::error_code error;
    installation.virtualEnvironment = fs::is_regular_file(prefix / "pyvenv.cfg", error);
    if (!fs::is_directory(prefix / "conda-meta", error)) {
        return;
    }
    installation.condaPrefix = prefix;
    installation.packages = condaPackages(prefix);
    const auto configured = env("CONDA_EXE");
    if (configured && fs::is_regular_file(*configured, error)) {
        installation.conda = *configured;
    } else {
        installation.conda = findOnPath("conda");
    }
}

bool hasCompiler() {
    std::vector<std::string> candidates = {"c++", "g++", "clang++"};
    if (const auto configured = env("CXX")) {
        candidates = {configured->substr(0, configured->find(' '))};
    }
    // macOS ships a c++ that only fails until the command line tools are installed.
    return std::any_of(candidates.begin(), candidates.end(), [](const std::string& compiler) {
        return run({compiler, "--version"}).status == 0;
    });
}

void readGdalConfig(PipBuild& build) {
    const auto configured = env("GDAL_CONFIG");
    const auto config = configured ? std::optional<fs::path>(*configured) : findOnPath("gdal-config");
    if (!config) {
        return;
    }
    const CommandResult version = run({config->string(), "--version"});
    if (version.status != 0) {
        return;
    }
    build.gdalVersion = version.output.substr(0, version.output.find_first_of("\r\n"));
    std::istringstream flags(run({config->string(), "--cflags"}).output);
    std::string flag;
    while (flags >> flag) {
        std::error_code error;
        if (flag.rfind("-I", 0) == 0 && fs::is_regular_file(fs::path(flag.substr(2)) / "gdal.h", error)) {
            build.gdalHeaders = true;
        }
    }
}

PipBuild checkPipBuild(const std::string& python, const fs::path& script) {
    PipBuild build;
#ifdef _WIN32
    build.windows = true;
#endif
    for (const auto& [key, value] : keyValues(run({python, script.string(), "build"}).output)) {
        build.pip |= key == "pip";
        build.externallyManaged |= key == "managed";
        build.pythonHeaders |= key == "headers";
    }
    build.compiler = hasCompiler();
    readGdalConfig(build);
    return build;
}

void scanPython(Report& report, Scanner& scanner) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path script =
        fs::temp_directory_path() / ("gdalwhy-" + std::to_string(stamp) + ".py");
    std::ofstream(script) << pythonScript;

    const std::string python = report.python->string();
    const CommandResult site = run({python, script.string(), "site"});
    if (site.status != 0) {
        report.pythonError = site.output;
    } else {
        for (const auto& [key, value] : keyValues(site.output)) {
            if (key == "site") {
                scanner.sitePackages(value);
            } else if (key == "prefix") {
                scanner.prefix(value, false);
                scanner.prefix(fs::path(value) / "Library", false);
                readInstallation(report.installation, value);
            }
        }
        for (const char* name : {"osgeo", "rasterio", "fiona", "pyogrio", "pyproj"}) {
            PythonModule module;
            module.name = name;
            const CommandResult result = run({python, script.string(), name});
            for (const auto& [key, value] : keyValues(result.output)) {
                if (key == "installed") {
                    module.installed = true;
                } else if (key == "package") {
                    module.packageVersion = value;
                } else if (key == "error") {
                    module.error = value;
                } else if (key == "loaded" && classifyLibrary(fs::path(value).filename().string())) {
                    module.loaded.push_back(resolved(value));
                }
            }
            if (module.installed && result.status != 0 && module.error.empty()) {
                module.error = "the interpreter crashed during import";
            }
            if (module.name == "osgeo" && module.installed && module.error.empty()) {
                checkArraySupport(python, script, module);
                checkDrivers(report, python, script);
            }
            report.modules.push_back(module);
        }
        if (report.pipBuild) {
            report.pipBuild = checkPipBuild(python, script);
        }
    }

    std::error_code error;
    fs::remove(script, error);

    // Python can load libraries from places the directory scan does not visit.
    for (const auto& module : report.modules) {
        for (const auto& path : module.loaded) {
            scanner.directory(path.parent_path(), false);
            scanner.database(path.parent_path().parent_path() / "share" / "proj");
        }
    }
}

void probeVersions(Report& report, const fs::path& self) {
    for (auto& library : report.libraries) {
        const CommandResult result =
            run({self.string(), "--probe", kindName(library.kind), library.path.string()});
        for (const auto& [key, value] : keyValues(result.output)) {
            if (key == "version") {
                library.version = value;
            } else if (key == "error") {
                library.error = value;
            }
        }
        if (library.version.empty() && library.error.empty()) {
            library.error = "loading it crashed the process";
        }
    }
}

void readVariables(Report& report) {
    for (const char* name : {"GDAL_DATA", "GDAL_DRIVER_PATH", "PROJ_DATA", "PROJ_LIB"}) {
        const auto value = env(name);
        if (!value) {
            continue;
        }
        Variable variable;
        variable.name = name;
        variable.value = *value;
        for (const auto& directory : splitPathList(*value)) {
            std::error_code error;
            variable.directoryExists |= fs::is_directory(directory, error);
            if (!variable.hasProjDatabase && fs::is_regular_file(directory / "proj.db", error)) {
                variable.hasProjDatabase = true;
                variable.database = readProjDatabase(directory / "proj.db");
            }
        }
        // GDAL_DRIVER_PATH accepts "disable" to turn plugin loading off.
        if (variable.name == "GDAL_DRIVER_PATH" && *value == "disable") {
            continue;
        }
        report.variables.push_back(variable);
    }
}

}

Report scan(const Options& options, const fs::path& self) {
    Report report;
    Scanner scanner(report);
    scanSystem(scanner, options);

    if (options.file) {
        std::error_code error;
        report.file = DataFile{*options.file, fs::exists(*options.file, error), false, ""};
    }

    if (options.pip) {
        report.pipBuild = PipBuild{};
    }

    report.python = options.python;
    for (const char* name : {"python3", "python"}) {
        if (!report.python) {
            report.python = findOnPath(name);
        }
    }
    if (report.python) {
        scanPython(report, scanner);
    }

    probeVersions(report, self);
    readVariables(report);
    return report;
}

}
