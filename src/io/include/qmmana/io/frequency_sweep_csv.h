#pragma once

#include <qmmana/core/frequency_sweep.h>

#include <span>
#include <string>

namespace qmmana
{

// One row per sweep point, with a decimal point and empty cells for unavailable values.
// A source column distinguishes measured and estimated points in a mixed sweep.
[[nodiscard]] std::string serialize_frequency_sweep_csv(std::span<const FrequencySweepPoint> points);

} // namespace qmmana
