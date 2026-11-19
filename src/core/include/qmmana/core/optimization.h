#pragma once

#include <qmmana/core/solver.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace qmmana
{

inline constexpr std::size_t max_mao_variables = 128;
inline constexpr std::size_t max_mao_bands = 10;
inline constexpr std::size_t max_mao_history = 128;

enum class MaoVariableType : std::int32_t
{
    wire,
    element,
    load,
    height,
    frequency,
    wire_endpoint,
    feed,
    stack
};

enum class MaoMatching : std::int32_t
{
    capacitive,
    hairpin,
    target_impedance
};

struct MaoVariable
{
    MaoVariableType type = MaoVariableType::wire;
    // -1 means independent. -index-2 means negate that variable. Nonnegative
    // links have the zero-based variable index in the low 16 bits and may
    // encode add, negate-and-add, multiply, or divide in bits 16 through 19.
    std::int32_t link = -1;
    std::int32_t position = 0;
    std::int32_t subposition = 0;
    // Bit 15 selects a variable index in the other bits instead of a fixed bound.
    std::uint16_t minimum_mode = 0;
    std::uint16_t maximum_mode = 0;
    double step = 0.0;
    double maximum = 0.0;
    double minimum = 0.0;
    double initial_interval = 0.0;
    double interval = 0.0;
    double current_value = 0.0;

    bool operator==(const MaoVariable&) const = default;
};

struct MaoBand
{
    double frequency_mhz = 0.0;
    std::array<Source, 4> sources; // An empty position marks an unused source slot.

    bool operator==(const MaoBand&) const = default;
};

struct MaoTargets
{
    bool tradeoff_enabled = true;
    double gain_weight = 50.0;
    double front_to_back_weight = 50.0;
    double reactance_weight = 50.0;
    double swr_weight = 0.0;
    double elevation_weight = 0.0;
    double matching_weight = 0.0;
    double current_weight = 0.0;

    double gain_dbi = 0.0;
    double front_to_back_db = 0.0;
    double resistance_ohm = 0.0;
    double reactance_ohm = 0.0;
    double swr = 0.0;
    double elevation_deg = 0.0;
    double matching_value = 0.0;
    double score = 0.0;
    double previous_score = 0.0;
    double best_score = 0.0;
    std::array<double, max_mao_variables> best_variable_values{};

    bool weighted_bands = true;
    std::vector<MaoBand> bands;
    double maximum_gain_dbi = 100.0;
    double maximum_front_to_back_db = 25.0;
    double minimum_reactance_ohm = 0.0;
    double minimum_swr = 1.0;
    MaoMatching matching = MaoMatching::capacitive;
    double target_resistance_ohm = 50.0;
    double target_reactance_ohm = 0.0;
    bool minimize_current = false;
    std::string current_position = "w1c";
    double current_amperes = 0.0;

    bool operator==(const MaoTargets&) const = default;
};

struct MaoHistoryEntry
{
    // Only the entries corresponding to the current variable list are used.
    std::array<double, max_mao_variables> variable_values{};
    double score = 0.0;
    float gain_dbi = 0.0F;
    float front_to_back_db = 0.0F;
    float resistance_ohm = 0.0F;
    float reactance_ohm = 0.0F;
    float swr = 0.0F;
    float elevation_deg = 0.0F;
    // Original MMANA fixed-point samples in 1/256 dB, at two-degree intervals.
    std::array<std::int16_t, 180> horizontal_pattern{};
    std::array<std::int16_t, 91> vertical_pattern{};

    bool operator==(const MaoHistoryEntry&) const = default;
};

struct MaoDocument
{
    LegacyAntenna antenna;
    std::vector<MaoVariable> variables;
    MaoTargets targets;
    bool absolute_pitch = true;
    bool two_degree_pattern = true;
    std::vector<MaoHistoryEntry> history; // Oldest to newest.

    bool operator==(const MaoDocument&) const = default;
};

inline constexpr std::size_t max_mao_optimization_probes = 512;

struct MaoOptimizationResult
{
    MaoDocument document;
    CalculationResult calculation; // Best candidate at the primary frequency.
    std::size_t evaluations = 0; // Complete candidates, each evaluated in all bands.
    bool limit_reached = false;
    std::optional<LegacyAntenna> original_antenna; // Live history uses the same geometry as its search.
};

// Checks the sheet and prepares its search axes without running MININEC.
void validate_mao_settings(const MaoDocument& document);

// Reapplies recorded parameter values at the primary frequency without MININEC.
// Live runs can supply their original antenna. Imported sheets use the embedded
// antenna as the reference, matching the legacy history workflow.
[[nodiscard]] LegacyAntenna reconstruct_mao_trial(const MaoDocument& document,
    std::size_t history_index, const LegacyAntenna* original_antenna = nullptr);

// Evaluates a copy of an Opt1.13 sheet and replaces its history with this run.
// Uses weighted optimization or an independent-coordinate sweep as configured.
// A failure or cancellation leaves the input sheet untouched.
[[nodiscard]] MaoOptimizationResult optimize_mao(const MaoDocument& document,
    const CalculationCallbacks& callbacks = {}, std::size_t probe_limit = max_mao_optimization_probes);
[[nodiscard]] MaoOptimizationResult optimize_mao(const MaoDocument& document, bool fix_free_space_elevation,
    const CalculationCallbacks& callbacks, std::size_t probe_limit = max_mao_optimization_probes);

} // namespace qmmana
