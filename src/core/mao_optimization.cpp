// Opt1.13 behavior derived from MMANA Main.cpp and ComLib.cpp (CACal).
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include <qmmana/core/optimization.h>

#include "mao_optimization_targets.h"
#include "mao_optimization_variables.h"
#include "solver_detail.h"

#include <qmmana/core/optimization_search.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <set>
#include <tuple>
#include <utility>

namespace qmmana
{
namespace
{

constexpr std::uint16_t variable_bound = 0x8000;
constexpr std::uint16_t bound_index_mask = 0x7fff;

[[noreturn]] void invalid(const char* message)
{
    throw SolverError(SolverErrorCode::invalid_parameters, message);
}

void check_cancelled(const CalculationCallbacks& callbacks)
{
    if (callbacks.stop_token.stop_requested())
        throw SolverError(SolverErrorCode::cancelled, "Optimization cancelled");
}

std::size_t link_index(std::int32_t link, std::size_t count)
{
    const auto index = link < 0 ? -static_cast<std::int64_t>(link) - 2 : link & 0xffff;
    if (index < 0 || static_cast<std::uint64_t>(index) >= count)
        invalid("Optimization variable link refers to a missing variable");

    if (link >= 0)
    {
        const auto operation = link >> 16;
        if (operation != 0 && operation != 1 && operation != 2 && operation != 4 && operation != 8)
            invalid("Invalid optimization variable link operation");
    }

    return static_cast<std::size_t>(index);
}

double linked_value(const MaoVariable& variable, double root)
{
    if (variable.link < 0)
        return -root;

    switch (variable.link >> 16)
    {
    case 1:
        return root + variable.step;
    case 2:
        return -root + variable.step;
    case 4:
        return root * variable.step;
    case 8:
        return root / variable.step;
    }

    return root;
}

double bound(std::uint16_t mode, double fixed, std::span<const double> values)
{
    return (mode & variable_bound) ? values[static_cast<std::size_t>(mode & bound_index_mask)] : fixed;
}

std::vector<Source> band_sources(const MaoBand& band)
{
    std::vector<Source> sources;
    bool empty_slot = false;

    for (const auto& source : band.sources)
    {
        if (source.position.empty())
            empty_slot = true;
        else if (empty_slot)
            invalid("Optimization band sources must occupy consecutive slots");
        else
            sources.push_back(source);
    }

    if (!std::isfinite(band.frequency_mhz) || band.frequency_mhz <= 0.0 || sources.empty())
        invalid("Each optimization band requires a positive frequency and at least one source");

    return sources;
}

LegacyAntenna primary_antenna(const LegacyAntenna& antenna, std::span<const MaoBand> bands)
{
    auto primary = antenna;

    if (!bands.empty())
    {
        const auto& band = bands.front();

        if (primary.model.sources.size() > band.sources.size())
            invalid("Explicit optimization bands support at most four sources per band");

        primary.model.sources = band_sources(band);
        primary.working_frequency_mhz = band.frequency_mhz;
    }
    else if (primary.working_frequency_mhz == 0.0)
    {
        primary.working_frequency_mhz = primary.model.frequency_mhz == 0.0 ? 299.8 : primary.model.frequency_mhz;
    }

    return primary;
}

void put_pattern(std::span<std::int16_t> output, std::span<const float> input, int step_deg)
{
    const auto stride = static_cast<std::size_t>(2 / step_deg);
    for (std::size_t index = 0; index < output.size(); ++index)
    {
        const auto db = static_cast<double>(input[index * stride]);
        output[index] = static_cast<std::int16_t>(std::clamp(db * 256.0, -32767.0, 32767.0));
    }
}

MaoHistoryEntry make_history(std::span<const double> values, double score, const CalculationResult& result)
{
    MaoHistoryEntry entry;
    std::ranges::copy(values, entry.variable_values.begin());
    entry.score = score;
    entry.gain_dbi = result.gain_dbi.value_or(missing_float);
    entry.front_to_back_db = result.front_to_back_db.value_or(missing_float);
    entry.resistance_ohm = result.resistance_ohm.value_or(missing_float);
    entry.reactance_ohm = result.reactance_ohm.value_or(missing_float);
    entry.swr = result.swr.value_or(missing_float);
    entry.elevation_deg = result.elevation_deg.value_or(missing_float);
    put_pattern(entry.horizontal_pattern, result.horizontal_pattern[2], result.pattern_step_deg);
    put_pattern(entry.vertical_pattern, result.vertical_pattern[2], result.pattern_step_deg);
    return entry;
}

struct OptimizationSetup
{
    LegacyAntenna initial;
    std::vector<std::vector<Source>> feeds;
    mao_detail::MaoOptimizationVariables variables;
    std::vector<std::size_t> roots;
    std::vector<std::size_t> independent;
    std::vector<OptimizationAxis> axes;
};

OptimizationSetup prepare_optimization(const MaoDocument& document, std::size_t probe_limit)
{
    const auto& variables = document.variables;
    const auto& targets = document.targets;
    if (variables.empty() || variables.size() > max_mao_variables || targets.bands.size() > max_mao_bands
        || probe_limit == 0 || probe_limit > max_mao_optimization_probes)
    {
        invalid("Invalid optimization variable, band or probe count");
    }

    mao_detail::validate_targets(targets, document.antenna.model.wires.size());
    auto initial = primary_antenna(document.antenna, targets.bands);
    std::vector<std::vector<Source>> feeds;
    const auto band_count = targets.tradeoff_enabled ? targets.bands.size()
        : std::min(targets.bands.size(), std::size_t{1});

    if (band_count != 0)
    {
        feeds.reserve(band_count);
        feeds.push_back(initial.model.sources);

        for (std::size_t index = 1; index < band_count; ++index)
            feeds.push_back(band_sources(targets.bands[index]));
    }

    mao_detail::MaoOptimizationVariables variable_fields(initial, variables);
    OptimizationSetup setup{std::move(initial), std::move(feeds), std::move(variable_fields),
        std::vector<std::size_t>(variables.size()), {}, {}};
    std::set<std::tuple<MaoVariableType, std::int32_t, std::int32_t>> fields;

    for (std::size_t index = 0; index < variables.size(); ++index)
    {
        const auto& variable = variables[index];
        const double current = setup.variables.value(setup.initial, variable);
        if (!fields.emplace(variable.type, variable.position, variable.subposition).second)
            invalid("An optimization variable is defined more than once");

        if (variable.type == MaoVariableType::wire && variable.subposition == 4 && current <= 0.0)
            invalid("Radius optimization requires a wire with a positive solid radius");

        std::size_t root = index;
        for (std::size_t depth = 0; variables[root].link != -1; ++depth)
        {
            if (depth == variables.size())
                invalid("Optimization variable links contain a cycle");

            root = link_index(variables[root].link, variables.size());
        }

        setup.roots[index] = root;
        if (root != index)
        {
            if (!std::isfinite(variable.step) || (variable.link >= 0 && (variable.link >> 16) == 8 && variable.step == 0.0))
                invalid("Invalid optimization variable link operand");

            continue;
        }

        const auto valid_bound = [&](std::uint16_t mode, double fixed)
        {
            return (mode & variable_bound) ? static_cast<std::size_t>(mode & bound_index_mask) < variables.size()
                                           : std::isfinite(fixed);
        };
        if (!valid_bound(variable.minimum_mode, variable.minimum) || !valid_bound(variable.maximum_mode, variable.maximum)
            || !std::isfinite(variable.step) || variable.step <= 0.0)
        {
            invalid("Invalid optimization variable step or bound");
        }

        setup.independent.push_back(index);
        setup.axes.push_back({current, document.absolute_pitch ? variable.step : std::abs(current * (variable.step / 100.0))});
    }

    return setup;
}

bool valid_variable_value(const MaoVariable& variable, double value)
{
    return std::isfinite(value)
        && (variable.type != MaoVariableType::frequency || value > 0.0)
        && (variable.type != MaoVariableType::wire || variable.subposition != 4 || value > 0.0);
}

std::optional<LegacyAntenna> apply_values(LegacyAntenna candidate,
    const mao_detail::MaoOptimizationVariables& fields, std::span<const MaoVariable> variables,
    std::span<const double> values)
{
    for (std::size_t index = 0; index < variables.size(); ++index)
        fields.set(candidate, variables[index], values[index]);

    for (std::size_t index = 0; index < variables.size(); ++index)
    {
        if (!fields.matches(candidate, variables[index], values[index]))
            return std::nullopt;
    }

    return candidate;
}

std::optional<LegacyAntenna> make_candidate(const OptimizationSetup& setup,
    std::span<const MaoVariable> variables, std::span<const double> coordinates, std::span<double> values)
{
    for (std::size_t axis = 0; axis < setup.independent.size(); ++axis)
        values[setup.independent[axis]] = coordinates[axis];

    for (std::size_t index = 0; index < variables.size(); ++index)
    {
        const auto root = setup.roots[index];

        if (root != index)
            values[index] = linked_value(variables[index], values[root]);

        if (!valid_variable_value(variables[index], values[index]))
            return std::nullopt;
    }

    for (const auto index : setup.independent)
    {
        const auto& variable = variables[index];

        if (values[index] < bound(variable.minimum_mode, variable.minimum, values)
            || values[index] > bound(variable.maximum_mode, variable.maximum, values))
        {
            return std::nullopt;
        }
    }

    return apply_values(setup.initial, setup.variables, variables, values);
}

} // namespace

LegacyAntenna reconstruct_mao_trial(const MaoDocument& document,
    std::size_t history_index, const LegacyAntenna* original_antenna)
{
    if (history_index >= document.history.size() || document.variables.empty()
        || document.variables.size() > max_mao_variables)
    {
        invalid("Optimization history trial or variable count is invalid");
    }

    auto baseline = original_antenna ? primary_antenna(*original_antenna, document.targets.bands)
                                    : primary_antenna(document.antenna, {});
    const mao_detail::MaoOptimizationVariables fields(baseline, document.variables);
    const auto values = std::span(document.history[history_index].variable_values).first(document.variables.size());

    for (std::size_t index = 0; index < values.size(); ++index)
    {
        const auto& variable = document.variables[index];

        // Validate positions before applying values, including polar selectors.
        static_cast<void>(fields.value(baseline, variable));

        if (!valid_variable_value(variable, values[index]))
            invalid("Optimization history contains an invalid variable value");
    }

    auto candidate = apply_values(std::move(baseline), fields, document.variables, values);

    if (!candidate)
        invalid("Optimization history values conflict in the resulting geometry");

    return std::move(*candidate);
}

void validate_mao_settings(const MaoDocument& document)
{
    const auto setup = prepare_optimization(document, max_mao_optimization_probes);
    std::vector<double> coordinates;
    coordinates.reserve(setup.axes.size());

    for (const auto& axis : setup.axes)
    {
        if (!std::isfinite(axis.initial) || !std::isfinite(axis.step) || axis.step <= 0.0)
            invalid("Optimization requires a finite initial value and a positive effective step");

        coordinates.push_back(axis.initial);
    }

    std::vector<double> values(document.variables.size());

    if (!make_candidate(setup, document.variables, coordinates, values))
        invalid("Initial optimization values violate the variable constraints");
}

MaoOptimizationResult optimize_mao(const MaoDocument& document, const CalculationCallbacks& callbacks,
                                  std::size_t probe_limit)
{
    return optimize_mao(document, true, callbacks, probe_limit);
}

MaoOptimizationResult optimize_mao(const MaoDocument& document, bool fix_free_space_elevation,
                                  const CalculationCallbacks& callbacks, std::size_t probe_limit)
{
    check_cancelled(callbacks);
    const auto& variables = document.variables;
    const auto& targets = document.targets;
    const auto setup = prepare_optimization(document, probe_limit);
    const auto& feeds = setup.feeds;
    MaoOptimizationResult output;
    std::deque<MaoHistoryEntry> history;
    std::optional<MaoHistoryEntry> best;
    mao_detail::MaoBandScore best_primary_score{};
    std::vector<double> values(variables.size());
    const auto current_position = mao_detail::measures_current(targets)
        ? std::string_view(targets.current_position) : std::string_view{};
    CalculationParameters calculation;
    calculation.fix_free_space_elevation = fix_free_space_elevation;
    calculation.pattern_step_deg = document.two_degree_pattern ? 2 : 1;
    const auto measure = [&](const AntennaModel& model, double& current) -> std::optional<CalculationResult>
    {
        try
        {
            return solver_detail::calculate_antenna(model, calculation, callbacks, current_position, current);
        }
        catch (const SolverError& error)
        {
            if (best && (error.code() == SolverErrorCode::invalid_model
                         || error.code() == SolverErrorCode::preparation_failed))
            {
                return std::nullopt;
            }

            throw;
        }
    };

    const auto evaluate = [&](std::span<const double> coordinates) -> std::optional<double>
    {
        auto candidate = make_candidate(setup, variables, coordinates, values);

        if (!candidate)
            return std::nullopt;

        calculation.frequency_mhz = candidate->working_frequency_mhz;
        double current = 0.0;
        auto primary = measure(candidate->model, current);
        if (!primary)
            return std::nullopt;

        const auto primary_score = mao_detail::score_band(*primary, targets,
            candidate->model.environment.reference_resistance_ohm, current);
        double score = primary_score.score;
        auto other_band = candidate->model;
        const double band_weight = targets.weighted_bands && !feeds.empty()
            ? 1.0 / static_cast<double>(feeds.size()) : 1.0;
        for (std::size_t index = 1; index < feeds.size(); ++index)
        {
            check_cancelled(callbacks);
            other_band.sources = feeds[index];
            calculation.frequency_mhz = targets.bands[index].frequency_mhz;
            const auto secondary = measure(other_band, current);
            if (!secondary)
                return std::nullopt;

            score += mao_detail::score_band(*secondary, targets,
                other_band.environment.reference_resistance_ohm, current).score * band_weight;
        }

        if (!std::isfinite(score))
            throw SolverError(SolverErrorCode::numerical_failure, "Optimization score is not finite");

        auto entry = make_history(values, score, *primary);
        if (!best || score > best->score)
        {
            best = entry;
            best_primary_score = primary_score;
            output.document.antenna = std::move(*candidate);
            output.calculation = std::move(*primary);
        }

        if (history.size() == max_mao_history)
            history.pop_front();

        history.push_back(std::move(entry));
        return score;
    };

    const auto summary = targets.tradeoff_enabled
        ? maximize_coordinates(setup.axes, evaluate, probe_limit, callbacks.stop_token)
        : sweep_coordinates(setup.axes, evaluate, probe_limit, callbacks.stop_token);
    output.evaluations = summary.evaluations;
    output.limit_reached = summary.limit_reached;
    output.document.variables = variables;
    output.document.targets = targets;
    output.document.absolute_pitch = document.absolute_pitch;
    output.document.two_degree_pattern = document.two_degree_pattern;
    output.document.history.assign(history.begin(), history.end());
    output.original_antenna = document.antenna;

    auto& result_targets = output.document.targets;
    result_targets.gain_dbi = best->gain_dbi;
    result_targets.front_to_back_db = best->front_to_back_db;
    result_targets.resistance_ohm = best->resistance_ohm;
    result_targets.reactance_ohm = best->reactance_ohm;
    result_targets.swr = best->swr;
    result_targets.elevation_deg = best->elevation_deg;
    result_targets.score = result_targets.previous_score = result_targets.best_score = best->score;
    result_targets.best_variable_values = best->variable_values;
    result_targets.matching_value = best_primary_score.matching_value;
    result_targets.current_amperes = best_primary_score.current_amperes;

    if (!feeds.empty())
    {
        result_targets.bands.front().frequency_mhz = output.document.antenna.working_frequency_mhz;
        std::ranges::copy(output.document.antenna.model.sources, result_targets.bands.front().sources.begin());
    }

    for (std::size_t index = 0; index < variables.size(); ++index)
        output.document.variables[index].current_value = best->variable_values[index];

    for (std::size_t axis = 0; axis < setup.independent.size(); ++axis)
    {
        auto& variable = output.document.variables[setup.independent[axis]];
        variable.initial_interval = variable.interval = setup.axes[axis].step;
    }

    return output;
}

} // namespace qmmana
