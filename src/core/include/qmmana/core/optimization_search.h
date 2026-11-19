#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <stop_token>

namespace qmmana
{

struct OptimizationAxis
{
    double initial;
    double step;
};

struct OptimizationSearchSummary
{
    std::size_t evaluations = 0;
    bool limit_reached = false;
};

// Maximize a finite score. The evaluator returns nullopt for an inadmissible
// candidate. It must accept the initial point and can retain its own best result.
// The budget counts distinct candidates, including inadmissible ones.
[[nodiscard]] OptimizationSearchSummary maximize_coordinates(
    std::span<const OptimizationAxis> axes,
    const std::function<std::optional<double>(std::span<const double>)>& evaluate,
    std::size_t probe_limit, std::stop_token stop_token = {});

// Sweep each coordinate away from the initial point in both directions.
// Scores do not change the origin or step. An inadmissible point ends that
// direction, and the probe budget counts it as an attempted candidate.
[[nodiscard]] OptimizationSearchSummary sweep_coordinates(
    std::span<const OptimizationAxis> axes,
    const std::function<std::optional<double>(std::span<const double>)>& evaluate,
    std::size_t probe_limit, std::stop_token stop_token = {});

} // namespace qmmana
