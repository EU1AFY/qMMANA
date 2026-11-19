#pragma once

#include <qmmana/core/antenna_model.h>

namespace qmmana::antenna_stack_detail
{

// Called with validated counts. Increment offsets in the original order to
// keep the same endpoint coordinates and exact junctions as the solver.
template<class Visitor>
void visit_copies(const Stack& stack, Visitor visit)
{
    double z = 0;

    if (stack.vertical_count > 1 && stack.vertical_direction != 1)
    {
        z = -(stack.vertical_count - 1) * stack.vertical_spacing_m;

        if (stack.vertical_direction == 0)
            z /= 2;
    }

    for (int row = 0; row < stack.vertical_count; ++row, z += stack.vertical_spacing_m)
    {
        double y = -((stack.horizontal_count - 1) * stack.horizontal_spacing_m) / 2;

        for (int column = 0; column < stack.horizontal_count; ++column, y += stack.horizontal_spacing_m)
            visit(y, z);
    }
}

[[nodiscard]] Wire translate_wire(Wire wire, double y, double z);
[[nodiscard]] std::string offset_position(std::string_view position, int offset);

} // namespace qmmana::antenna_stack_detail
