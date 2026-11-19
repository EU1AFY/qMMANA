#pragma once

#include <qmmana/core/antenna_model.h>

namespace qmmana
{

// Expand a profile on one base wire as MININEC does before dividing the
// sections into solver segments. Does not use or change solver state.
// The supplied profile may be previewed before assigning it to the wire.
[[nodiscard]] std::vector<Wire> preview_composite_wire(
    const Wire& wire, const CompositeWire& profile, const Segmentation& segmentation, double frequency_mhz);

} // namespace qmmana
