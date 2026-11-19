// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba
// Derived from MMANA, orig/Main.cpp: SaveAntStrings/LoadAntStrings and
// orig/ComLib.cpp: AdjPdef, Seg2Str.
//
// MMANA is free software: you can redistribute it and/or modify it under the
// terms of the GNU Lesser General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version. Distributed WITHOUT ANY WARRANTY; without even the
// implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
// See <https://www.gnu.org/licenses/> for the license terms.

#include "maa_codec_detail.h"

#include <bit>
#include <charconv>
#include <cstdint>
#include <limits>
#include <system_error>
#include <utility>
#include <vector>

namespace qmmana
{
namespace
{

using maa_codec_detail::key;

std::string lowercase_position(std::string position)
{
    for (auto& character : position)
    {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }

    return position;
}

void check_representable(const AntennaModel& model)
{
    const auto reject = [](const std::string& field)
    {
        throw MaaError(MaaErrorCode::invalid_model, 0, field, "value cannot be preserved by the .maa format");
    };

    // These bytes are stripped by the original text reader and by parse_maa.
    if (model.name.find('\x1a') != std::string::npos || model.name.starts_with("\xef\xbb\xbf"))
        reject("name");

    if (model.comments.find_first_of("\r\x1a") != std::string::npos)
        reject("comments");
    const auto& stack = model.stack;

    if (stack.horizontal_count == 1 && stack.vertical_count == 1 && model.frequency_mhz != 0)
    {
        const double spacing = 299.8 / model.frequency_mhz;

        if (stack.horizontal_spacing_m != spacing || stack.vertical_spacing_m != spacing)
            reject("stack.spacing");
    }

    for (const auto& composite : model.composite_wires)
    {
        if (composite.sections.back().length_m != composite_remainder_length_m)
            reject("composite.remainder");
    }

    for (const auto& load : model.loads)
    {
        if (load.type != 2 && load.coefficient_count != 0)
            reject("load.coefficient_count");

        for (std::size_t index = 0; index < max_load_coefficients; ++index)
        {
            const bool used_a = load.type == 2 ? index < load.coefficient_count : (index == 0 || (load.type == 0 && index == 1));
            const bool used_b = load.type == 2 ? index < load.coefficient_count : index == 0;

            if ((!used_a && load.a[index] != missing_value) || (!used_b && load.b[index] != missing_value))
                reject("load.coefficients");
        }
    }
}

class Writer
{
public:
    Writer(const MaaDocument& document, const MaaWriteOptions& options)
        : document_(document), options_(options)
    {
    }

