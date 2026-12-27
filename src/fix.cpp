#include "fix.hpp"

#include <set>
#include <string>

#include "platform.hpp"

namespace fs = std::filesystem;

namespace gdalwhy {

namespace {

fs::path disabledName(const fs::path& file) {
    return fs::path(file.string() + ".disabled");
}

std::string describe(const Action& action) {
    if (!action.disable.empty()) {
        return "rename " + action.disable.string() + " to " +
               disabledName(action.disable).filename().string();
    }
    std::string line;
    for (const auto& argument : action.command) {
        const bool spaced = argument.find(' ') != std::string::npos;
        line += (line.empty() ? "" : " ") + (spaced ? "\"" + argument + "\"" : argument);
    }
    return line;
}

bool apply(const Action& action, std::ostream& output) {
    output.flush();
    if (action.disable.empty()) {
        return runAttached(action.command);
    }
    const fs::path target = disabledName(action.disable);
    std::error_code error;
    if (fs::exists(target, error)) {
        output << target.string() << " already exists.\n";
        return false;
    }
    fs::rename(action.disable, target, error);
    return !error;
}

}

bool applyFixes(const std::vector<Finding>& findings, std::istream& input, std::ostream& output) {
    bool changed = false;
    // Two findings can need the same fix, which only has to be offered once.
    std::set<std::string> offered;
    for (const auto& finding : findings) {
        std::string steps;
        for (const auto& action : finding.actions) {
            steps += "  " + describe(action) + "\n";
        }
        if (steps.empty() || !offered.insert(steps).second) {
            continue;
        }
        output << "\nFix for: " << finding.problem << "\n" << steps << "Apply? [y/N] " << std::flush;
        std::string answer;
        if (!std::getline(input, answer) || (answer != "y" && answer != "Y")) {
            output << "Skipped.\n";
            continue;
        }
        for (const auto& action : finding.actions) {
            changed = true;
            if (!apply(action, output)) {
                output << "That step failed: " << describe(action) << "\n";
                break;
            }
        }
    }
    return changed;
}

}
