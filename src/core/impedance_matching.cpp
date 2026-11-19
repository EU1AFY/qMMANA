// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba
// Derived from MMANA, orig/FreqSet.cpp and orig/BwDisp.cpp (CalcSWR).
// MMANA is distributed under the GNU LGPL, version 3 or later.

#include <qmmana/core/impedance_matching.h>
#include <qmmana/core/swr.h>

#include <cmath>
#include <stdexcept>

namespace qmmana
{
namespace
{

void validate_load(double frequency_mhz, double resistance_ohm, double reactance_ohm)
{
    if (!std::isfinite(frequency_mhz) || frequency_mhz <= 0.0
        || !std::isfinite(resistance_ohm) || resistance_ohm < 0.0
        || !std::isfinite(reactance_ohm)
        || resistance_ohm == missing_value || reactance_ohm == missing_value)
    {
        throw std::invalid_argument("Matching requires a positive frequency and a finite passive load impedance");
    }
}

double finite_reactance(double reactance)
{
    if (!std::isfinite(reactance))
        throw std::overflow_error("Matching reactance exceeds the numeric range");

    return reactance;
}

double scale_reactance(double reactance, double frequency, double design_frequency)
{
    if (reactance == 0.0)
        return 0.0;

    const double scale = reactance < 0.0 ? design_frequency / frequency : frequency / design_frequency;
    return finite_reactance(reactance * scale);
}

double shunt_for_high_resistance(double resistance, double reactance, double reference)
{
    // Solve the original quadratic for the capacitive root, using its
    // rationalized form when subtracting near-equal positive terms.
    const double magnitude = finite_reactance(std::hypot(resistance, reactance));
    const double normalized_x = reactance / magnitude;
    const double sqrt_delta = std::sqrt(resistance - reference) / std::sqrt(reference);
    const double root = std::hypot(normalized_x, sqrt_delta);
    return reactance >= 0.0 ? -magnitude / (root + normalized_x)
                            : -((root - normalized_x) / sqrt_delta / sqrt_delta) * magnitude;
}

std::complex<double> in_parallel(std::complex<double> impedance, double shunt_reactance)
{
    if (shunt_reactance == 0.0)
        return {0.0, 0.0};

    // Divide before multiplying to avoid an unnecessary product of impedances.
    return impedance / (1.0 + impedance / std::complex<double>{0.0, shunt_reactance});
}

} // namespace

LNetworkMatch::LNetworkMatch(double frequency_mhz, double load_resistance_ohm, double load_reactance_ohm,
                             double reference_resistance_ohm)
    : frequency_mhz_(frequency_mhz), design_load_(load_resistance_ohm, load_reactance_ohm),
      reference_resistance_ohm_(reference_resistance_ohm), first_reactance_ohm_(0.0)
{
    validate_load(frequency_mhz, load_resistance_ohm, load_reactance_ohm);
    if (load_resistance_ohm == 0.0 || !std::isfinite(reference_resistance_ohm)
        || reference_resistance_ohm <= 0.0)
    {
        throw std::invalid_argument("Matching requires positive design and reference resistances");
    }

    if (load_resistance_ohm <= reference_resistance_ohm)
    {
        const double residual = -std::sqrt(load_resistance_ohm)
            * std::sqrt(reference_resistance_ohm - load_resistance_ohm);
        first_reactance_ohm_ = finite_reactance(residual - load_reactance_ohm);
    }
    else
    {
        first_reactance_ohm_ = finite_reactance(
            shunt_for_high_resistance(load_resistance_ohm, load_reactance_ohm, reference_resistance_ohm));
    }
}

std::complex<double> LNetworkMatch::impedance_at(double frequency_mhz, double load_resistance_ohm,
                                                 double load_reactance_ohm) const
{
    validate_load(frequency_mhz, load_resistance_ohm, load_reactance_ohm);
    const auto scaled = [this, frequency_mhz](double reactance)
    {
        return scale_reactance(reactance, frequency_mhz, frequency_mhz_);
    };

    const double first = scaled(first_reactance_ohm_);
    std::complex<double> impedance(load_resistance_ohm, load_reactance_ohm);
    if (design_load_.real() <= reference_resistance_ohm_)
    {
        impedance += std::complex<double>{0.0, first};
        const double residual = design_load_.imag() + first;
        // A zero residual requires infinite shunt impedance, an open branch.
        if (residual != 0.0)
        {
            const double resistance = design_load_.real();
            const double shunt = -(resistance * (resistance / residual) + residual);
            impedance = in_parallel(impedance, scaled(shunt));
        }
    }
    else
    {
        const double series = -in_parallel(design_load_, first).imag();
        impedance = in_parallel(impedance, first) + std::complex<double>{0.0, scaled(series)};
    }

    if (!std::isfinite(impedance.real()) || !std::isfinite(impedance.imag()))
        throw std::overflow_error("Matched impedance exceeds the numeric range");

    return impedance;
}

double LNetworkMatch::swr_at(double frequency_mhz, double load_resistance_ohm, double load_reactance_ohm) const
{
    if (load_resistance_ohm == 0.0)
    {
        validate_load(frequency_mhz, load_resistance_ohm, load_reactance_ohm);
        return swr_limit;
    }

    const auto impedance = impedance_at(frequency_mhz, load_resistance_ohm, load_reactance_ohm);
    const double swr = calculate_swr(impedance.real(), impedance.imag(), reference_resistance_ohm_);
    if (!std::isfinite(swr) || swr == missing_value)
        throw std::overflow_error("Matched SWR is unavailable at this numeric range");

    return swr;
}

} // namespace qmmana
