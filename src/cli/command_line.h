#pragma once

#include <iosfwd>
#include <span>
#include <string_view>

namespace qmmana::cli
{

// Arguments exclude the executable name. Numeric input uses the C locale.
// Returns 0 on success/help, 2 on invalid input, 3 on a non-finite calculation.
int run(
    std::span<const std::string_view> arguments,
    std::ostream& output,
    std::ostream& errors);

} // namespace qmmana::cli
