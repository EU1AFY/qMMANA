// Copyright 1999-2013 Makoto Mori.
// Derived from MMANA MiniNec3.cpp, routines S184 and S621. LGPL-3.0-or-later.
#include "far_field.h"

#include "far_field_tasks.h"
#include "numerical_error.h"

#include <cmath>
#include <stdexcept>

namespace qmmana::legacy
{

std::array<double, 2> FarField::complex_root(double real, double imag) noexcept
{
    const double major = std::sqrt((std::abs(real) + std::sqrt(real * real + imag * imag)) / 2);
    const double minor = std::abs(imag) / 2 / major;
    const double imaginary = real < 0 ? major : minor;
    return {real < 0 ? minor : major, imag < 0 ? -imaginary : imaginary};
}

// Keep the legacy arithmetic order for complex division, including the
// unscaled denominator used by the reflection coefficients.
static std::array<double, 2> quotient(double real, double imag, double divisor_real, double divisor_imag) noexcept
{
    const double denominator = divisor_real * divisor_real + divisor_imag * divisor_imag;
    return {(real * divisor_real + imag * divisor_imag) / denominator,
            (imag * divisor_real - real * divisor_imag) / denominator};
}

FarField::Reflection FarField::reflection(double boundary, double cos_zenith, double sin_zenith) const noexcept
{
    const Medium* medium = &media.back();
    for (const auto& candidate : media)
    {
        if (boundary <= candidate.boundary)
        {
            medium = &candidate;
            break;
        }
    }

    double impedance_real = medium->real;
    double impedance_imag = medium->imag;
    // Include the ground screen impedance in parallel.
    if (radial_count != 0 && !(boundary > media.front().boundary))
    {
        const double radius = boundary + radial_count * radial_radius;
        const double screen = wave_number * radius * std::log(radius / (radial_count * radial_radius)) / radial_count;
        const auto [parallel_real, parallel_imag] = quotient(
            -impedance_imag * screen, impedance_real * screen, impedance_real, impedance_imag + screen);
        impedance_real = parallel_real;
        impedance_imag = parallel_imag;
    }

    const auto [root_real, root_imag] = complex_root(
        1 - (impedance_real * impedance_real - impedance_imag * impedance_imag) * sin_zenith * sin_zenith,
        -(2 * impedance_real * impedance_imag) * sin_zenith * sin_zenith);

    const double product_real = root_real * impedance_real - root_imag * impedance_imag;
    const double product_imag = root_real * impedance_imag + root_imag * impedance_real;
    const auto [vertical_real, vertical_imag] = quotient(
        cos_zenith - product_real, -product_imag, cos_zenith + product_real, product_imag);
    const auto [horizontal_real, horizontal_imag] = quotient(
        root_real - cos_zenith * impedance_real, root_imag - cos_zenith * impedance_imag,
        root_real + cos_zenith * impedance_real, root_imag + cos_zenith * impedance_imag);

    // The accumulation uses the difference between the two reflection coefficients.
    return {medium->height, vertical_real, vertical_imag,
            horizontal_real - vertical_real, horizontal_imag - vertical_imag};
}

FarField::Gain FarField::gain(FarFieldDirection direction) const noexcept
{
    const double azimuth = direction.azimuth_deg * radians_per_degree;
    const double azimuth_x = -std::sin(azimuth);
    const double azimuth_y = std::cos(azimuth);
    const double zenith = direction.zenith_deg * radians_per_degree;
    const double cos_zenith = std::cos(zenith);
    const double sin_zenith = std::sin(zenith);
    const double vertical_z = -sin_zenith;
    const double vertical_x = cos_zenith * azimuth_y;
    const double vertical_y = -cos_zenith * azimuth_x;
    const double direction_x = sin_zenith * azimuth_y;
    const double direction_y = -sin_zenith * azimuth_x;
    double x_real = 0, y_real = 0, z_real = 0;
    double x_imag = 0, y_imag = 0, z_imag = 0;

    // Retain the original accumulation order: direct path, image, pulse, end.
    for (int image_sign = 1; image_sign >= (above_ground ? -1 : 1); image_sign -= 2)
    {
        const bool real_reflection = image_sign < 0 && !media.empty();

        for (const auto& pulse : pulses)
        {
            if (image_sign < 0 && pulse.grounded)
                continue;

            double phase;
            Reflection coefficients;
            if (real_reflection)
            {
                // Find the specular point for the real-ground reflection.
                const double distance = cos_zenith == 0 ? 100000 : pulse.z * sin_zenith / cos_zenith;
                double boundary = distance * azimuth_y + pulse.x;
                if (circular_boundary)
                {
                    const double y = pulse.y - distance * azimuth_x;
                    boundary = boundary * boundary + y * y;
                    if (boundary > 0)
                        boundary = std::sqrt(boundary);
                }

                coefficients = reflection(boundary, cos_zenith, sin_zenith);
                phase = wave_number * (pulse.x * direction_x + pulse.y * direction_y -
                                       (pulse.z - 2 * coefficients.height) * cos_zenith);
            }
            else
            {
                phase = wave_number * (pulse.x * direction_x + pulse.y * direction_y +
                                       pulse.z * image_sign * cos_zenith);
            }

            const double phase_cos = std::cos(phase);
            const double phase_sin = std::sin(phase);
            const double rotated_real = phase_cos * pulse.real - phase_sin * pulse.imag;
            const double rotated_imag = phase_cos * pulse.imag + phase_sin * pulse.real;

            for (const auto& end : pulse.ends)
            {
                if (pulse.grounded && end.scale < 0)
                    continue;

                const double current_real = end.scale * rotated_real;
                const double current_imag = end.scale * rotated_imag;
                if (!real_reflection)
                {
                    if (pulse.grounded)
                    {
                        z_real += 2 * current_real * end.dz;
                        z_imag += 2 * current_imag * end.dz;
                    }
                    else
                    {
                        x_real += image_sign * current_real * end.dx;
                        x_imag += image_sign * current_imag * end.dx;
                        y_real += image_sign * current_real * end.dy;
                        y_imag += image_sign * current_imag * end.dy;
                        z_real += current_real * end.dz;
                        z_imag += current_imag * end.dz;
                    }
                    continue;
                }

                const double reflected_real =
                    current_real * coefficients.vertical_real - current_imag * coefficients.vertical_imag;
                const double reflected_imag =
                    current_real * coefficients.vertical_imag + current_imag * coefficients.vertical_real;
                const double projection = end.dx * azimuth_x + end.dy * azimuth_y;
                const double cross_real = projection *
                    (current_real * coefficients.horizontal_real - current_imag * coefficients.horizontal_imag);
                const double cross_imag = projection *
                    (current_real * coefficients.horizontal_imag + current_imag * coefficients.horizontal_real);
                x_real -= end.dx * reflected_real + azimuth_x * cross_real;
                x_imag -= end.dx * reflected_imag + azimuth_x * cross_imag;
                y_real -= end.dy * reflected_real + azimuth_y * cross_real;
                y_imag -= end.dy * reflected_imag + azimuth_y * cross_imag;
                z_real += end.dz * reflected_real;
                z_imag += end.dz * reflected_imag;
            }
        }
    }

    const double vertical_imag = -(x_real * vertical_x + y_real * vertical_y + z_real * vertical_z) * field_scale;
    const double vertical_real = (x_imag * vertical_x + y_imag * vertical_y + z_imag * vertical_z) * field_scale;
    const double horizontal_imag = -(x_real * azimuth_x + y_real * azimuth_y) * field_scale;
    const double horizontal_real = (x_imag * azimuth_x + y_imag * azimuth_y) * field_scale;
    const double vertical = normalization * (vertical_real * vertical_real + vertical_imag * vertical_imag);
    const double horizontal = normalization * (horizontal_real * horizontal_real + horizontal_imag * horizontal_imag);
    const auto dbi = [](double power) { return power > 1E-30 ? 4.343 * std::log(power) : -999.0; };
    return {dbi(vertical), dbi(horizontal), dbi(vertical + horizontal)};
}

void FarField::sample(std::span<const FarFieldDirection> directions, std::span<Gain> gains,
                      std::stop_token stop) const
{
    if (directions.size() != gains.size())
        throw std::invalid_argument("Each far-field direction requires one output slot");

    for_each_far_field_direction(directions.size(), pulses.size(), stop, [&](std::size_t i)
    {
        gains[i] = gain(directions[i]);
    });

    for (const auto& value : gains)
    {
        if (!std::isfinite(value[0]) || !std::isfinite(value[1]) || !std::isfinite(value[2]))
            throw NumericalError("MININEC far field is not finite");
    }
}

} // namespace qmmana::legacy
