#pragma once

#include <qmmana/core/antenna_model.h>

#include <array>
#include <complex>
#include <span>
#include <string>

namespace qmmana
{

// Export complex solver currents in one-based pulse order.
[[nodiscard]] std::string serialize_current_csv(std::span<const PulseCurrent> pulses);

// Field requests and results correspond by index. Near-field files contain
// one field type and one power level, with three RMS component rows per point.
[[nodiscard]] std::string serialize_near_field_csv(
    std::span<const NearFieldPoint> points,
    std::span<const std::array<std::complex<double>, 3>> samples);
[[nodiscard]] std::string serialize_far_field_csv(
    std::span<const FarFieldDirection> directions,
    std::span<const std::array<double, 3>> samples);

} // namespace qmmana
