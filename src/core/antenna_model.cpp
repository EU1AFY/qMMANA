// Model contracts derived from MMANA ComLib.h/Main.cpp.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba.
// MMANA is distributed under the GNU LGPL, version 3 or later.
#include <qmmana/core/antenna_model.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace qmmana
{
namespace
{

bool is_digit(char character) noexcept
{
    return character >= '0' && character <= '9';
}

bool read_number(std::string_view text, std::size_t& offset,
                 std::size_t limit, std::size_t& value) noexcept
{
    const auto beginning = offset;
    value = 0;

    while (offset < text.size() && is_digit(text[offset]))
    {
        const auto digit = static_cast<std::size_t>(text[offset] - '0');

        if (value > limit / 10 || (value == limit / 10 && digit > limit % 10))
        {
            return false;
        }

        value = value * 10 + digit;
        ++offset;
    }

    return offset != beginning;
}

bool position_wire(std::string_view text, std::size_t wire_count,
                   std::size_t& wire_number) noexcept
{
    wire_number = 0;

    if (text.empty() || text.size() > 8)
    {
        return false;
    }

    std::size_t offset = 0;
    std::size_t number = 0;

    if (is_digit(text.front()))
    {
        return read_number(text, offset, max_pulses, number)
            && offset == text.size() && number != 0;
    }

    if (text.front() != 'W' && text.front() != 'w')
    {
        return false;
    }

    ++offset;

    if (!read_number(text, offset, wire_count, number) || number == 0)
    {
        return false;
    }

    wire_number = number;

    if (offset == text.size())
    {
        return true;
    }

    const char anchor = text[offset++];

    if (anchor != 'C' && anchor != 'c' && anchor != 'B' && anchor != 'b'
        && anchor != 'E' && anchor != 'e')
    {
        return false;
    }

    if (offset == text.size())
    {
        return true;
    }

    if (text[offset] == '+' || text[offset] == '-')
    {
        ++offset;
    }

    return read_number(text, offset, max_pulses, number) && offset == text.size();
}

std::string indexed(std::string_view field, std::size_t index)
{
    return std::string(field) + '[' + std::to_string(index) + ']';
}

bool exceeds_stack_limit(std::size_t count, std::size_t limit, int horizontal, int vertical)
{
    if (count == 0 || horizontal < 1 || vertical < 1)
    {
        return false;
    }

    const auto h = static_cast<std::size_t>(horizontal);
    const auto v = static_cast<std::size_t>(vertical);
    // Division keeps even externally supplied INT_MAX counts free of overflow.
    return count > limit || h > limit / count || v > limit / (count * h);
}

} // namespace

bool is_valid_position(std::string_view position, std::size_t wire_count) noexcept
{
    std::size_t wire_number = 0;
    return position_wire(position, wire_count, wire_number);
}

std::vector<ModelIssue> validate_antenna_model(const AntennaModel& model, ValidationMode mode)
{
    std::vector<ModelIssue> issues;
    const bool calculation = mode == ValidationMode::calculation;
    const auto add = [&issues](std::string field, std::string message)
    {
        issues.push_back({std::move(field), std::move(message)});
    };

    const auto finite = [&add](double value, const std::string& field)
    {
        if (!std::isfinite(value))
        {
            add(field, "Value must be finite.");
        }
    };

    const auto limit = [&add](std::size_t count, std::size_t maximum, std::string field)
    {
        if (count > maximum)
        {
            add(std::move(field), "Count exceeds the original format limit.");
        }
    };

    if (model.name.find_first_of("\r\n\0", 0, 3) != std::string::npos)
    {
        add("name", "Name must occupy one text line without NUL bytes.");
    }

    if (model.name.size() > 128)
    {
        add("name", "Name exceeds the original 128-byte limit.");
    }

    if (!model.name.empty() && model.name.front() == '*')
    {
        add("name", "Name must not start with the format's comment marker.");
    }

    if (model.comments.find('\0') != std::string::npos)
    {
        add("comments", "Comments must not contain NUL bytes.");
    }

    finite(model.frequency_mhz, "frequency_mhz");

    if (calculation && model.frequency_mhz < 0)
    {
        add("frequency_mhz", "Calculation frequency must not be negative.");
    }

    limit(model.wires.size(), max_wires, "wires");
    limit(model.sources.size(), max_sources, "sources");
    limit(model.loads.size(), max_loads, "loads");
    limit(model.composite_wires.size(), max_composite_wires, "composite_wires");

    for (std::size_t i = 0; i < model.composite_wires.size(); ++i)
    {
        const auto& composite = model.composite_wires[i];
        const auto field = indexed("composite_wires", i);
        finite(composite.reference_radius_m, field + ".reference_radius_m");

        if (composite.reference_radius_m >= 0)
        {
            add(field + ".reference_radius_m", "Composite reference radius must be negative.");
        }

        if (composite.type < 0 || composite.type > 3)
        {
            add(field + ".type", "Composite type must be between 0 and 3.");
        }

        if (composite.sections.empty())
        {
            add(field + ".sections", "Composite wire requires at least one section.");
        }

        limit(composite.sections.size(), max_composite_sections, field + ".sections");

        for (std::size_t previous = 0; previous < i; ++previous)
        {
            if (model.composite_wires[previous].reference_radius_m == composite.reference_radius_m)
            {
                add(field + ".reference_radius_m", "Composite reference radius must be unique.");
                break;
            }
        }

        for (std::size_t j = 0; j < composite.sections.size(); ++j)
        {
            const auto& section = composite.sections[j];
            const auto section_field = indexed(field + ".sections", j);
            finite(section.length_m, section_field + ".length_m");
            finite(section.radius_m, section_field + ".radius_m");

            if (section.length_m <= 0)
            {
                add(section_field + ".length_m", "Composite section length must be positive.");
            }

            if (section.radius_m <= 0)
            {
                add(section_field + ".radius_m", "Composite section radius must be positive.");
            }
        }
    }

    bool has_active_wire = false;

    for (std::size_t i = 0; i < model.wires.size(); ++i)
    {
        const auto& wire = model.wires[i];
        const auto field = indexed("wires", i);
        finite(wire.x1_m, field + ".x1_m");
        finite(wire.y1_m, field + ".y1_m");
        finite(wire.z1_m, field + ".z1_m");
        finite(wire.x2_m, field + ".x2_m");
        finite(wire.y2_m, field + ".y2_m");
        finite(wire.z2_m, field + ".z2_m");
        finite(wire.radius_m, field + ".radius_m");

        if (wire.radius_m < 0 && std::none_of(
                model.composite_wires.begin(), model.composite_wires.end(),
                [&wire](const CompositeWire& definition)
                {
                    return definition.reference_radius_m == wire.radius_m;
                }))
        {
            add(field + ".radius_m", "Composite wire reference does not exist.");
        }

        if (wire.segmentation < -10000)
        {
            const auto bits = static_cast<std::uint32_t>(wire.segmentation);

            if ((bits & 0x7fffU) == 0 || ((bits >> 16U) & 0x7fffU) == 0
                || (bits & 0x8000U) != 0)
            {
                add(field + ".segmentation", "Packed segmentation requires two 15-bit densities.");
            }
        }

        if (wire.radius_m != 0)
        {
            has_active_wire = true;

            if (calculation && wire.x1_m == wire.x2_m && wire.y1_m == wire.y2_m
                && wire.z1_m == wire.z2_m)
            {
                add(field, "Active wire must have nonzero length.");
            }

            if (calculation && wire.segmentation > static_cast<int>(max_pulses))
            {
                add(field + ".segmentation", "Manual segmentation exceeds the pulse limit.");
            }
        }
    }

    if (calculation && !has_active_wire)
    {
        add("wires", "Calculation requires at least one active wire.");
    }

    if (calculation && model.sources.empty())
    {
        add("sources", "Calculation requires at least one source.");
    }

    const auto check_position = [&](std::string_view position, const std::string& field)
    {
        std::size_t wire_number = 0;

        if (!position_wire(position, model.wires.size(), wire_number))
        {
            add(field, "Position must name an existing wire or a positive pulse number.");
        }
        else if (calculation && wire_number != 0 && model.wires[wire_number - 1].radius_m == 0)
        {
            add(field, "Position refers to a disabled wire.");
        }
    };

    for (std::size_t i = 0; i < model.sources.size(); ++i)
    {
        const auto& source = model.sources[i];
        const auto field = indexed("sources", i);
        check_position(source.position, field + ".position");
        finite(source.phase_deg, field + ".phase_deg");
        finite(source.voltage, field + ".voltage");
    }

    for (std::size_t i = 0; i < model.loads.size(); ++i)
    {
        const auto& load = model.loads[i];
        const auto field = indexed("loads", i);

        // Disabled loads still need syntactically valid references in a document.
        if (model.loads_enabled || !calculation)
        {
            check_position(load.position, field + ".position");
        }

        if (load.type < 0 || load.type > 2)
        {
            add(field + ".type", "Load type must be 0, 1 or 2.");
        }

        limit(load.coefficient_count, max_load_coefficients, field + ".coefficient_count");

        for (std::size_t j = 0; j < max_load_coefficients; ++j)
        {
            finite(load.a[j], indexed(field + ".a", j));
            finite(load.b[j], indexed(field + ".b", j));
        }
    }

    const auto& segmentation = model.segmentation;
    finite(segmentation.growth, "segmentation.growth");

    if (segmentation.dm1 <= 0 || segmentation.dm2 <= 0)
    {
        add("segmentation", "Segmentation densities must be positive.");
    }

    if (segmentation.growth <= 1 || segmentation.growth > 3)
    {
        add("segmentation.growth", "Segmentation growth must be greater than 1 and at most 3.");
    }

    if (segmentation.end_count < 1)
    {
        add("segmentation.end_count", "End segment count must be positive.");
    }

    const auto& stack = model.stack;
    finite(stack.horizontal_spacing_m, "stack.horizontal_spacing_m");
    finite(stack.vertical_spacing_m, "stack.vertical_spacing_m");

    if (stack.horizontal_count < 1 || stack.vertical_count < 1)
    {
        add("stack", "Stack counts must be positive.");
    }

    if (stack.vertical_direction < 0 || stack.vertical_direction > 2)
    {
        add("stack.vertical_direction", "Vertical stack direction must be 0, 1 or 2.");
    }

    if (exceeds_stack_limit(model.wires.size(), max_wires, stack.horizontal_count, stack.vertical_count))
    {
        add("stack", "Stacked wire count exceeds the original limit.");
    }

    if (exceeds_stack_limit(model.sources.size(), max_sources, stack.horizontal_count, stack.vertical_count))
    {
        add("stack", "Stacked source count exceeds the original limit.");
    }

    if (exceeds_stack_limit(model.loads.size(), max_loads, stack.horizontal_count, stack.vertical_count))
    {
        add("stack", "Stacked load count exceeds the original limit.");
    }

    const auto& environment = model.environment;

    if (environment.type < 0 || environment.type > 2)
    {
        add("environment.type", "Environment type must be 0, 1 or 2.");
    }

    if (environment.wire_loss < 0 || environment.wire_loss > 6)
    {
        add("environment.wire_loss", "Conductor selection must be between 0 and 6.");
    }

    finite(environment.height_m, "environment.height_m");
    finite(environment.reference_resistance_ohm, "environment.reference_resistance_ohm");
    finite(environment.reference_reactance_ohm, "environment.reference_reactance_ohm");

    if (calculation && environment.reference_resistance_ohm <= 0)
    {
        add("environment.reference_resistance_ohm", "Reference resistance must be positive.");
    }

    if (environment.back_azimuth_deg < 0 || environment.back_azimuth_deg > 65535
        || environment.back_elevation_deg < 0 || environment.back_elevation_deg > 65535)
    {
        add("environment", "Back comparison angles must fit their original 16-bit fields.");
    }

    limit(environment.media.size(), max_media, "environment.media");

    if (environment.type == 2 && environment.media.empty())
    {
        add("environment.media", "Real ground requires at least one medium.");
    }

    if (environment.medium_type < 0 || environment.medium_type > 1)
    {
        add("environment.medium_type", "Medium type must be 0 or 1.");
    }

    if (environment.radial_count < 0)
    {
        add("environment.radial_count", "Radial count must not be negative.");
    }

    finite(environment.radial_radius_m, "environment.radial_radius_m");

    if (environment.radial_radius_m < 0)
    {
        add("environment.radial_radius_m", "Radial radius must not be negative.");
    }

    if (environment.pulse_limit < 1 || environment.pulse_limit > static_cast<int>(max_pulses))
    {
        add("environment.pulse_limit", "Runtime pulse limit must be between 1 and 8192.");
    }

    for (std::size_t i = 0; i < environment.media.size(); ++i)
    {
        const auto& medium = environment.media[i];
        const auto field = indexed("environment.media", i);
        finite(medium.relative_permittivity, field + ".relative_permittivity");
        finite(medium.conductivity_s_per_m, field + ".conductivity_s_per_m");
        finite(medium.boundary_m, field + ".boundary_m");
        finite(medium.height_m, field + ".height_m");

        if (calculation && (medium.relative_permittivity <= 0 || medium.conductivity_s_per_m < 0))
        {
            add(field, "Ground requires positive permittivity and nonnegative conductivity.");
        }
    }

    return issues;
}

} // namespace qmmana