    std::string write()
    {
        const auto& model = document_.model;
        line(model.name);
        line("*");
        line(number(model.frequency_mhz, "frequency"));
        line("*** Wires ***");
        const auto& stack = model.stack;
        line(join({number(static_cast<double>(model.wires.size()), "wires/count"),
                   number(stack.horizontal_count, "stack/horizontal"), number(stack.vertical_count, "stack/vertical"),
                   number(stack.horizontal_spacing_m, "stack/horizontal_spacing"),
                   number(stack.vertical_spacing_m, "stack/vertical_spacing"), number(stack.vertical_direction, "stack/direction")}));

        for (std::size_t index = 0; index < model.wires.size(); ++index)
        {
            const auto& wire = model.wires[index];
            std::vector<std::string> values;
            const double coordinates[] = {wire.x1_m, wire.y1_m, wire.z1_m, wire.x2_m, wire.y2_m, wire.z2_m, wire.radius_m};

            for (std::size_t column = 0; column < 7; ++column)
                values.push_back(number(coordinates[column], key("wires", index, column)));

            if (wire.segmentation < -10000)
            {
                const auto bits = static_cast<std::uint32_t>(wire.segmentation);
                values.push_back(number(bits & 0x7fffU, key("wires", index, 7)));
                values.push_back(number((bits >> 16) & 0x7fffU, key("wires", index, 8)));
            }
            else
            {
                values.push_back(number(wire.segmentation, key("wires", index, 7)));
            }

            line(join(values));
        }

        line("*** Sources ***");
        line(join({number(static_cast<double>(model.sources.size()), "sources/count"), number(model.automatic_source_voltage, "sources/automatic")}));

        for (std::size_t index = 0; index < model.sources.size(); ++index)
        {
            const auto& source = model.sources[index];
            line(join({lowercase_position(source.position), number(source.phase_deg, key("sources", index, 1)),
                       number(source.voltage, key("sources", index, 2))}));
        }

        line("*** Loads ***");
        line(join({number(static_cast<double>(model.loads.size()), "loads/count"), number(model.loads_enabled, "loads/enabled")}));

        for (std::size_t index = 0; index < model.loads.size(); ++index)
        {
            const auto& load = model.loads[index];
            std::vector<std::string> values{lowercase_position(load.position), number(load.type, key("loads", index, 1))};

            if (load.type == 0 || load.type == 1)
            {
                values.push_back(number(load.a[0], key("loads", index, 2)));
                values.push_back(number(load.b[0], key("loads", index, 3)));

                if (load.type == 0)
                    values.push_back(number(load.a[1], key("loads", index, 4)));
            }
            else
            {
                for (std::size_t column = 0; column < load.coefficient_count; ++column)
                {
                    values.push_back(number(load.a[column], key("loads", index, 2 + 2 * column)));
                    values.push_back(number(load.b[column], key("loads", index, 3 + 2 * column)));
                }
            }

            line(join(values));
        }

        const auto& segmentation = model.segmentation;
        line("*** Segmentation ***");
        line(join({number(segmentation.dm1, "segmentation/dm1"), number(segmentation.dm2, "segmentation/dm2"),
                   number(segmentation.growth, "segmentation/growth"), number(segmentation.end_count, "segmentation/end_count")}));
        const auto& environment = model.environment;
        auto wire_loss = number(environment.wire_loss, "environment/wire_loss");

        // An empty WireRoss token suppresses RO/FBR/JXO in the legacy reader.
        // Emit a value so edits of those fields are always applied on reload.
        if (wire_loss.empty())
            wire_loss = "0";
        line("*** Environment ***");
        line(join({number(environment.type, "environment/type"), number(environment.height_m, "environment/height"),
                   wire_loss, number(environment.reference_resistance_ohm, "environment/resistance"),
                   number(environment.back_azimuth_deg, "environment/azimuth"), number(environment.back_elevation_deg, "environment/elevation"),
                   number(environment.reference_reactance_ohm, "environment/reactance")}));

        if (!model.composite_wires.empty())
        {
            line("$$$ Composite wires $$$");
            line(number(static_cast<double>(model.composite_wires.size()), "composite/count"));

            for (std::size_t index = 0; index < model.composite_wires.size(); ++index)
            {
                const auto& composite = model.composite_wires[index];
                std::vector<std::string> values{number(composite.reference_radius_m, key("composite", index, 0)),
                                                number(composite.type, key("composite", index, 1))};

                for (std::size_t column = 0; column < composite.sections.size(); ++column)
                {
                    values.push_back(number(composite.sections[column].length_m, key("composite", index, 2 + 2 * column)));
                    values.push_back(number(composite.sections[column].radius_m, key("composite", index, 3 + 2 * column)));
                }

                line(join(values));
            }
        }

        if (!model.comments.empty())
        {
            line("### Comments ###");
            output_ += model.comments;
        }

        if (options_.line_ending == MaaLineEnding::lf)
            return std::move(output_);

        std::string crlf;
        crlf.reserve(output_.size());

        for (const char ch : output_)
        {
            if (ch == '\n')
                crlf += '\r';
            crlf += ch;
        }

        return crlf;
    }

private:
    const MaaDocument& document_;
    const MaaWriteOptions& options_;
    std::string output_;

    std::string number(double value, const std::string& field) const
    {
        if (options_.preserve_expressions)
        {
            const auto found = document_.expressions.find(field);

            if (found != document_.expressions.end() && found->second.value == value)
                return found->second.expression;
        }

        char buffer[64];
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general,
                                          std::numeric_limits<double>::max_digits10);

        if (result.ec != std::errc{})
            throw MaaError(MaaErrorCode::invalid_model, 0, field, "cannot format number");

        return std::string(buffer, result.ptr);
    }

    static std::string join(const std::vector<std::string>& values)
    {
        std::string result;
        bool first = true;

        for (const auto& value : values)
        {
            if (!first)
                result += ',';
            first = false;
            result += value;
        }

        return result;
    }

    void line(const std::string& value)
    {
        output_ += value;
        output_ += '\n';
    }
};

} // namespace

std::string serialize_maa(const MaaDocument& document, const MaaWriteOptions& options)
{
    maa_codec_detail::check_model(document.model);
    check_representable(document.model);
    auto output = Writer(document, options).write();
    maa_codec_detail::check_text(output, options.encoding);

    if (output.size() > maa_codec_detail::max_file_bytes)
        throw MaaError(MaaErrorCode::limit_exceeded, 0, "file", "file too large");

    return output;
}

} // namespace qmmana
