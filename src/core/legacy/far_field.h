// Derived from MMANA MiniNec3.cpp, Copyright 1999-2013 Makoto Mori. LGPL-3.0-or-later.
#pragma once

#include <qmmana/core/antenna_model.h>

#include <array>
#include <span>
#include <stop_token>
#include <vector>

namespace qmmana::legacy
{

// Solved currents and geometry only. The matrix and near-field scratch storage
// can be released before a later request for the 3D pattern.
class FarField
{
public:
    using Gain = std::array<double, 3>;
    void sample(std::span<const FarFieldDirection> directions, std::span<Gain> gains,
                std::stop_token stop) const;

private:
    friend class MininecCalculation;

    static std::array<double, 2> complex_root(double real, double imag) noexcept;

    struct End
    {
        double scale, dx, dy, dz;
    };

    struct Pulse
    {
        double x, y, z, real, imag;
        bool grounded;
        std::array<End, 2> ends;
    };

    struct Medium
    {
        double boundary, height, real, imag;
    };

    struct Reflection
    {
        double height{};
        double vertical_real{}, vertical_imag{};
        double horizontal_real{}, horizontal_imag{};
    };

    [[nodiscard]] Reflection reflection(double boundary, double cos_zenith, double sin_zenith) const noexcept;
    [[nodiscard]] Gain gain(FarFieldDirection direction) const noexcept;

    std::vector<Pulse> pulses;
    std::vector<Medium> media;
    bool above_ground{};
    bool circular_boundary{};
    int radial_count{};
    double radial_radius{};
    double radians_per_degree{};
    double wave_number{};
    double field_scale{};
    double normalization{};
};

} // namespace qmmana::legacy
