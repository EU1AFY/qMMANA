// Criteria derived from MMANA ComLib.cpp (CACal::CalcV).
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include "mao_optimization_targets.h"

#include <algorithm>
#include <cmath>

namespace qmmana::mao_detail
{
namespace
{

[[noreturn]] void invalid(const char* message)
{
    throw SolverError(SolverErrorCode::invalid_parameters, message);
}

double metric(std::optional<float> value)
{
    if (!value || !std::isfinite(*value))
        throw SolverError(SolverErrorCode::numerical_failure, "A weighted optimization metric is unavailable");

    return *value;
}

double weighted(std::optional<float> value, double weight, auto transform)
{
    return weight == 0.0 ? 0.0 : transform(metric(value)) * weight;
}

double matching_error(const CalculationResult& result, const MaoTargets& targets, double reference_ohm)
{
    if (targets.matching == MaoMatching::target_impedance)
    {
        const double resistance = targets.target_resistance_ohm == missing_value ? 1.0
            : metric(result.resistance_ohm) - targets.target_resistance_ohm;
        const double reactance = targets.target_reactance_ohm == missing_value ? 1.0
            : metric(result.reactance_ohm) - targets.target_reactance_ohm;
        return std::hypot(2.0 * resistance, reactance);
    }

    const double resistance = metric(result.resistance_ohm);
    const double reactance = metric(result.reactance_ohm);

    if (resistance < 0.0 || !std::isfinite(reference_ohm) || reference_ohm <= 0.0)
        throw SolverError(SolverErrorCode::numerical_failure, "Matching requires passive load and positive reference resistances");

    if (resistance <= reference_ohm)
    {
        const double required = std::sqrt(resistance) * std::sqrt(reference_ohm - resistance);
        return std::abs(required + (targets.matching == MaoMatching::hairpin ? reactance : -reactance));
    }

    // Both legacy modes use the same shunt solution above the reference.
    // The remaining series reactance follows from the unchanged conductance
    // R/(R*R + X*X) and the matched real part. Keep the original 100-ohm penalty.
    return 100.0 + std::sqrt(reference_ohm)
        * std::hypot(std::sqrt(resistance - reference_ohm), reactance / std::sqrt(resistance));
}

} // namespace

bool measures_current(const MaoTargets& targets) noexcept
{
    return targets.current_weight != 0.0 && !targets.current_position.empty();
}

void validate_targets(const MaoTargets& targets, std::size_t wire_count)
{
    const bool active_current = measures_current(targets);

    if (!std::isfinite(targets.current_weight) || targets.current_weight < 0.0)
        invalid("Optimization current weight must be nonnegative and finite");

    if (active_current && !is_valid_position(targets.current_position, wire_count))
        invalid("Optimization current requires a valid wire position or pulse number");

    if (!targets.tradeoff_enabled)
        return;

    const std::array weights{targets.gain_weight, targets.front_to_back_weight, targets.reactance_weight,
        targets.swr_weight, targets.elevation_weight, targets.matching_weight,
        active_current ? targets.current_weight : 0.0};

    if (std::ranges::any_of(weights, [](double weight) { return !std::isfinite(weight) || weight < 0.0; })
        || std::ranges::all_of(weights, [](double weight) { return weight == 0.0; }))
    {
        invalid("Weighted optimization requires at least one active positive finite weight");
    }

    if (!std::isfinite(targets.maximum_gain_dbi) || targets.maximum_gain_dbi <= 0.0
        || !std::isfinite(targets.maximum_front_to_back_db) || targets.maximum_front_to_back_db <= 0.0
        || !std::isfinite(targets.minimum_reactance_ohm) || targets.minimum_reactance_ohm < 0.0
        || !std::isfinite(targets.minimum_swr) || targets.minimum_swr < 1.0
        || !std::isfinite(targets.target_resistance_ohm) || !std::isfinite(targets.target_reactance_ohm))
    {
        invalid("Invalid optimization target thresholds");
    }

    if (targets.matching_weight != 0.0 && targets.matching != MaoMatching::capacitive
        && targets.matching != MaoMatching::hairpin && targets.matching != MaoMatching::target_impedance)
    {
        invalid("Invalid optimization matching mode");
    }
}

MaoBandScore score_band(const CalculationResult& result, const MaoTargets& targets,
    double reference_ohm, double current_amperes)
{
    if (!targets.tradeoff_enabled)
        return {-0.1, 0.0, current_amperes};

    const auto soften = [](double value, double ceiling)
    {
        return value > ceiling ? ceiling + std::log(value / ceiling) : value;
    };
    const double gain = weighted(result.gain_dbi, targets.gain_weight,
        [&](double value) { return soften(value, targets.maximum_gain_dbi); });
    const double fb = weighted(result.front_to_back_db, targets.front_to_back_weight,
        [&](double value) { return soften(value, targets.maximum_front_to_back_db) / 10.0; });
    const double reactance = weighted(result.reactance_ohm, targets.reactance_weight, [&](double value)
    {
        value = std::abs(value);
        const double floor = targets.minimum_reactance_ohm;
        return -(value < floor ? floor - (floor - value) / 20.0 : value) / 50.0;
    });
    const double swr = weighted(result.swr, targets.swr_weight, [&](double value)
    {
        const double floor = targets.minimum_swr;
        return -(value < floor ? floor - (floor - value) / 20.0 : value - 1.0);
    });
    const double elevation = weighted(result.elevation_deg, targets.elevation_weight,
        [](double value) { return -value; });
    const double error = targets.matching_weight == 0.0 ? 0.0 : matching_error(result, targets, reference_ohm);
    const double matching = -error / 50.0 * targets.matching_weight;
    const double current = measures_current(targets)
        ? (targets.minimize_current ? -current_amperes : current_amperes) * targets.current_weight * 100.0 : 0.0;
    return {gain + fb + reactance + swr + elevation + matching + current, error, current_amperes};
}

} // namespace qmmana::mao_detail
