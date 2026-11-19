#pragma once

#include <qmmana/core/antenna_model.h>

namespace qmmana
{

// Materialize a stack in solver copy order and reset the stack to 1 x 1.
// Retains disabled wires and loads. A valid 1 x 1 model is returned unchanged.
// Throws std::invalid_argument if the expanded document cannot be represented.
[[nodiscard]] AntennaModel expand_antenna_stack(const AntennaModel& model);

} // namespace qmmana
