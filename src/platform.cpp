#include "platform.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace fs = std::filesystem;

namespace gdalwhy {

namespace {

#ifdef _WIN32
constexpr char listSeparator = ';';

std::string quote(const std::string& argument) {
    return "\"" + argument + "\"";
}
#else
constexpr char listSeparator = ':';

std::string quote(const std::string& argument) {
    std::string quoted = "'";
    for (char c : argument) {
        if (c == '\'') {
            quoted += "'\\''";
        } else {
            quoted += c;
        }
    }
    return quoted + "'";
}
#endif

std::string commandLine(const std::vector<std::string>& arguments) {
    std::string command;
    for (const auto& argument : arguments) {
        command += quote(argument) + " ";
    }
    return command;
}

// cmd.exe strips the outermost pair of quotes from the whole command line.
std::string forShell(const std::string& command) {
#ifdef _WIN32
    return "\"" + command + "\"";
#else
    return command;
#endif
}

}

std::optional<std::string> env(const std::string& name) {
    const char* value = std::getenv(name.c_str());
    if (value == nullptr || *value == '\0') {
        return std::nullopt;
    }
    return std::string(value);
}

std::vector<fs::path> splitPathList(const std::string& value) {
    std::vector<fs::path> paths;
    std::size_t start = 0;
    while (start <= value.size()) {
        std::size_t end = value.find(listSeparator, start);
        if (end == std::string::npos) {
            end = value.size();
        }
        if (end > start) {
            paths.emplace_back(value.substr(start, end - start));
        }
        start = end + 1;
    }
    return paths;
}

fs::path selfPath(const char* argv0) {
#if defined(_WIN32)
    std::array<char, 32768> buffer{};
    DWORD length = GetModuleFileNameA(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) {
        return fs::path(std::string(buffer.data(), length));
    }
#elif defined(__APPLE__)
    std::array<char, 4096> buffer{};
    std::uint32_t size = buffer.size();
    if (_NSGetExecutablePath(buffer.data(), &size) == 0) {
        return fs::path(buffer.data());
    }
#else
    std::error_code error;
    fs::path link = fs::read_symlink("/proc/self/exe", error);
    if (!error) {
        return link;
    }
#endif
    return fs::absolute(argv0);
}

std::optional<fs::path> findOnPath(const std::string& program) {
    auto path = env("PATH");
    if (!path) {
        return std::nullopt;
    }
#ifdef _WIN32
    const std::string name = program + ".exe";
#else
    const std::string& name = program;
#endif
    for (const auto& directory : splitPathList(*path)) {
        fs::path candidate = directory / name;
        std::error_code error;
        if (!fs::is_regular_file(candidate, error)) {
            continue;
        }
#ifndef _WIN32
        if (access(candidate.c_str(), X_OK) != 0) {
            continue;
        }
#endif
        return candidate;
    }
    return std::nullopt;
}

CommandResult run(const std::vector<std::string>& arguments) {
    const std::string command = forShell(commandLine(arguments) + "2>&1");

#ifdef _WIN32
    FILE* pipe = _popen(command.c_str(), "r");
#else
    FILE* pipe = popen(command.c_str(), "r");
#endif
    if (pipe == nullptr) {
        return {-1, "could not start the process"};
    }

    CommandResult result{-1, ""};
    std::array<char, 4096> buffer{};
    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result.output += buffer.data();
    }

#ifdef _WIN32
    result.status = _pclose(pipe);
#else
    int status = pclose(pipe);
    result.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
    return result;
}

bool runAttached(const std::vector<std::string>& arguments) {
    return std::system(forShell(commandLine(arguments)).c_str()) == 0;
}

}
