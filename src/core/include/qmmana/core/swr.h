#pragma once

namespace qmmana
{

inline constexpr double missing_value = 1.0e-99;
inline constexpr double swr_limit = 99999.9;

// Port of CalcSWR from orig/ComLib.cpp. Preserves its missing-data marker,
// saturation value and arithmetic. Callers validate finite passive impedances:
// load_resistance >= 0 and reference_resistance > 0 (all values in ohms).
// Extremely large inputs can still produce a non-finite arithmetic result.
[[nodiscard]] double calculate_swr(
    double load_resistance,
    double load_reactance,
    double reference_resistance = 50.0,
    double reference_reactance = 0.0) noexcept;

} // namespace qmmana
