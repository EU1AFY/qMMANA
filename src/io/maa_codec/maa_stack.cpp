#include <qmmana/io/maa_stack.h>

#include "maa_codec_detail.h"

#include <qmmana/core/antenna_stack.h>

#include <algorithm>
#include <array>

namespace qmmana
{
namespace
{

template<class KeepColumn>
void expand_rows(MaaDocument& expanded, const MaaDocument& source, std::string_view section,
                 std::size_t old_count, std::size_t new_count, std::size_t columns, KeepColumn keep)
{
    if (old_count == new_count)
        return;

    const auto prefix = std::string(section) + '/';
    std::erase_if(expanded.expressions, [&](const auto& entry)
    {
        const std::string_view path = entry.first;

        if (!path.starts_with(prefix))
            return false;

        const auto field = path.substr(prefix.size());
        return field == "count" || (!field.empty() && field.front() >= '0' && field.front() <= '9');
    });

    for (std::size_t row = 0; row < new_count; ++row)
    {
        const auto old_row = row % old_count;

        for (std::size_t column = 0; column < columns; ++column)
        {
            if (!keep(old_row, row, column))
                continue;

            const auto old_key = maa_codec_detail::key(section, old_row, column);
            const auto entry = source.expressions.find(old_key);

            if (entry != source.expressions.end())
                expanded.expressions.emplace(maa_codec_detail::key(section, row, column), entry->second);
        }
    }
}

std::array<double, 6> wire_coordinates(const Wire& wire)
{
    return {wire.x1_m, wire.y1_m, wire.z1_m, wire.x2_m, wire.y2_m, wire.z2_m};
}

} // namespace

MaaDocument expand_maa_stack(const MaaDocument& document)
{
    MaaDocument expanded{expand_antenna_stack(document.model), document.expressions};
    const auto& source = document.model;
    const auto& result = expanded.model;

    if (source.stack.horizontal_count == 1 && source.stack.vertical_count == 1)
        return expanded;

    std::erase_if(expanded.expressions, [](const auto& entry)
    {
        return entry.first.starts_with("stack/");
    });

    // Wire radius and SEG (including both packed components) are copied as-is.
    expand_rows(expanded, document, "wires", source.wires.size(), result.wires.size(), 9,
        [&](std::size_t old_row, std::size_t row, std::size_t column)
    {
        return column >= 6 ||
            wire_coordinates(source.wires[old_row])[column] == wire_coordinates(result.wires[row])[column];
    });

    expand_rows(expanded, document, "sources", source.sources.size(), result.sources.size(), 3,
        [&](std::size_t old_row, std::size_t row, std::size_t column)
    {
        return column == 1 || (column == 2 && source.sources[old_row].voltage == result.sources[row].voltage);
    });

    expand_rows(expanded, document, "loads", source.loads.size(), result.loads.size(), 2 + 2 * max_load_coefficients,
        [](std::size_t, std::size_t, std::size_t column)
    {
        return column != 0;
    });
    return expanded;
}

} // namespace qmmana
