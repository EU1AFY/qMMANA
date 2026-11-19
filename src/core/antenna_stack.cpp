// Stack layout derived from MMANA Main.cpp: Stack/AddWireNo.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include <qmmana/core/antenna_stack.h>

#include "antenna_stack_detail.h"

#include <charconv>
#include <stdexcept>
#include <utility>

namespace qmmana::antenna_stack_detail
{

Wire translate_wire(Wire wire, double y, double z)
{
    wire.y1_m += y;
    wire.y2_m += y;
    wire.z1_m += z;
    wire.z2_m += z;
    return wire;
}

std::string offset_position(std::string_view position, int offset)
{
    if (position.empty())
        throw std::invalid_argument("Empty feed or load position");

    const bool relative = position.front() == 'W' || position.front() == 'w';
    const char* digits = position.data() + (relative ? 1 : 0);
    int number = 0;
    const auto parsed = std::from_chars(digits, position.data() + position.size(), number);

    if (parsed.ec != std::errc{})
        throw std::invalid_argument("Invalid feed or load position");

    // AddWireNo offsets both wire names and absolute pulse numbers by the
    // count of preceding input wires, including disabled ones.
    std::string shifted = relative ? std::string(1, position.front()) : std::string{};
    shifted += std::to_string(number + offset);
    shifted.append(parsed.ptr, position.data() + position.size());

    if (shifted.size() > 8)
        throw std::invalid_argument("Stacked feed or load position is too long");

    return shifted;
}

} // namespace qmmana::antenna_stack_detail

namespace qmmana
{
namespace
{

void check_document(const AntennaModel& model)
{
    const auto issues = validate_antenna_model(model);

    if (!issues.empty())
        throw std::invalid_argument(issues.front().field + ": " + issues.front().message);
}

} // namespace

AntennaModel expand_antenna_stack(const AntennaModel& model)
{
    check_document(model);
    const auto& stack = model.stack;

    if (stack.horizontal_count == 1 && stack.vertical_count == 1)
        return model;

    if (model.wires.empty())
        throw std::invalid_argument("Add a wire before expanding the stack.");

    // Validation against the wire limit bounds the product for nonempty models.
    const int copies = stack.horizontal_count * stack.vertical_count;
    const auto count = static_cast<std::size_t>(copies);
    auto expanded = model;
    expanded.wires.clear();
    expanded.sources.clear();
    expanded.loads.clear();
    expanded.wires.reserve(count * model.wires.size());
    expanded.sources.reserve(count * model.sources.size());
    expanded.loads.reserve(count * model.loads.size());

    antenna_stack_detail::visit_copies(stack, [&](double y, double z)
    {
        const auto offset = static_cast<int>(expanded.wires.size());

        for (const auto& wire : model.wires)
            expanded.wires.push_back(antenna_stack_detail::translate_wire(wire, y, z));

        for (auto source : model.sources)
        {
            source.position = antenna_stack_detail::offset_position(source.position, offset);
            source.voltage /= copies;
            expanded.sources.push_back(std::move(source));
        }

        for (auto load : model.loads)
        {
            load.position = antenna_stack_detail::offset_position(load.position, offset);
            expanded.loads.push_back(std::move(load));
        }
    });

    const double spacing = model.frequency_mhz == 0 ? 299.8 : 299.8 / model.frequency_mhz;
    expanded.stack = {1, 1, spacing, spacing, 0};
    check_document(expanded);
    return expanded;
}

} // namespace qmmana
