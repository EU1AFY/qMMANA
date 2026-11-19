#pragma once

#include <qmmana/core/frequency_sweep.h>

#include <optional>
#include <span>

namespace qmmana
{

struct SwrBandwidth
{
    double minimum_frequency_mhz;
    double minimum_swr;
    double lower_frequency_mhz;
    double upper_frequency_mhz;
    bool lower_crossing;
    bool upper_crossing;
};

// Find the contiguous interval at or below max_swr around the first lowest
// sample. Interpolate threshold crossings between adjacent samples. A sweep
// endpoint or unavailable SWR clips the interval to the last usable sample
// and clears the corresponding crossing flag. An SWR below 1 or nonfinite
// is unavailable. Returns nullopt when no sample meets the threshold.
// Throws std::invalid_argument for an invalid threshold or frequency grid.
[[nodiscard]] std::optional<SwrBandwidth> find_swr_bandwidth(
    std::span<const FrequencySweepPoint> points, double max_swr);

} // namespace qmmana
