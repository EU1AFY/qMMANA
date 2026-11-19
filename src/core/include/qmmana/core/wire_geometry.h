#pragma once

#include <qmmana/core/antenna_model.h>

#include <span>

namespace qmmana
{

using WirePoint = std::array<double, 3>;

// Indices and axes are zero-based. Edits throw std::invalid_argument when they
// cannot preserve the document's references or produce valid geometry.
[[nodiscard]] std::vector<std::size_t> connected_wires(
    const AntennaModel& model, std::span<const std::size_t> selection);
void move_wire_endpoint(AntennaModel& model, std::size_t wire, bool end,
                        const WirePoint& point, bool keep_connections);
void translate_wires(AntennaModel& model, std::span<const std::size_t> selection,
                     const WirePoint& delta, bool keep_connections);
// Positive rotations follow the original XY, XZ and YZ plane conventions.
void rotate_wires(AntennaModel& model, std::span<const std::size_t> selection,
                  std::size_t axis, double degrees, bool keep_connections);
void scale_wires(AntennaModel& model, std::span<const std::size_t> selection,
                 const WirePoint& factors, double radius_factor, bool keep_connections);
void swap_wire_axes(AntennaModel& model, std::span<const std::size_t> selection,
                    std::size_t first, std::size_t second, bool keep_connections);
void round_wire_coordinates(AntennaModel& model, std::span<const std::size_t> selection,
                            double step_m, bool keep_connections);
// Axis 3 replaces matching values on all three axes.
void replace_wire_coordinates(AntennaModel& model, std::span<const std::size_t> selection,
                              std::size_t axis, double old_value, double new_value,
                              bool include_mirrored, bool keep_connections);
void reverse_wires(AntennaModel& model, std::span<const std::size_t> selection);
void append_wire_path(AntennaModel& model, std::span<const WirePoint> points, double radius_m);
void remove_wires(AntennaModel& model, std::span<const std::size_t> selection);
void split_wire(AntennaModel& model, std::size_t wire, int parts);

} // namespace qmmana
