#include <qmmana/core/wire_geometry.h>

#include "legacy/legacy.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <utility>

namespace qmmana
{
namespace
{

WirePoint beginning(const Wire& wire)
{
    return {wire.x1_m, wire.y1_m, wire.z1_m};
}

WirePoint ending(const Wire& wire)
{
    return {wire.x2_m, wire.y2_m, wire.z2_m};
}

void set_points(Wire& wire, const WirePoint& first, const WirePoint& last)
{
    wire = {first[0], first[1], first[2], last[0], last[1], last[2],
            wire.radius_m, wire.segmentation};
}

bool finite(const WirePoint& point)
{
    return std::all_of(point.begin(), point.end(), [](double value)
    {
        return std::isfinite(value);
    });
}

bool meets(const Wire& wire, const WirePoint& point)
{
    return beginning(wire) == point || ending(wire) == point;
}

void check_wire(const Wire& wire)
{
    const auto first = beginning(wire);
    const auto last = ending(wire);

    if (!finite(first) || !finite(last) || !std::isfinite(wire.radius_m))
        throw std::invalid_argument("Wire coordinates and radius must be finite.");

    if (wire.radius_m != 0 && (first == last ||
        !std::isfinite(std::hypot(last[0] - first[0], last[1] - first[1], last[2] - first[2]))))
        throw std::invalid_argument("An active wire must have a finite, nonzero length.");
}

std::vector<bool> selected_wires(const AntennaModel& model, std::span<const std::size_t> selection)
{
    std::vector<bool> result(model.wires.size());

    for (const auto index : selection)
    {
        if (index >= result.size())
            throw std::invalid_argument("Select an existing wire.");

        result[index] = true;
    }

    return result;
}

template<class Model, class Visitor>
void visit_positions(Model& model, Visitor visit)
{
    for (auto& source : model.sources)
        visit(source.position);

    for (auto& load : model.loads)
        visit(load.position);
}

void check_relative_positions(const AntennaModel& model)
{
    visit_positions(model, [&](const std::string& position)
    {
        if (!is_valid_position(position, model.wires.size()) ||
            (position.front() != 'W' && position.front() != 'w'))
            throw std::invalid_argument("Use wire-relative feed and load positions before editing geometry.");
    });
}

// Called after checking the position against the original model.
std::size_t wire_number(std::string_view position, std::string_view& suffix)
{
    std::size_t number = 0;
    const auto parsed = std::from_chars(position.data() + 1, position.data() + position.size(), number);
    suffix = position.substr(static_cast<std::size_t>(parsed.ptr - position.data()));
    return number - 1;
}

std::string wire_position(char prefix, std::size_t index, std::string_view suffix)
{
    return prefix + std::to_string(index + 1) + std::string(suffix);
}

void commit(AntennaModel& model, AntennaModel candidate)
{
    if (candidate == model)
        return;

    const auto issues = validate_antenna_model(candidate);

    if (!issues.empty())
        throw std::invalid_argument(issues.front().field + ": " + issues.front().message);

    model = std::move(candidate);
}

using EndpointMap = std::map<WirePoint, WirePoint>;

WirePoint moved_point(const EndpointMap& points, const WirePoint& point)
{
    const auto found = points.find(point);
    return found == points.end() ? point : found->second;
}

void check_moved_positions(const AntennaModel& original, const AntennaModel& candidate);

template<class Transform>
void transform_wires(AntennaModel& model, std::span<const std::size_t> selection,
                     bool keep_connections, Transform transform, double radius_factor = 1)
{
    const auto selected = selected_wires(model, selection);
    auto candidate = model;
    EndpointMap moved;

    for (std::size_t index = 0; index < selected.size(); ++index)
    {
        if (!selected[index])
            continue;

        auto& wire = candidate.wires[index];
        const auto first = beginning(wire);
        const auto last = ending(wire);
        set_points(wire, transform(first), transform(last));

        if (wire.radius_m > 0)
        {
            wire.radius_m *= radius_factor;

            if (wire.radius_m == 0)
                throw std::invalid_argument("Scale makes the wire radius too small.");
        }

        check_wire(wire);

        if (keep_connections)
        {
            moved.emplace(first, beginning(wire));
            moved.emplace(last, ending(wire));
        }
    }

    if (keep_connections)
    {
        for (std::size_t index = 0; index < selected.size(); ++index)
        {
            if (selected[index])
                continue;

            auto& wire = candidate.wires[index];
            const auto first = moved_point(moved, beginning(wire));
            const auto last = moved_point(moved, ending(wire));

            if (first != beginning(wire) || last != ending(wire))
            {
                set_points(wire, first, last);
                check_wire(wire);
            }
        }
    }

    if (candidate.wires != model.wires)
        check_moved_positions(model, candidate);

    commit(model, std::move(candidate));
}

std::optional<int> manual_segment_count(const Wire& wire, double frequency_mhz)
{
    if (!std::isfinite(wire.radius_m) || wire.radius_m <= 0 || wire.segmentation < 1 ||
        wire.segmentation > static_cast<int>(max_pulses) || !std::isfinite(frequency_mhz) || frequency_mhz < 0)
        return std::nullopt;

    legacy::WDEF geometry{wire.x1_m, wire.y1_m, wire.z1_m, wire.x2_m, wire.y2_m, wire.z2_m,
                          wire.radius_m, wire.segmentation};
    const double length = legacy::GetWireLen(geometry);

    if (!std::isfinite(length) || length <= 0)
        return std::nullopt;

    return legacy::manual_segment_count(wire.segmentation, length, 2 * wire.radius_m, frequency_mhz);
}

// A uniform wire's first and last pulse nodes depend on its connections to
// earlier wires. Ground and expanded geometry need additional solver context.
std::optional<std::pair<int, int>> manual_pulse_nodes(const AntennaModel& model, std::size_t index)
{
    const auto& wire = model.wires[index];
    const auto segments = manual_segment_count(wire, model.frequency_mhz);

    if (!segments || model.environment.type != 0 ||
        model.stack.horizontal_count != 1 || model.stack.vertical_count != 1)
        return std::nullopt;

    const auto earlier = std::span(model.wires).first(index);

    if (std::ranges::any_of(earlier, [](const Wire& item)
    {
        return item.radius_m < 0 || (item.radius_m > 0 && item.segmentation < 0);
    }))
        return std::nullopt;

    const auto joined = [&](const WirePoint& point)
    {
        return std::ranges::any_of(earlier, [&](const Wire& item)
        {
            return item.radius_m > 0 && meets(item, point);
        });
    };
    return std::pair{joined(beginning(wire)) ? 0 : 1,
                     joined(ending(wire)) ? *segments : *segments - 1};
}

int addressed_node(std::string_view suffix, int first_node, int last_node)
{
    const char anchor = suffix.empty() ? 'C' : suffix.front();
    int offset = 0;

    if (suffix.size() > 1)
    {
        suffix.remove_prefix(suffix[1] == '+' ? 2 : 1);
        const auto parsed = std::from_chars(suffix.data(), suffix.data() + suffix.size(), offset);

        if (parsed.ec != std::errc{} || parsed.ptr != suffix.data() + suffix.size())
            throw std::invalid_argument("Invalid feed or load pulse offset.");
    }

    const int count = last_node - first_node + 1;
    int node = first_node + offset;

    if (anchor == 'C' || anchor == 'c')
        node += count / 2;
    else if (anchor == 'E' || anchor == 'e')
        node = last_node + 1 - offset;

    return node;
}

int pulse_node(std::string_view suffix, int first_node, int last_node)
{
    const int node = addressed_node(suffix, first_node, last_node);

    if (node < first_node || node > last_node)
        throw std::invalid_argument("A feed or load addresses a pulse outside its named wire.");

    return node;
}

void check_moved_positions(const AntennaModel& original, const AntennaModel& candidate)
{
    check_relative_positions(original);

    visit_positions(original, [&](const std::string& position)
    {
        std::string_view suffix;
        const auto wire = wire_number(position, suffix);
        const auto before = manual_pulse_nodes(original, wire);
        const auto after = manual_pulse_nodes(candidate, wire);

        if (!before || !after || before == after)
            return;

        const int node = addressed_node(suffix, before->first, before->second);

        if (node >= before->first && node <= before->second)
            static_cast<void>(pulse_node(suffix, after->first, after->second));
    });
}

void check_local_position(const AntennaModel& model, std::size_t wire, std::string_view suffix)
{
    if (suffix.empty() || suffix == "C" || suffix == "c" || suffix == "B" || suffix == "b")
        return;

    const auto nodes = manual_pulse_nodes(model, wire);

    if (!nodes)
        throw std::invalid_argument("Cannot verify a feed or load pulse offset for this geometry edit.");

    static_cast<void>(pulse_node(suffix, nodes->first, nodes->second));
}

void check_local_positions(const AntennaModel& model)
{
    visit_positions(model, [&](const std::string& position)
    {
        std::string_view suffix;
        const auto wire = wire_number(position, suffix);
        check_local_position(model, wire, suffix);
    });
}

std::string beginning_position(char prefix, std::size_t index, int offset)
{
    const auto address = wire_position(prefix, index, prefix == 'w' ? "b" : "B");
    return offset == 0 ? address : address + '+' + std::to_string(offset);
}

std::string split_position(char prefix, std::size_t index, int node, int first_node,
                           int segment_count, int segments_per_part)
{
    // The solver assigns each new internal joint to the piece that begins there.
    const int part = std::min(node / segments_per_part, segment_count / segments_per_part - 1);
    const int part_first_node = part == 0 ? first_node : part * segments_per_part;
    return beginning_position(prefix, index + static_cast<std::size_t>(part), node - part_first_node);
}

} // namespace

std::vector<std::size_t> connected_wires(const AntennaModel& model, std::span<const std::size_t> selection)
{
    auto selected = selected_wires(model, selection);
    std::vector<std::size_t> members;

    for (std::size_t index = 0; index < selected.size(); ++index)
        if (selected[index])
            members.push_back(index);

    for (std::size_t current = 0; current < members.size(); ++current)
    {
        const auto& wire = model.wires[members[current]];

        if (wire.radius_m == 0)
            continue;

        for (std::size_t index = 0; index < selected.size(); ++index)
        {
            const auto& other = model.wires[index];

            if (!selected[index] && other.radius_m != 0 &&
                (meets(other, beginning(wire)) || meets(other, ending(wire))))
            {
                selected[index] = true;
                members.push_back(index);
            }
        }
    }

    std::sort(members.begin(), members.end());
    return members;
}

void move_wire_endpoint(AntennaModel& model, std::size_t wire_index, bool end,
                        const WirePoint& point, bool keep_connections)
{
    if (wire_index >= model.wires.size() || !finite(point))
        throw std::invalid_argument("Select a wire endpoint and supply finite coordinates.");

    const auto& wire = model.wires[wire_index];
    const auto old = end ? ending(wire) : beginning(wire);

    if (old == point)
        return;

    auto candidate = model;

    for (std::size_t index = 0; index < candidate.wires.size(); ++index)
    {
        auto& item = candidate.wires[index];
        const auto first = beginning(item);
        const auto last = ending(item);
        const bool move_first = (index == wire_index && !end) || (keep_connections && first == old);
        const bool move_last = (index == wire_index && end) || (keep_connections && last == old);

        if (move_first || move_last)
        {
            set_points(item, move_first ? point : first, move_last ? point : last);
            check_wire(item);
        }
    }

    check_moved_positions(model, candidate);
    commit(model, std::move(candidate));
}

void translate_wires(AntennaModel& model, std::span<const std::size_t> selection,
                     const WirePoint& delta, bool keep_connections)
{
    if (!finite(delta))
        throw std::invalid_argument("Translation must be finite.");

    transform_wires(model, selection, keep_connections, [&](WirePoint point)
    {
        for (std::size_t axis = 0; axis < point.size(); ++axis)
            point[axis] += delta[axis];

        return point;
    });
}

void rotate_wires(AntennaModel& model, std::span<const std::size_t> selection,
                  std::size_t axis, double degrees, bool keep_connections)
{
    if (axis > 2 || !std::isfinite(degrees))
        throw std::invalid_argument("Select a rotation axis and enter a finite angle.");

    const auto first = axis == 0 ? 1U : 0U;
    const auto second = axis == 2 ? 1U : 2U;
    const double normalized = std::remainder(degrees, 360.0);
    const double radians = normalized * std::numbers::pi / 180.0;
    const bool quarter_turn = std::fmod(normalized, 90.0) == 0;
    const double sine = quarter_turn ? std::round(std::sin(radians)) : std::sin(radians);
    const double cosine = quarter_turn ? std::round(std::cos(radians)) : std::cos(radians);

    transform_wires(model, selection, keep_connections, [&](WirePoint point)
    {
        const double a = point[first], b = point[second];
        point[first] = cosine * a - sine * b;
        point[second] = sine * a + cosine * b;
        return point;
    });
}

void scale_wires(AntennaModel& model, std::span<const std::size_t> selection,
                 const WirePoint& factors, double radius_factor, bool keep_connections)
{
    if (!finite(factors) || std::ranges::find(factors, 0.0) != factors.end() ||
        !std::isfinite(radius_factor) || radius_factor <= 0)
        throw std::invalid_argument("Coordinate factors must be finite and nonzero; the radius factor must be positive.");

    transform_wires(model, selection, keep_connections, [&](WirePoint point)
    {
        for (std::size_t axis = 0; axis < point.size(); ++axis)
            point[axis] *= factors[axis];

        return point;
    }, radius_factor);
}

void swap_wire_axes(AntennaModel& model, std::span<const std::size_t> selection,
                    std::size_t first, std::size_t second, bool keep_connections)
{
    if (first > 2 || second > 2)
        throw std::invalid_argument("Select two coordinate axes.");

    transform_wires(model, selection, keep_connections, [&](WirePoint point)
    {
        std::swap(point[first], point[second]);
        return point;
    });
}

void round_wire_coordinates(AntennaModel& model, std::span<const std::size_t> selection,
                            double step_m, bool keep_connections)
{
    if (!std::isfinite(step_m) || step_m <= 0)
        throw std::invalid_argument("Rounding step must be finite and positive.");

    transform_wires(model, selection, keep_connections, [&](WirePoint point)
    {
        for (auto& coordinate : point)
            coordinate = std::round(coordinate / step_m) * step_m;

        return point;
    });
}

void replace_wire_coordinates(AntennaModel& model, std::span<const std::size_t> selection,
                              std::size_t axis, double old_value, double new_value,
                              bool include_mirrored, bool keep_connections)
{
    if (axis > 3 || !std::isfinite(old_value) || !std::isfinite(new_value))
        throw std::invalid_argument("Select a coordinate and enter finite replacement values.");

    transform_wires(model, selection, keep_connections, [&](WirePoint point)
    {
        for (std::size_t index = 0; index < point.size(); ++index)
        {
            if (axis != 3 && index != axis)
                continue;

            if (point[index] == old_value)
                point[index] = new_value;
            else if (include_mirrored && point[index] == -old_value)
                point[index] = -new_value;
        }

        return point;
    });
}

void reverse_wires(AntennaModel& model, std::span<const std::size_t> selection)
{
    if (selection.empty())
        return;

    const auto selected = selected_wires(model, selection);
    check_relative_positions(model);
    auto candidate = model;

    visit_positions(candidate, [&](std::string& position)
    {
        std::string_view suffix;
        const auto index = wire_number(position, suffix);

        if (!selected[index])
        {
            check_local_position(model, index, suffix);
            return;
        }

        const auto nodes = manual_pulse_nodes(model, index);

        if (!nodes)
            throw std::invalid_argument("Reversing this wire cannot preserve its feed or load pulse. Move the reference before reversing.");

        const int old_node = pulse_node(suffix, nodes->first, nodes->second);
        position = beginning_position(position.front(), index, nodes->second - old_node);
    });

    for (std::size_t index = 0; index < selected.size(); ++index)
    {
        if (selected[index])
        {
            auto& wire = candidate.wires[index];
            set_points(wire, ending(wire), beginning(wire));

            // Beginning and end taper modes are oriented along the wire.
            if (wire.segmentation == -2)
                wire.segmentation = -3;
            else if (wire.segmentation == -3)
                wire.segmentation = -2;
        }
    }

    commit(model, std::move(candidate));
}

void append_wire_path(AntennaModel& model, std::span<const WirePoint> points, double radius_m)
{
    if (points.size() < 2 || !std::isfinite(radius_m) || radius_m <= 0)
        throw std::invalid_argument("Draw at least one segment and use a positive wire radius.");

    if (model.wires.size() > max_wires || points.size() - 1 > max_wires - model.wires.size())
        throw std::invalid_argument("The drawn path exceeds the wire limit.");

    check_relative_positions(model);
    auto candidate = model;

    for (std::size_t index = 1; index < points.size(); ++index)
    {
        Wire wire;
        wire.radius_m = radius_m;
        set_points(wire, points[index - 1], points[index]);
        check_wire(wire);
        candidate.wires.push_back(wire);
    }

    commit(model, std::move(candidate));
}

void remove_wires(AntennaModel& model, std::span<const std::size_t> selection)
{
    if (selection.empty())
        return;

    const auto selected = selected_wires(model, selection);
    check_relative_positions(model);
    auto candidate = model;
    candidate.wires.clear();
    std::vector<std::size_t> new_indices(selected.size());

    for (std::size_t index = 0; index < selected.size(); ++index)
    {
        if (selected[index])
            continue;

        new_indices[index] = candidate.wires.size();
        candidate.wires.push_back(model.wires[index]);
    }

    visit_positions(candidate, [&](std::string& position)
    {
        std::string_view suffix;
        const auto index = wire_number(position, suffix);

        if (selected[index])
            throw std::invalid_argument("A selected wire has a feed or load. Update its position before removing the wire.");

        check_local_position(model, index, suffix);

        if (new_indices[index] != index)
            position = wire_position(position.front(), new_indices[index], suffix);
    });

    check_local_positions(candidate);
    commit(model, std::move(candidate));
}

void split_wire(AntennaModel& model, std::size_t index, int parts)
{
    if (index >= model.wires.size() || parts < 2 || parts > 10)
        throw std::invalid_argument("Select one wire and split it into 2 to 10 parts.");

    const auto added = static_cast<std::size_t>(parts - 1);

    if (model.wires.size() > max_wires || added > max_wires - model.wires.size())
        throw std::invalid_argument("Splitting would exceed the wire limit.");

    const auto& original = model.wires[index];

    if (original.radius_m <= 0)
        throw std::invalid_argument("Only active wires with a constant radius can be split.");

    check_relative_positions(model);
    auto candidate = model;
    std::vector<Wire> pieces;
    const auto start = beginning(original);
    const auto stop = ending(original);
    auto first = start;
    bool internal_joint_in_use = false;

    for (int part = 1; part <= parts; ++part)
    {
        WirePoint last = stop;

        if (part != parts)
        {
            const double fraction = static_cast<double>(part) / parts;

            for (std::size_t axis = 0; axis < last.size(); ++axis)
                last[axis] = std::lerp(start[axis], stop[axis], fraction);

            internal_joint_in_use = internal_joint_in_use ||
                std::ranges::any_of(model.wires, [&](const Wire& wire)
                {
                    return wire.radius_m != 0 && meets(wire, last);
                });
        }

        auto piece = original;

        if (original.segmentation > 0)
            piece.segmentation = original.segmentation / parts + (part <= original.segmentation % parts ? 1 : 0);

        if (original.segmentation > 0 && piece.segmentation == 0)
            throw std::invalid_argument("Manual segmentation requires at least one segment per part.");

        set_points(piece, first, last);
        check_wire(piece);
        pieces.push_back(piece);
        first = last;
    }

    const auto nodes = manual_pulse_nodes(model, index);
    const int segment_count = manual_segment_count(original, model.frequency_mhz).value_or(0);
    const int segments_per_part = segment_count / parts;
    const bool can_remap = nodes && segment_count % parts == 0 && !internal_joint_in_use &&
        std::ranges::all_of(pieces, [segments_per_part, frequency_mhz = model.frequency_mhz](const Wire& piece)
        {
            return manual_segment_count(piece, frequency_mhz) == segments_per_part;
        });

    visit_positions(candidate, [&](std::string& position)
    {
        std::string_view suffix;
        const auto wire = wire_number(position, suffix);

        if (wire == index)
        {
            if (!can_remap)
                throw std::invalid_argument("This split cannot preserve the feed or load pulse. Use matching manual segment counts in free space or move the reference before splitting.");

            const int node = pulse_node(suffix, nodes->first, nodes->second);
            position = split_position(position.front(), index, node, nodes->first,
                                      segment_count, segments_per_part);
        }
        else
        {
            check_local_position(model, wire, suffix);

            if (wire > index)
                position = wire_position(position.front(), wire + added, suffix);
        }
    });

    auto slot = candidate.wires.begin() + static_cast<std::ptrdiff_t>(index);
    *slot = pieces.front();
    candidate.wires.insert(slot + 1, pieces.begin() + 1, pieces.end());
    check_local_positions(candidate);
    commit(model, std::move(candidate));
}

} // namespace qmmana
