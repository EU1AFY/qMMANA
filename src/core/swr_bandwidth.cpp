// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba
// Derived from MMANA, orig/BwDisp.cpp: GetSWRWidth and GetSWRFreq.
// MMANA is distributed under the GNU LGPL, version 3 or later.

#include <qmmana/core/swr_bandwidth.h>

#include <cmath>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace qmmana
{
namespace
{

bool is_usable_swr(double value) noexcept
{
    return std::isfinite(value) && value >= 1.0;
}

template<class Iterator>
std::pair<double, bool> find_edge(Iterator inside, Iterator end, double max_swr)
{
    for (auto next = std::next(inside); next != end; ++next)
    {
        const auto& ratio = next->swr;
        if (!ratio || !is_usable_swr(*ratio))
            break;

        if (*ratio > max_swr)
        {
            const double inside_swr = *inside->swr;
            const double fraction = (max_swr - inside_swr) / (*ratio - inside_swr);
            return {std::lerp(inside->frequency_mhz, next->frequency_mhz, fraction), true};
        }

        inside = next;
    }

    return {inside->frequency_mhz, false};
}

} // namespace

std::optional<SwrBandwidth> find_swr_bandwidth(
    std::span<const FrequencySweepPoint> points, double max_swr)
{
    if (!is_usable_swr(max_swr))
        throw std::invalid_argument("SWR threshold must be finite and at least 1");

    auto minimum = points.end();
    double previous_frequency = 0.0;
    for (auto sample = points.begin(); sample != points.end(); ++sample)
    {
        const double frequency = sample->frequency_mhz;
        if (!std::isfinite(frequency) || frequency <= previous_frequency)
            throw std::invalid_argument("Sweep frequencies must be finite, positive and strictly increasing");
        previous_frequency = frequency;

        const auto& ratio = sample->swr;
        if (ratio && is_usable_swr(*ratio) && (minimum == points.end() || *ratio < *minimum->swr))
            minimum = sample;
    }

    if (minimum == points.end() || *minimum->swr > max_swr)
        return std::nullopt;

    const auto [lower, lower_crossing] =
        find_edge(std::make_reverse_iterator(std::next(minimum)), points.rend(), max_swr);
    const auto [upper, upper_crossing] = find_edge(minimum, points.end(), max_swr);
    return SwrBandwidth{minimum->frequency_mhz, *minimum->swr, lower, upper, lower_crossing, upper_crossing};
}

} // namespace qmmana
