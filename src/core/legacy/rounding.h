#pragma once

#include <cmath>
#include <limits>

namespace qmmana::legacy
{

inline double round_to_normal_float(double value)
{
    const double magnitude = std::abs(value);
    if (magnitude >= std::numeric_limits<float>::min() && magnitude <= std::numeric_limits<float>::max())
        return static_cast<float>(value);

    return value;
}

// Recover the part of an addition that was lost when its result was stored.
inline double addition_error(double a, double b, double sum)
{
    const double recovered_b = sum - a;
    return (a - (sum - recovered_b)) + (b - recovered_b);
}

inline double squared_length(double x, double y, double z)
{
    const double xx = x * x;
    const double yy = y * y;
    const double zz = z * z;
    const double xy = xx + yy;
    const double sum = xy + zz;
    return sum + (addition_error(xx, yy, xy) + addition_error(xy, zz, sum)
                  + std::fma(x, x, -xx) + std::fma(y, y, -yy) + std::fma(z, z, -zz));
}

inline double divide_sum(double a, double b, double divisor)
{
    const double sum = a + b;
    const double quotient = sum / divisor;
    const double error = std::fma(-quotient, divisor, sum) + addition_error(a, b, sum);
    return quotient + error / divisor;
}

// Evaluate origin + extent * step * count / length with a final rounding at the coordinate.
inline double advance_coordinate(double origin, double extent, double step, double count, double length)
{
    const double product = extent * step;
    const double numerator = product * count;
    const double numerator_error = std::fma(product, count, -numerator)
                                 + std::fma(extent, step, -product) * count;
    const double offset = numerator / length;
    const double offset_error = (std::fma(-offset, length, numerator) + numerator_error) / length;
    const double endpoint = origin + offset;
    return endpoint + (addition_error(origin, offset, endpoint) + offset_error);
}

} // namespace qmmana::legacy
