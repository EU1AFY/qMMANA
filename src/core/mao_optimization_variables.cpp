// Opt1.13 variable semantics derived from MMANA ComLib.cpp (CACal and CWGroupList).
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include "mao_optimization_variables.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>

namespace qmmana::mao_detail
{
namespace
{

constexpr std::array<double Wire::*, 7> wire_fields{
    &Wire::y1_m, &Wire::z1_m, &Wire::y2_m, &Wire::z2_m, &Wire::radius_m, &Wire::x1_m, &Wire::x2_m
};
constexpr std::array<std::size_t, 7> opposite_endpoint{2, 3, 0, 1, 4, 6, 5};
constexpr std::array<std::array<double Wire::*, 3>, 2> endpoint_fields{{
    {&Wire::x1_m, &Wire::y1_m, &Wire::z1_m},
    {&Wire::x2_m, &Wire::y2_m, &Wire::z2_m}
}};
constexpr double radians_per_degree = std::numbers::pi / 180.0;
constexpr double tan_22_5 = 0.4142135623730950488;

[[noreturn]] void invalid(const char* message)
{
    throw SolverError(SolverErrorCode::invalid_parameters, message);
}

WirePoint endpoint(const Wire& wire, bool end)
{
    const auto& fields = endpoint_fields[end];
    return {wire.*fields[0], wire.*fields[1], wire.*fields[2]};
}

void set_endpoint(Wire& wire, bool end, const WirePoint& point)
{
    const auto& fields = endpoint_fields[end];

    for (std::size_t axis = 0; axis < fields.size(); ++axis)
        wire.*fields[axis] = point[axis];
}

template<class Antenna>
auto& direct_field(Antenna& antenna, const MaoVariable& variable)
{
    const auto position = static_cast<std::size_t>(variable.position);
    const auto parameter = static_cast<std::size_t>(variable.subposition);
    auto& model = antenna.model;

    switch (variable.type)
    {
    case MaoVariableType::wire:
        if (position >= model.wires.size() || parameter >= wire_fields.size())
            invalid("Invalid wire optimization variable position");

        return model.wires[position].*wire_fields[parameter];
    case MaoVariableType::height:
        if (position != 0 || parameter != 0 || model.environment.type == 0)
            invalid("Height optimization requires a ground model and position zero");

        return model.environment.height_m;
    case MaoVariableType::frequency:
        if (position != 0 || parameter != 0)
            invalid("Frequency optimization requires position zero");

        return antenna.working_frequency_mhz;
    case MaoVariableType::load:
        if (position >= model.loads.size() || parameter > 1)
            invalid("Invalid load optimization variable position");

        if (model.loads[position].type == 2 && model.loads[position].coefficient_count == 0)
            invalid("S-domain load optimization requires a stored coefficient");

        return parameter == 0 ? model.loads[position].a[0] : model.loads[position].b[0];
    case MaoVariableType::feed:
        if (position >= model.sources.size() || parameter > 1)
            invalid("Invalid feed optimization variable position");

        return parameter == 0 ? model.sources[position].phase_deg : model.sources[position].voltage;
    case MaoVariableType::stack:
        if (position != 0 || parameter > 2)
            invalid("Stack optimization requires position zero and a valid spacing selector");

        return parameter == 2 ? model.stack.vertical_spacing_m : model.stack.horizontal_spacing_m;
    case MaoVariableType::element:
    case MaoVariableType::wire_endpoint:
        break;
    }

    invalid("Unknown optimization variable type");
}

void set_cartesian(AntennaModel& model, std::size_t wire, std::size_t parameter, double value)
{
    auto& selected = model.wires[wire];
    const auto coordinate = wire_fields[parameter];
    const auto other_coordinate = wire_fields[opposite_endpoint[parameter]];
    const bool beginning = parameter == 0 || parameter == 1 || parameter == 5;
    const auto previous = endpoint(selected, !beginning);

    for (auto& item : model.wires)
    {
        if (&item == &selected)
            continue;

        if (endpoint(item, false) == previous)
            item.*(beginning ? coordinate : other_coordinate) = value;
        else if (endpoint(item, true) == previous)
            item.*(beginning ? other_coordinate : coordinate) = value;
    }

    selected.*coordinate = value;
}

std::array<double, 3> polar(const WirePoint& first, const WirePoint& last)
{
    const double x = last[0] - first[0];
    const double y = last[1] - first[1];
    const double z = last[2] - first[2];
    const double horizontal = std::hypot(x, y);
    const double azimuth = y == 0.0 ? (x < 0.0 ? 180.0 : 0.0) : std::atan2(y, x) / radians_per_degree;
    return {std::hypot(horizontal, z), azimuth, std::atan2(horizontal, z) / radians_per_degree};
}

void set_polar(AntennaModel& model, std::size_t position, std::size_t parameter, double value)
{
    const auto old_first = endpoint(model.wires[position], false);
    const auto old_last = endpoint(model.wires[position], true);
    auto spherical = polar(old_first, old_last);
    const auto quantity = parameter / 3;

    if (!std::isfinite(spherical[0]) || spherical[0] == 0.0 || spherical[quantity] == value ||
        (quantity == 0 && value <= 0.0) ||
        (quantity == 1 && std::remainder(spherical[1] - value, 360.0) == 0.0))
        return;

    const double old_length = spherical[0];
    spherical[quantity] = value;
    const double azimuth = std::remainder(spherical[1], 360.0) * radians_per_degree;
    const double zenith = std::remainder(spherical[2], 360.0) * radians_per_degree;
    const double horizontal = spherical[0] * std::sin(zenith);
    WirePoint delta{horizontal * std::cos(azimuth), horizontal * std::sin(azimuth), spherical[0] * std::cos(zenith)};

    if (quantity == 0)
    {
        const double scale = value / old_length;

        for (std::size_t axis = 0; axis < delta.size(); ++axis)
            delta[axis] = (old_last[axis] - old_first[axis]) * scale;
    }

    auto first = old_first;
    auto last = old_last;

    // Turning in azimuth keeps the original endpoint heights bit-for-bit.
    // Reconstructing them from cos(zenith) can put a ground-plane wire below ground.
    const std::size_t changed_axes = quantity == 1 ? 2 : delta.size();

    for (std::size_t axis = 0; axis < changed_axes; ++axis)
    {
        switch (parameter % 3)
        {
        case 0:
            last[axis] = first[axis] + delta[axis];
            break;
        case 1:
            first[axis] = last[axis] - delta[axis];
            break;
        case 2:
            const double center = std::midpoint(first[axis], last[axis]);
            first[axis] = center - delta[axis] / 2.0;
            last[axis] = center + delta[axis] / 2.0;
            break;
        }
    }

    for (auto& wire : model.wires)
    {
        for (const bool end : {false, true})
        {
            const auto old = endpoint(wire, end);

            if (old == old_first)
                set_endpoint(wire, end, first);
            else if (old == old_last)
                set_endpoint(wire, end, last);
        }
    }
}

std::pair<double, double> slope(const Wire& wire)
{
    const double x = wire.x2_m - wire.x1_m;
    const double y = wire.y2_m - wire.y1_m;
    const double z = wire.z2_m - wire.z1_m;
    const auto ratio = [](double numerator, double denominator)
    {
        if (numerator == 0.0)
            return 0.0;

        return denominator == 0.0 ? 1.0 : std::round(numerator / denominator * 10.0) / 10.0;
    };
    return {ratio(y, x), ratio(z, y)};
}

void classify(MaoOptimizationElement& element, const AntennaModel& model)
{
    using Shape = MaoOptimizationElement::Shape;
    std::vector<bool> visited(element.wires.size());
    visited.front() = true;
    std::vector<std::pair<std::size_t, bool>> loop{{element.wires.front(), true}};
    const auto start = endpoint(model.wires[element.wires.front()], false);

    while (loop.size() <= element.wires.size())
    {
        const auto [wire, end] = loop.back();
        const auto point = endpoint(model.wires[wire], end);

        if (point == start)
            break;

        bool found = false;

        for (std::size_t index = 0; index < element.wires.size(); ++index)
        {
            if (visited[index])
                continue;

            const auto member = element.wires[index];
            const auto& candidate = model.wires[member];
            const bool first_matches = endpoint(candidate, false) == point;

            if (!first_matches && endpoint(candidate, true) != point)
                continue;

            visited[index] = true;
            loop.emplace_back(member, first_matches);
            found = true;
            break;
        }

        if (!found)
            return;
    }

    std::pair<double, double> first_corner_slope{};

    for (std::size_t index = 0; index < loop.size(); ++index)
    {
        const auto& wire = model.wires[loop[index].first];
        element.vertical |= wire.z1_m != wire.z2_m;
        const auto direction = slope(wire);

        if (direction != slope(model.wires[loop[(index + 1) % loop.size()].first]))
        {
            if (element.corners.empty())
                first_corner_slope = direction;

            element.corners.push_back(loop[index]);
        }
    }

    switch (element.corners.size())
    {
    case 3:
        element.shape = Shape::triangle;
        break;
    case 4:
    {
        const auto [xy, yz] = first_corner_slope;
        const bool diamond = element.vertical ? (xy != 0.0 && yz != 0.0) : (xy != 0.0 && xy != 1.0);
        element.shape = diamond ? Shape::diamond : Shape::rectangle;
        break;
    }
    case 8:
        element.shape = element.vertical ? Shape::octagon : Shape::irregular_loop;
        break;
    default:
        element.shape = Shape::irregular_loop;
        break;
    }
}

std::pair<double, double> bounds(const MaoOptimizationElement& element, const AntennaModel& model, std::size_t axis)
{
    auto low = std::numeric_limits<double>::infinity();
    auto high = -low;
    const auto visit = [&](std::size_t wire, bool end)
    {
        const double point = model.wires[wire].*endpoint_fields[end][axis];
        low = std::min(low, point);
        high = std::max(high, point);
    };

    if (element.corners.empty())
    {
        for (const auto wire : element.wires)
        {
            visit(wire, false);
            visit(wire, true);
        }
    }
    else
    {
        for (const auto& [wire, end] : element.corners)
            visit(wire, end);
    }

    return {low, high};
}

double center_x(const MaoOptimizationElement& element, const AntennaModel& model)
{
    const auto [low, high] = bounds(element, model, 0);
    return std::midpoint(low, high);
}

bool regular_loop(const MaoOptimizationElement& element)
{
    return element.shape != MaoOptimizationElement::Shape::open &&
        element.shape != MaoOptimizationElement::Shape::irregular_loop;
}

std::size_t dimension_axis(const MaoOptimizationElement& element, const AntennaModel& model, std::size_t axis)
{
    const auto [low, high] = bounds(element, model, axis);
    return low == high && regular_loop(element) ? 0 : axis;
}

double extent(const MaoOptimizationElement& element, const AntennaModel& model, std::size_t axis)
{
    const auto [low, high] = bounds(element, model, dimension_axis(element, model, axis));
    return high - low;
}

double perimeter(const MaoOptimizationElement& element, const AntennaModel& model)
{
    const double width = extent(element, model, 1);
    const double height = extent(element, model, 2);

    switch (element.shape)
    {
    case MaoOptimizationElement::Shape::triangle:
        return width + 2.0 * std::hypot(height, width / 2.0);
    case MaoOptimizationElement::Shape::rectangle:
        return 2.0 * (width + height);
    case MaoOptimizationElement::Shape::diamond:
        return 2.0 * std::hypot(width, height);
    case MaoOptimizationElement::Shape::octagon:
        return 4.0 * tan_22_5 * (width + height);
    case MaoOptimizationElement::Shape::open:
    case MaoOptimizationElement::Shape::irregular_loop:
        return extent(element, model, 0);
    }

    invalid("Unknown optimization element shape");
}

void resize(AntennaModel& model, const MaoOptimizationElement& element, std::size_t axis, double size, bool all)
{
    const auto [low, high] = bounds(element, model, axis);
    const double width = high - low;

    if (width == 0.0 || size <= 0.0)
        return;

    const double factor = size / width;
    const double center = std::midpoint(low, high);
    const bool fixed_zero = low <= 0.0 && high >= 0.0;
    const double anchor = axis == 0 || (!all && !fixed_zero) ? center : 0.0;
    const auto transform = [&](double coordinate)
    {
        if (all)
            return anchor + (coordinate - anchor) * factor;

        if (coordinate <= low)
            return coordinate + (low - anchor) * (factor - 1.0);

        if (coordinate >= high)
            return coordinate + (high - anchor) * (factor - 1.0);

        return coordinate;
    };

    for (const auto member : element.wires)
    {
        auto& wire = model.wires[member];
        auto& first = wire.*endpoint_fields[false][axis];
        auto& last = wire.*endpoint_fields[true][axis];
        first = transform(first);
        last = transform(last);
    }
}

void set_perimeter(AntennaModel& model, const MaoOptimizationElement& element, double size, bool all)
{
    if (!regular_loop(element))
    {
        resize(model, element, 0, size, all);
        return;
    }

    const double measured = perimeter(element, model);

    if (measured == 0.0 || size <= 0.0)
        return;

    const auto width_axis = dimension_axis(element, model, 1);
    const auto height_axis = dimension_axis(element, model, 2);

    if (element.shape == MaoOptimizationElement::Shape::octagon)
    {
        const double edge = size / 8.0;
        const double diameter = edge / tan_22_5;
        resize(model, element, width_axis, diameter, false);
        resize(model, element, height_axis, diameter, false);
        const auto [low_y, high_y] = bounds(element, model, width_axis);
        const auto [low_z, high_z] = bounds(element, model, height_axis);
        const double center_y = std::midpoint(low_y, high_y);
        const double center_z = std::midpoint(low_z, high_z);

        for (const auto member : element.wires)
        {
            auto& wire = model.wires[member];

            for (const bool end : {false, true})
            {
                auto& y = wire.*endpoint_fields[end][width_axis];
                auto& z = wire.*endpoint_fields[end][height_axis];

                if (z == low_z || z == high_z)
                    y = center_y + (y > center_y ? edge / 2.0 : -edge / 2.0);
                else if (y == low_y || y == high_y)
                    z = center_z + (z > center_z ? edge / 2.0 : -edge / 2.0);
            }
        }

        return;
    }

    const double factor = size / measured;
    resize(model, element, width_axis, extent(element, model, 1) * factor, all);

    if (height_axis != width_axis)
        resize(model, element, height_axis, extent(element, model, 2) * factor, all);
}

void translate(AntennaModel& model, const MaoOptimizationElement& element, double distance)
{
    for (const auto member : element.wires)
    {
        auto& wire = model.wires[member];
        wire.x1_m += distance;
        wire.x2_m += distance;
    }
}

bool near_value(double value, double expected)
{
    constexpr double relative_tolerance = 1.0e-10;
    return std::isfinite(value) && std::abs(value - expected) <=
        relative_tolerance * std::max({1.0, std::abs(value), std::abs(expected)});
}

} // namespace

MaoOptimizationVariables::MaoOptimizationVariables(const LegacyAntenna& antenna,
    std::span<const MaoVariable> variables)
{
    if (std::ranges::none_of(variables, [](const MaoVariable& item) { return item.type == MaoVariableType::element; }))
        return;

    const auto& model = antenna.model;
    std::map<WirePoint, std::vector<std::size_t>> at_endpoint;

    for (std::size_t index = 0; index < model.wires.size(); ++index)
    {
        for (const bool end : {false, true})
        {
            const auto point = endpoint(model.wires[index], end);

            if (!std::ranges::all_of(point, [](double value) { return std::isfinite(value); }))
                invalid("Element optimization requires finite wire coordinates");

            at_endpoint[point].push_back(index);
        }
    }

    std::vector<bool> assigned(model.wires.size());

    for (std::size_t index = 0; index < model.wires.size(); ++index)
    {
        if (assigned[index])
            continue;

        MaoOptimizationElement element;
        element.wires.push_back(index);
        assigned[index] = true;

        for (std::size_t item = 0; item < element.wires.size(); ++item)
        {
            const auto& wire = model.wires[element.wires[item]];

            for (const bool end : {false, true})
            {
                for (const auto neighbor : at_endpoint.at(endpoint(wire, end)))
                {
                    if (!assigned[neighbor])
                    {
                        assigned[neighbor] = true;
                        element.wires.push_back(neighbor);
                    }
                }
            }
        }

        std::ranges::sort(element.wires);
        classify(element, model);
        elements_.push_back(std::move(element));
    }

    // Use the legacy ordering even when several elements share an X center.
    for (std::size_t gap = elements_.size() / 2; gap != 0; gap /= 2)
    {
        for (std::size_t index = gap; index < elements_.size(); ++index)
        {
            for (auto right = index; right >= gap; right -= gap)
            {
                const auto left = right - gap;

                if (center_x(elements_[left], model) <= center_x(elements_[right], model))
                    break;

                std::swap(elements_[left], elements_[right]);
            }
        }
    }

    if (elements_.empty())
        return;

    for (std::size_t index = 1; index < elements_.size(); ++index)
    {
        if (std::abs(center_x(elements_[index], model)) < std::abs(center_x(elements_[base_element_], model)))
            base_element_ = index;
    }

    base_x_m_ = center_x(elements_[base_element_], model);

    for (const auto& variable : variables)
    {
        if (variable.type != MaoVariableType::element)
            continue;

        const auto element = static_cast<std::size_t>(variable.position);
        const auto parameter = static_cast<std::size_t>(variable.subposition);
        const auto current = element_value(model, element, parameter);

        if (parameter == 4 && (current <= 0.0 || !std::ranges::all_of(elements_[element].wires,
            [&](std::size_t wire) { return model.wires[wire].radius_m == current; })))
        {
            invalid("Radius optimization requires a common positive radius on the element's wires");
        }

        if (parameter != 0 && parameter != 4 && parameter != 5 && current <= 0.0)
            invalid("The selected parameter has no extent on this element");
    }
}

double MaoOptimizationVariables::element_value(const AntennaModel& model, std::size_t element,
    std::size_t parameter) const
{
    if (element >= elements_.size() || parameter > 8)
        invalid("Invalid element optimization variable position");

    const auto& group = elements_[element];

    switch (parameter)
    {
    case 0:
        if (element < base_element_)
            return center_x(elements_[element + 1], model) - center_x(group, model);

        if (element == base_element_)
            return base_x_m_ - center_x(group, model);

        return center_x(group, model) - center_x(elements_[element - 1], model);
    case 1:
    case 6:
        return extent(group, model, 1);
    case 2:
    case 7:
        return extent(group, model, 2);
    case 3:
    case 8:
        return perimeter(group, model);
    case 4:
        return model.wires[group.wires.front()].radius_m;
    case 5:
        return center_x(group, model) - center_x(elements_.front(), model);
    }

    invalid("Unknown optimization element parameter");
}

void MaoOptimizationVariables::set_element(AntennaModel& model, std::size_t element, std::size_t parameter,
    double value) const
{
    const double previous = element_value(model, element, parameter);
    const auto& group = elements_[element];

    if (previous == value)
        return;

    const double delta = value - previous;

    switch (parameter)
    {
    case 0:
        for (std::size_t index = 0; index < elements_.size(); ++index)
        {
            if (element <= base_element_ && index <= element)
                translate(model, elements_[index], -delta);
            else if (element > base_element_ && index >= element)
                translate(model, elements_[index], delta);
        }
        break;
    case 1:
    case 2:
    case 6:
    case 7:
    {
        const auto axis = parameter == 1 || parameter == 6 ? 1U : 2U;
        resize(model, group, dimension_axis(group, model, axis), value, parameter >= 6);
        break;
    }
    case 3:
    case 8:
        set_perimeter(model, group, value, parameter == 8);
        break;
    case 4:
        if (value > 0.0 && std::ranges::all_of(group.wires, [&](std::size_t wire)
            { return model.wires[wire].radius_m == previous; }))
        {
            for (const auto wire : group.wires)
                model.wires[wire].radius_m = value;
        }
        break;
    case 5:
        if (element == base_element_)
        {
            for (std::size_t index = 0; index < elements_.size(); ++index)
            {
                if (index != element)
                    translate(model, elements_[index], -delta);
            }
        }
        else
            translate(model, group, delta);
        break;
    }
}

double MaoOptimizationVariables::value(const LegacyAntenna& antenna, const MaoVariable& variable) const
{
    const auto position = static_cast<std::size_t>(variable.position);
    const auto parameter = static_cast<std::size_t>(variable.subposition);

    if (variable.type == MaoVariableType::element)
        return element_value(antenna.model, position, parameter);

    if (variable.type == MaoVariableType::wire_endpoint)
    {
        if (position >= antenna.model.wires.size() || parameter >= 9)
            invalid("Invalid polar wire optimization variable position");

        const auto& wire = antenna.model.wires[position];
        return polar(endpoint(wire, false), endpoint(wire, true))[parameter / 3];
    }

    return direct_field(antenna, variable);
}

void MaoOptimizationVariables::set(LegacyAntenna& antenna, const MaoVariable& variable, double value) const
{
    const auto position = static_cast<std::size_t>(variable.position);
    const auto parameter = static_cast<std::size_t>(variable.subposition);

    if (variable.type == MaoVariableType::element)
    {
        set_element(antenna.model, position, parameter, value);
        return;
    }

    if (variable.type == MaoVariableType::wire_endpoint)
    {
        set_polar(antenna.model, position, parameter, value);
        return;
    }

    auto& field = direct_field(antenna, variable);

    if (variable.type == MaoVariableType::wire && parameter != 4)
    {
        set_cartesian(antenna.model, position, parameter, value);
        return;
    }

    if (variable.type == MaoVariableType::load && value != field)
    {
        auto& load = antenna.model.loads[position];
        auto& other = parameter == 0 ? load.b[0] : load.a[0];

        if (load.type == 0 && field != 0.0 && other != 0.0 && field != missing_value && other != missing_value)
        {
            if (value == 0.0)
                return;

            const double companion = (field / value) * other;

            if (!std::isfinite(companion))
                return;

            other = companion;
        }
    }

    if (variable.type == MaoVariableType::stack && parameter == 0)
        antenna.model.stack.vertical_spacing_m = value;

    field = value;
}

bool MaoOptimizationVariables::matches(const LegacyAntenna& antenna, const MaoVariable& variable,
    double expected) const
{
    const auto actual = value(antenna, variable);

    if (variable.type == MaoVariableType::element)
    {
        const auto parameter = variable.subposition;

        if (parameter == 4)
        {
            return expected > 0.0 && std::ranges::all_of(elements_[static_cast<std::size_t>(variable.position)].wires,
                [&](std::size_t wire) { return antenna.model.wires[wire].radius_m == expected; });
        }

        return (parameter == 0 || parameter == 5 || expected > 0.0) && near_value(actual, expected);
    }

    if (variable.type == MaoVariableType::wire_endpoint)
    {
        const auto parameter = variable.subposition;

        if (parameter >= 6)
            return near_value(actual, std::abs(std::remainder(expected, 360.0)));

        if (parameter >= 3)
            return near_value(std::remainder(actual - expected, 360.0), 0.0);

        return expected > 0.0 && near_value(actual, expected);
    }

    if (variable.type == MaoVariableType::stack && variable.subposition == 0)
        return actual == expected && antenna.model.stack.vertical_spacing_m == expected;

    return actual == expected;
}

} // namespace qmmana::mao_detail
