#pragma once

#include <qmmana/core/solver.h>

#include <cstddef>
#include <optional>
#include <vector>

namespace qmmana
{

inline constexpr std::size_t max_frequency_sweep_points = 4096;

struct FrequencySweepParameters
{
    double start_mhz = 0.0;
    double stop_mhz = 0.0;
    double step_mhz = 0.0;
    // Design an L-network at this exact frequency, which may be off the grid.
    std::optional<double> matching_frequency_mhz = std::nullopt;
    bool approximate = false;
};

struct FrequencySweepPoint
{
    double frequency_mhz = 0.0;
    std::optional<float> resistance_ohm = std::nullopt;
    std::optional<float> reactance_ohm = std::nullopt;
    std::optional<double> swr = std::nullopt;
    std::optional<float> gain_dbi = std::nullopt;
    std::optional<float> front_to_back_db = std::nullopt;
    bool estimated = false;

    bool operator==(const FrequencySweepPoint&) const = default;
};

// Fill points marked estimated from the two measured points with smallest |jX|.
// Points must have positive strictly increasing frequencies. Measured points
// with finite R and jX can serve as anchors. Estimated SWR is left unset so it
// can be computed for the chosen reference impedance and matching network.
[[nodiscard]] std::vector<FrequencySweepPoint> estimate_frequency_sweep(
    std::vector<FrequencySweepPoint> points);

// Return points in ascending order on MMANA's 1 kHz grid. The start must be positive,
// the stop must exceed it, and the step must be at least 1 kHz. Each rounded
// point must be within the stop. Frequencies and steps must fit signed 32-bit kHz.
// An optional matching reference is measured first. The network uses the model's
// reference resistance and affects the reported SWR.
// Approximation measures both grid endpoints and any matching point on the grid.
// It fills the other points using the series RLC model from MMANA's CalcSim.
// Pass pattern settings through calculation. Its frequency and field samples
// are superseded by the sweep. The callbacks receive each solver's stages.
// Errors and cancellation leave no partial result.
[[nodiscard]] std::vector<FrequencySweepPoint> calculate_frequency_sweep(
    const AntennaModel& model, const FrequencySweepParameters& sweep,
    const CalculationParameters& calculation = {}, const CalculationCallbacks& callbacks = {});

} // namespace qmmana
