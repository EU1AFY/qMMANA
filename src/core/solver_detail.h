#pragma once

#include <qmmana/core/solver.h>

namespace qmmana::solver_detail
{

// An empty position omits the current measurement. A requested position
// uses the same pulse addressing as excitation and localized loads.
[[nodiscard]] CalculationResult calculate_antenna(const AntennaModel& model,
    const CalculationParameters& parameters, const CalculationCallbacks& callbacks,
    std::string_view current_position, double& current_amperes);

} // namespace qmmana::solver_detail
