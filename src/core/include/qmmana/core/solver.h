#pragma once

#include <qmmana/core/antenna_model.h>
#include <qmmana/core/solver/solver_error.h>

#include <functional>
#include <stop_token>
#include <stdexcept>

namespace qmmana
{

enum class CalculationStage
{
    preparing,
    solving,
    complete
};

struct CalculationCallbacks
{
    std::function<void(CalculationStage)> progress;
    std::function<void(std::string_view)> log;
    std::stop_token stop_token;
};

// Synchronous MININEC. All access to the original solver is serialized.
// The model and parameters are captured before the first callback. Edits by a
// callback affect subsequent calls only. Callbacks run on the calling thread.
// Do not wait for another calculation from a callback. Exceptions from
// callbacks terminate the current calculation.
// Cancellation is checked between preparation, the matrix calculation and field
// samples. A single matrix calculation is not interrupted; cancellation may wait.
[[nodiscard]] CalculationResult calculate_antenna(
    const AntennaModel& model, const CalculationParameters& parameters = {},
    const CalculationCallbacks& callbacks = {});

} // namespace qmmana
