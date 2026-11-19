#include <qmmana/io/maa_composite_profiles.h>

#include "maa_codec_detail.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace qmmana
{
namespace
{

using maa_codec_detail::key;

const CompositeWire& checked_profile(const MaaDocument& document, std::size_t row)
{
    if (row >= document.model.composite_wires.size())
        throw std::invalid_argument("Select an existing composite profile.");

    return document.model.composite_wires[row];
}

void commit(MaaDocument& document, MaaDocument candidate)
{
    const auto issues = validate_antenna_model(candidate.model);

    if (!issues.empty())
        throw std::invalid_argument(issues.front().field + ": " + issues.front().message);

    document.model = std::move(candidate.model);
    document.expressions.swap(candidate.expressions);
}

void copy_expression(const MaaDocument& source, MaaDocument& target,
                     std::size_t from_row, std::size_t from_column, std::size_t to_row, std::size_t to_column)
{
    const auto found = source.expressions.find(key("composite", from_row, from_column));

    if (found != source.expressions.end())
        target.expressions.emplace(key("composite", to_row, to_column), found->second);
}

void preserve_profile_fields(const MaaDocument& source, MaaDocument& target,
                             std::size_t from, std::size_t to, std::span<const std::size_t> original_sections)
{
    const auto& before = source.model.composite_wires[from];
    const auto& after = target.model.composite_wires[to];

    if (before.reference_radius_m == after.reference_radius_m)
        copy_expression(source, target, from, 0, to, 0);

    if (before.type == after.type)
        copy_expression(source, target, from, 1, to, 1);

    for (std::size_t index = 0; index < after.sections.size(); ++index)
    {
        const auto previous = original_sections.empty()
            ? (after.sections.size() == before.sections.size() ? index : max_composite_sections)
            : original_sections[index];

        if (previous >= before.sections.size())
            continue;

        const auto& old_section = before.sections[previous];
        const auto& new_section = after.sections[index];

        if (old_section.length_m == new_section.length_m)
            copy_expression(source, target, from, 2 + 2 * previous, to, 2 + 2 * index);

        if (old_section.radius_m == new_section.radius_m)
            copy_expression(source, target, from, 3 + 2 * previous, to, 3 + 2 * index);
    }
}

void change_wire_radius(MaaDocument& document, std::size_t index, double radius)
{
    auto& wire = document.model.wires[index];

    if (wire.radius_m != radius)
    {
        wire.radius_m = radius;
        document.expressions.erase(key("wires", index, 6));
    }
}

} // namespace

double next_composite_reference(const AntennaModel& model)
{
    if (model.composite_wires.size() >= max_composite_wires)
        throw std::invalid_argument("The composite profile limit has been reached.");

    const std::size_t maximum = model.wires.size() + model.composite_wires.size() + 1;

    for (std::size_t id = 1; id <= maximum; ++id)
    {
        const auto candidate = -static_cast<double>(id) / 1000;

        if (std::ranges::find(model.composite_wires, candidate, &CompositeWire::reference_radius_m)
                == model.composite_wires.end() &&
            std::ranges::find(model.wires, candidate, &Wire::radius_m) == model.wires.end())
            return candidate;
    }

    throw std::invalid_argument("Could not choose an unused composite reference.");
}

void set_composite_profile(MaaDocument& document, std::optional<std::size_t> profile_index,
                            CompositeWire profile, std::span<const std::size_t> original_sections)
{
    auto candidate = document;

    if (!profile_index)
    {
        candidate.model.composite_wires.push_back(std::move(profile));
        candidate.expressions.erase("composite/count");
    }
    else
    {
        const auto index = *profile_index;
        const auto& before = checked_profile(document, index);

        if (!original_sections.empty() && (original_sections.size() != profile.sections.size() ||
            std::ranges::any_of(original_sections, [&](std::size_t previous)
            {
                return previous >= before.sections.size() && previous != max_composite_sections;
            })))
            throw std::invalid_argument("Invalid composite section mapping.");

        if (before.reference_radius_m != profile.reference_radius_m)
        {
            for (std::size_t wire = 0; wire < candidate.model.wires.size(); ++wire)
                if (candidate.model.wires[wire].radius_m == before.reference_radius_m)
                    change_wire_radius(candidate, wire, profile.reference_radius_m);
        }

        candidate.model.composite_wires[index] = std::move(profile);
        const auto prefix = "composite/" + std::to_string(index) + '/';
        std::erase_if(candidate.expressions, [&](const auto& entry)
        {
            return entry.first.starts_with(prefix);
        });
        preserve_profile_fields(document, candidate, index, index, original_sections);
    }

    commit(document, std::move(candidate));
}

void remove_composite_profile(MaaDocument& document, std::size_t profile_index)
{
    const auto& selected = checked_profile(document, profile_index);

    if (std::ranges::find(document.model.wires, selected.reference_radius_m, &Wire::radius_m)
            != document.model.wires.end())
        throw std::invalid_argument("This composite profile is still assigned to a wire.");

    auto candidate = document;
    auto& profiles = candidate.model.composite_wires;
    profiles.erase(profiles.begin() + static_cast<std::ptrdiff_t>(profile_index));
    std::erase_if(candidate.expressions, [](const auto& entry)
    {
        return entry.first.starts_with("composite/");
    });

    for (std::size_t row = 0; row < profiles.size(); ++row)
        preserve_profile_fields(document, candidate, row < profile_index ? row : row + 1, row, {});

    commit(document, std::move(candidate));
}

void set_wire_profile(MaaDocument& document, std::size_t wire, std::optional<std::size_t> profile_index,
                       double uniform_radius_m)
{
    if (wire >= document.model.wires.size())
        throw std::invalid_argument("Select an existing wire.");

    if (!profile_index && (!std::isfinite(uniform_radius_m) || uniform_radius_m <= 0))
        throw std::invalid_argument("Uniform wire radius must be positive and finite.");

    const auto radius = profile_index ? checked_profile(document, *profile_index).reference_radius_m : uniform_radius_m;
    auto candidate = document;
    change_wire_radius(candidate, wire, radius);
    commit(document, std::move(candidate));
}

} // namespace qmmana
