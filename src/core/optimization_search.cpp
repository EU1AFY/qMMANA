// Coordinate search adapted from MMANA Main.cpp (CACal::Exec).
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include <qmmana/core/optimization_search.h>
#include <qmmana/core/solver/solver_error.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <vector>

namespace qmmana
{
namespace
{

void check_cancelled(std::stop_token token)
{
    if (token.stop_requested())
        throw SolverError(SolverErrorCode::cancelled, "Optimization cancelled");
}

std::vector<double> initial_coordinates(
    std::span<const OptimizationAxis> axes,
    const std::function<std::optional<double>(std::span<const double>)>& evaluate,
    std::size_t probe_limit)
{
    if (axes.empty() || !evaluate || probe_limit == 0)
        throw SolverError(SolverErrorCode::invalid_parameters, "Optimization search requires axes and a probe budget");

    std::vector<double> initial;
    initial.reserve(axes.size());

    for (const auto& axis : axes)
    {
        if (!std::isfinite(axis.initial) || !std::isfinite(axis.step) || axis.step <= 0.0)
            throw SolverError(SolverErrorCode::invalid_parameters, "Optimization axes require finite initial values and positive steps");

        initial.push_back(axis.initial);
    }

    return initial;
}

std::optional<double> measure(const std::function<std::optional<double>(std::span<const double>)>& evaluate,
    std::span<const double> candidate, OptimizationSearchSummary& summary, std::stop_token stop_token)
{
    check_cancelled(stop_token);
    const auto score = evaluate(candidate);
    check_cancelled(stop_token);

    if (score)
    {
        ++summary.evaluations;

        if (!std::isfinite(*score))
            throw SolverError(SolverErrorCode::numerical_failure, "Optimization score is not finite");
    }

    return score;
}

double initial_score(const std::function<std::optional<double>(std::span<const double>)>& evaluate,
    std::span<const double> initial, OptimizationSearchSummary& summary, std::stop_token stop_token)
{
    const auto score = measure(evaluate, initial, summary, stop_token);

    if (!score)
        throw SolverError(SolverErrorCode::invalid_parameters, "Initial optimization values violate the variable constraints");

    return *score;
}

} // namespace

OptimizationSearchSummary maximize_coordinates(
    std::span<const OptimizationAxis> axes,
    const std::function<std::optional<double>(std::span<const double>)>& evaluate,
    std::size_t probe_limit, std::stop_token stop_token)
{
    check_cancelled(stop_token);
    auto best = initial_coordinates(axes, evaluate, probe_limit);
    OptimizationSearchSummary summary;
    std::set<std::vector<double>> visited;
    visited.insert(best);
    auto best_score = initial_score(evaluate, best, summary, stop_token);

    bool improved;
    do
    {
        improved = false;

        for (std::size_t axis = 0; axis < axes.size(); ++axis)
        {
            const auto probe = [&](double offset)
            {
                check_cancelled(stop_token);
                auto candidate = best;
                candidate[axis] += offset;

                if (!std::isfinite(candidate[axis]) || visited.contains(candidate))
                    return false;

                if (visited.size() == probe_limit)
                {
                    summary.limit_reached = true;
                    return false;
                }

                visited.insert(candidate);
                const auto score = measure(evaluate, candidate, summary, stop_token);

                if (!score || *score <= best_score)
                    return false;

                best = std::move(candidate);
                best_score = *score;
                improved = true;
                return true;
            };

            for (const double direction : {1.0, -1.0})
            {
                const double step = direction * axes[axis].step;

                if (!probe(step))
                {
                    if (summary.limit_reached)
                        return summary;

                    continue;
                }

                int multiplier = 2;
                while (probe(step * multiplier))
                    multiplier = std::min(16, multiplier * 2);

                if (multiplier == 16 && !summary.limit_reached)
                    static_cast<void>(probe(step * 4));

                if (summary.limit_reached)
                    return summary;

                break;
            }
        }
    } while (improved);

    return summary;
}

OptimizationSearchSummary sweep_coordinates(
    std::span<const OptimizationAxis> axes,
    const std::function<std::optional<double>(std::span<const double>)>& evaluate,
    std::size_t probe_limit, std::stop_token stop_token)
{
    check_cancelled(stop_token);
    const auto initial = initial_coordinates(axes, evaluate, probe_limit);
    OptimizationSearchSummary summary;
    initial_score(evaluate, initial, summary, stop_token);
    std::size_t probes = 1;

    for (std::size_t axis = 0; axis < axes.size(); ++axis)
    {
        for (const double direction : {1.0, -1.0})
        {
            auto candidate = initial;
            const double step = direction * axes[axis].step;

            while (true)
            {
                check_cancelled(stop_token);
                const double next = candidate[axis] + step;

                if (!std::isfinite(next) || next == candidate[axis])
                    break;

                if (probes == probe_limit)
                {
                    summary.limit_reached = true;
                    return summary;
                }

                candidate[axis] = next;
                ++probes;

                if (!measure(evaluate, candidate, summary, stop_token))
                    break;
            }
        }
    }

    return summary;
}

} // namespace qmmana
