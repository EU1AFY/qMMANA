// Frequency grid and estimates derived from MMANA FreqSet.cpp: MakeFile
// and BwDisp.cpp: CalcSim.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include <qmmana/core/frequency_sweep.h>
#include <qmmana/core/impedance_matching.h>
#include <qmmana/core/swr.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

namespace qmmana
{
namespace
{

constexpr double khz_per_mhz = 1000.0;
constexpr double max_frequency_mhz = std::numeric_limits<std::int32_t>::max() / khz_per_mhz;

bool valid_frequency(double frequency) noexcept
{
    return std::isfinite(frequency) && frequency > 0.0 && frequency <= max_frequency_mhz;
}

void check_sweep_cancelled(const CalculationCallbacks& callbacks)
{
    if (callbacks.stop_token.stop_requested())
        throw SolverError(SolverErrorCode::cancelled, "Frequency sweep cancelled");
}

std::vector<double> make_frequencies(const FrequencySweepParameters& sweep)
{
    if (!valid_frequency(sweep.start_mhz) || !valid_frequency(sweep.stop_mhz)
        || sweep.stop_mhz <= sweep.start_mhz || !valid_frequency(sweep.step_mhz)
        || sweep.step_mhz < 1.0 / khz_per_mhz)
    {
        throw SolverError(SolverErrorCode::invalid_parameters,
            "Frequency sweep requires positive increasing bounds and a step of at least 1 kHz");
    }

    if (sweep.matching_frequency_mhz && !valid_frequency(*sweep.matching_frequency_mhz))
        throw SolverError(SolverErrorCode::invalid_parameters, "Invalid matching frequency");

    const double start_khz = sweep.start_mhz * khz_per_mhz;
    const double step_khz = sweep.step_mhz * khz_per_mhz;
    if (std::round(start_khz) == 0.0)
        throw SolverError(SolverErrorCode::invalid_parameters, "Sweep start rounds to zero frequency");

    std::vector<double> frequencies;
    for (std::size_t index = 0; index <= max_frequency_sweep_points; ++index)
    {
        // Derive each sample directly from the range to avoid cumulative drift.
        const double point_khz = std::fma(static_cast<double>(index), step_khz, start_khz);
        const double frequency = std::round(point_khz) / khz_per_mhz;
        if (frequency > sweep.stop_mhz)
            break;
        if (index == max_frequency_sweep_points)
            throw SolverError(SolverErrorCode::invalid_parameters, "Frequency sweep exceeds 4096 points");

        frequencies.push_back(frequency);
    }

    if (frequencies.empty())
        throw SolverError(SolverErrorCode::invalid_parameters, "No frequency from the grid falls within the sweep");

    return frequencies;
}

FrequencySweepPoint measure(const AntennaModel& model, double frequency, CalculationParameters& parameters,
                            const CalculationCallbacks& callbacks)
{
    parameters.frequency_mhz = frequency;
    const auto result = calculate_antenna(model, parameters, callbacks);
    return {result.frequency_mhz, result.resistance_ohm, result.reactance_ohm, std::nullopt,
            result.gain_dbi, result.front_to_back_db};
}

LNetworkMatch make_match(const FrequencySweepPoint& point, double reference_resistance)
{
    if (!point.resistance_ohm || !point.reactance_ohm)
        throw SolverError(SolverErrorCode::numerical_failure, "Matching frequency has no calculated impedance");

    try
    {
        return LNetworkMatch(point.frequency_mhz, *point.resistance_ohm, *point.reactance_ohm, reference_resistance);
    }
    catch (const std::invalid_argument& error)
    {
        throw SolverError(SolverErrorCode::numerical_failure, error.what());
    }
    catch (const std::overflow_error& error)
    {
        throw SolverError(SolverErrorCode::numerical_failure, error.what());
    }
}

std::optional<double> sweep_swr(const FrequencySweepPoint& point, const Environment& environment,
                                const std::optional<LNetworkMatch>& match)
{
    if (!point.resistance_ohm || !point.reactance_ohm)
        return std::nullopt;

    if (!match)
    {
        // The original export calculates SWR from the impedance stored for this row.
        const double swr = calculate_swr(*point.resistance_ohm, *point.reactance_ohm,
            environment.reference_resistance_ohm, environment.reference_reactance_ohm);
        if (!std::isfinite(swr) || swr == missing_value)
            throw SolverError(SolverErrorCode::numerical_failure, "Frequency sweep SWR is unavailable");

        return swr;
    }

    try
    {
        return match->swr_at(point.frequency_mhz, *point.resistance_ohm, *point.reactance_ohm);
    }
    catch (const std::invalid_argument& error)
    {
        throw SolverError(SolverErrorCode::numerical_failure, error.what());
    }
    catch (const std::overflow_error& error)
    {
        throw SolverError(SolverErrorCode::numerical_failure, error.what());
    }
}

bool has_finite_value(const std::optional<float>& value) noexcept
{
    return value && std::isfinite(*value);
}

float checked_estimate(double value)
{
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
        throw SolverError(SolverErrorCode::numerical_failure, "Frequency estimate exceeds the result range");

    return static_cast<float>(value);
}

std::optional<float> estimate_scalar(const std::optional<float>& first, const std::optional<float>& second,
                                     double fraction)
{
    if (!has_finite_value(first) || !has_finite_value(second))
        return std::nullopt;

    return checked_estimate(std::lerp(static_cast<double>(*first), static_cast<double>(*second), fraction));
}

} // namespace

std::vector<FrequencySweepPoint> estimate_frequency_sweep(std::vector<FrequencySweepPoint> points)
{
    if (points.size() > max_frequency_sweep_points)
        throw SolverError(SolverErrorCode::invalid_parameters, "Frequency sweep exceeds 4096 points");

    const FrequencySweepPoint* first = nullptr;
    const FrequencySweepPoint* second = nullptr;
    double previous_frequency = 0.0;
    bool needs_estimates = false;
    for (const auto& point : points)
    {
        if (!valid_frequency(point.frequency_mhz) || point.frequency_mhz <= previous_frequency)
            throw SolverError(SolverErrorCode::invalid_parameters, "Frequency estimates require an increasing grid");
        previous_frequency = point.frequency_mhz;

        if (point.estimated)
        {
            needs_estimates = true;
            continue;
        }

        if (!has_finite_value(point.resistance_ohm) || !has_finite_value(point.reactance_ohm))
            continue;

        const double magnitude = std::abs(*point.reactance_ohm);
        if (!first || magnitude < std::abs(*first->reactance_ohm))
        {
            second = first;
            first = &point;
        }
        else if (!second || magnitude < std::abs(*second->reactance_ohm))
        {
            second = &point;
        }
    }

    if (!needs_estimates)
        return points;
    if (!first || !second)
        throw SolverError(SolverErrorCode::invalid_parameters, "Frequency estimates require two measured impedances");

    const double frequency_a = first->frequency_mhz;
    const double frequency_b = second->frequency_mhz;
    const double span = frequency_b - frequency_a;
    // CalcSim fits X(f) = a*f + b/f. Absorbing the unit conversion and 2*pi
    // into the coefficients also handles purely inductive or capacitive fits.
    const double slope = (frequency_b * *second->reactance_ohm - frequency_a * *first->reactance_ohm)
        / (span * (frequency_a + frequency_b));
    const double inverse = frequency_a * (*first->reactance_ohm - slope * frequency_a);
    if (!std::isfinite(slope) || !std::isfinite(inverse))
        throw SolverError(SolverErrorCode::numerical_failure, "Cannot fit reactance at the measured frequencies");

    for (auto& point : points)
    {
        if (!point.estimated)
            continue;
        const double fraction = (point.frequency_mhz - frequency_a) / span;
        const double resistance = std::lerp(static_cast<double>(*first->resistance_ohm),
            static_cast<double>(*second->resistance_ohm), fraction);
        if (!std::isfinite(resistance))
            throw SolverError(SolverErrorCode::numerical_failure, "Cannot estimate resistance at this frequency");

        point.resistance_ohm = checked_estimate(std::max(resistance, 1.0e-30));
        point.reactance_ohm = checked_estimate(std::fma(slope, point.frequency_mhz, inverse / point.frequency_mhz));
        point.gain_dbi = estimate_scalar(first->gain_dbi, second->gain_dbi, fraction);
        point.front_to_back_db = estimate_scalar(first->front_to_back_db, second->front_to_back_db, fraction);
        point.swr.reset();
    }

    return points;
}

std::vector<FrequencySweepPoint> calculate_frequency_sweep(
    const AntennaModel& model, const FrequencySweepParameters& sweep,
    const CalculationParameters& calculation, const CalculationCallbacks& callbacks)
{
    check_sweep_cancelled(callbacks);
    const auto frequencies = make_frequencies(sweep);

    CalculationParameters parameters;
    parameters.pattern_step_deg = calculation.pattern_step_deg;
    parameters.fix_free_space_elevation = calculation.fix_free_space_elevation;
    parameters.horizontal_elevation_deg = calculation.horizontal_elevation_deg;

    FrequencySweepPoint matching_point;
    std::optional<LNetworkMatch> match;
    if (sweep.matching_frequency_mhz)
    {
        matching_point = measure(model, *sweep.matching_frequency_mhz, parameters, callbacks);
        match.emplace(make_match(matching_point, model.environment.reference_resistance_ohm));
    }

    std::vector<FrequencySweepPoint> points;
    points.reserve(frequencies.size());
    for (double frequency : frequencies)
    {
        check_sweep_cancelled(callbacks);
        const bool is_matching_point = match && frequency == matching_point.frequency_mhz;
        if (sweep.approximate && !is_matching_point && frequency != frequencies.front()
            && frequency != frequencies.back())
        {
            points.push_back({.frequency_mhz = frequency, .estimated = true});
            continue;
        }

        auto point = is_matching_point ? matching_point : measure(model, frequency, parameters, callbacks);
        point.swr = sweep_swr(point, model.environment, match);
        points.push_back(point);
    }

    if (sweep.approximate)
    {
        points = estimate_frequency_sweep(std::move(points));
        for (auto& point : points)
        {
            check_sweep_cancelled(callbacks);
            if (point.estimated)
                point.swr = sweep_swr(point, model.environment, match);
        }
    }

    check_sweep_cancelled(callbacks);
    return points;
}

} // namespace qmmana
