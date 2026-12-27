#pragma once

#include <istream>
#include <ostream>
#include <vector>

#include "report.hpp"

namespace gdalwhy {

// Asks before each fix that can be applied automatically. Returns whether anything was changed.
bool applyFixes(const std::vector<Finding>& findings, std::istream& input, std::ostream& output);

}
