#pragma once

#include <qmmana/io/maa_codec.h>

namespace qmmana
{

// Expand each row of the model, preserving expression spelling where the
// corresponding field retains its value.
[[nodiscard]] MaaDocument expand_maa_stack(const MaaDocument& document);

} // namespace qmmana
