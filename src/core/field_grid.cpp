#include <qmmana/core/field_grid.h>

#include <cmath>
#include <stdexcept>

namespace qmmana
{
namespace
{

double coordinate(const FieldGridAxis& axis, std::size_t index)
{
    return axis.start + static_cast<double>(index) * axis.step;
}

template<std::size_t Dimensions>
std::size_t grid_size(const std::array<FieldGridAxis, Dimensions>& axes)
{
    std::size_t size = 1;

    for (const auto& axis : axes)
    {
        if (axis.count == 0)
            throw std::invalid_argument("Field grid axes require at least one sample.");

        if (axis.count > max_field_samples / size)
            throw std::invalid_argument("Field grids are limited to 65536 samples.");

        if (!std::isfinite(axis.start) || !std::isfinite(axis.step) ||
            !std::isfinite(coordinate(axis, axis.count - 1)))
            throw std::invalid_argument("Field grid coordinates must be finite.");

        size *= axis.count;
    }

    return size;
}

bool within_range(const FieldGridAxis& axis, double maximum)
{
    const auto end = coordinate(axis, axis.count - 1);
    return axis.start >= 0 && axis.start <= maximum && end >= 0 && end <= maximum;
}

} // namespace

std::vector<NearFieldPoint> make_near_field_grid(
    const std::array<FieldGridAxis, 3>& axes, bool magnetic, double power_w)
{
    if (!std::isfinite(power_w) || power_w <= 0)
        throw std::invalid_argument("Near field requires positive finite power.");

    const auto size = grid_size(axes);
    const auto& [x, y, z] = axes;
    std::vector<NearFieldPoint> samples;
    samples.reserve(size);

    for (std::size_t zi = 0; zi < z.count; ++zi)
    {
        for (std::size_t yi = 0; yi < y.count; ++yi)
        {
            for (std::size_t xi = 0; xi < x.count; ++xi)
            {
                samples.push_back({{coordinate(x, xi), coordinate(y, yi), coordinate(z, zi)},
                                   power_w, magnetic});
            }
        }
    }

    return samples;
}

std::vector<FarFieldDirection> make_far_field_grid(
    const FieldGridAxis& zenith, const FieldGridAxis& azimuth)
{
    const auto size = grid_size(std::array{zenith, azimuth});

    if (!within_range(zenith, 180) || !within_range(azimuth, 360))
        throw std::invalid_argument("Far field requires zenith from 0 to 180 and azimuth from 0 to 360 degrees.");

    std::vector<FarFieldDirection> samples;
    samples.reserve(size);

    for (std::size_t ai = 0; ai < azimuth.count; ++ai)
    {
        for (std::size_t zi = 0; zi < zenith.count; ++zi)
            samples.push_back({coordinate(zenith, zi), coordinate(azimuth, ai)});
    }

    return samples;
}

} // namespace qmmana
