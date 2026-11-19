#pragma once

#include <qmmana/core/antenna_model.h>

namespace qmmana
{

inline constexpr std::size_t max_field_samples = 65536;

struct FieldGridAxis
{
    double start = 0;
    double step = 0;
    std::size_t count = 1;
};

// Cartesian samples are ordered with X changing fastest, then Y, then Z.
// Throws std::invalid_argument for invalid axes, power or total sample count.
[[nodiscard]] std::vector<NearFieldPoint> make_near_field_grid(
    const std::array<FieldGridAxis, 3>& axes, bool magnetic, double power_w);

// Directions are ordered with zenith changing fastest and azimuth outermost.
[[nodiscard]] std::vector<FarFieldDirection> make_far_field_grid(
    const FieldGridAxis& zenith, const FieldGridAxis& azimuth);

} // namespace qmmana
