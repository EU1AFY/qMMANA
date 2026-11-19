#pragma once

#include <qmmana/core/wire_geometry.h>

#include <utility>

namespace qmmana::mao_detail
{

struct MaoOptimizationElement
{
    enum class Shape
    {
        open,
        irregular_loop,
        triangle,
        rectangle,
        diamond,
        octagon
    };

    std::vector<std::size_t> wires;
    std::vector<std::pair<std::size_t, bool>> corners;
    Shape shape = Shape::open;
    bool vertical = false;
};

} // namespace qmmana::mao_detail
