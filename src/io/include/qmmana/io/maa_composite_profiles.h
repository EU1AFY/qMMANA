#pragma once

#include <qmmana/io/maa_codec.h>

#include <optional>
#include <span>

namespace qmmana
{

[[nodiscard]] double next_composite_reference(const AntennaModel& model);

// Edits are atomic and invalid input throws std::invalid_argument. A missing
// profile index appends a definition. Renaming updates every exact wire reference.
// An explicit section map gives the old index for each new row. Use
// max_composite_sections for inserted rows.
void set_composite_profile(MaaDocument& document, std::optional<std::size_t> profile_index,
                            CompositeWire profile, std::span<const std::size_t> original_sections = {});
void remove_composite_profile(MaaDocument& document, std::size_t profile_index);

// A missing profile selects a uniform, positive wire radius.
void set_wire_profile(MaaDocument& document, std::size_t wire, std::optional<std::size_t> profile_index,
                       double uniform_radius_m = 0);

} // namespace qmmana
