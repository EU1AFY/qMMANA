// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba
// Derived from MMANA, orig/ComLib.cpp: CalcSWR.
//
// MMANA is free software: you can redistribute it and/or modify it under the
// terms of the GNU Lesser General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version. Distributed WITHOUT ANY WARRANTY; without even the
// implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
// See <https://www.gnu.org/licenses/> for the license terms.

#include <qmmana/core/swr.h>

#include <cmath>

namespace qmmana
{

double calculate_swr(
    double load_resistance,
    double load_reactance,
    double reference_resistance,
    double reference_reactance) noexcept
{
    if (load_resistance == missing_value || load_reactance == missing_value)
    {
        return missing_value;
    }

    load_reactance -= reference_reactance;
    double denominator =
        (reference_resistance + load_resistance) *
            (reference_resistance + load_resistance) +
        load_reactance * load_reactance;

    const double real =
        (load_resistance * load_resistance + load_reactance * load_reactance -
         reference_resistance * reference_resistance) /
        denominator;
    const double imaginary =
        (2 * load_reactance * reference_resistance) / denominator;
    denominator = std::sqrt(real * real + imaginary * imaginary);

    if (denominator >= 1.0)
    {
        return swr_limit;
    }

    return (1 + denominator) / (1 - denominator);
}

} // namespace qmmana
