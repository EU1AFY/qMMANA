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
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace qmmana
{
namespace
{

using maa_codec_detail::key;

constexpr std::size_t max_line_bytes = 65536;

std::string normalize_text(std::string_view bytes)
{
    if (bytes.starts_with("\xef\xbb\xbf"))
        bytes.remove_prefix(3);
    std::string result;
    result.reserve(bytes.size());

    for (const char ch : bytes)
    {
        // CTextString ignores CR and the DOS end-of-file marker.
        if (ch != '\r' && ch != '\x1a')
            result += ch;
    }

    return result;
}

std::string_view trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);

    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
        text.remove_suffix(1);

    return text;
}

struct Record
{
    std::string_view text;
    std::size_t line;
};

class Parser
{
public:
    Parser(std::string_view bytes, const MaaReadOptions& options)
        : text_(normalize_text(bytes)), options_(options)
    {
        document_.model.environment = options.environment;
        // InitAntDef resets these even when the remaining environment is inherited.
        auto& environment = document_.model.environment;
        environment.reference_resistance_ohm = 50.0;
        environment.reference_reactance_ohm = 0.0;
        environment.back_azimuth_deg = 120;
        environment.back_elevation_deg = 60;
    }

    MaaDocument parse()
    {
        auto& model = document_.model;
        model.name = std::string(next("name").text);
        model.frequency_mhz = number(next("frequency").text, "frequency");
        parse_wires();
        parse_sources();
        parse_loads();

        if (const auto row = optional_next())
        {
            parse_segmentation(*row);

            if (const auto environment = optional_next())
                parse_environment(*environment);
        }

        while (const auto row = optional_next())
        {
            if (row->text.starts_with("###"))
            {
                model.comments = text_.substr(offset_);
                offset_ = text_.size();
            }
            else if (row->text.starts_with("$$$"))
            {
                if (composite_seen_)
                    fail(MaaErrorCode::invalid_syntax, "composite", "duplicate section");
                composite_seen_ = true;
                parse_composites();
            }
            else
            {
                fail(MaaErrorCode::invalid_syntax, "section", "unknown trailing data");
            }
        }

        return std::move(document_);
    }

private:
    std::string text_;
    const MaaReadOptions& options_;
    MaaDocument document_;
    std::size_t offset_ = 0;
    std::size_t line_ = 0;
    bool composite_seen_ = false;

    [[noreturn]] void fail(MaaErrorCode code, std::string_view field, std::string message) const
    {
        throw MaaError(code, line_, std::string(field), std::move(message));
    }

    std::optional<Record> optional_next()
    {
        while (offset_ < text_.size())
        {
            const auto end = text_.find('\n', offset_);
            const auto count = end == std::string::npos ? text_.size() - offset_ : end - offset_;
            const std::string_view row(text_.data() + offset_, count);
            offset_ += count + (end == std::string::npos ? 0U : 1U);
            ++line_;

            if (row.size() > max_line_bytes)
                fail(MaaErrorCode::limit_exceeded, "line", "line too long");

            if (!row.starts_with("*"))
                return Record{row, line_};
        }

        return std::nullopt;
    }

    Record next(std::string_view field)
    {
        const auto row = optional_next();

        if (!row)
        {
            ++line_;
            fail(MaaErrorCode::invalid_syntax, field, "unexpected end of file");
        }

        return *row;
    }

    std::vector<std::string_view> fields(
        const Record& row, std::size_t minimum, std::size_t maximum, std::string_view field)
    {
        std::vector<std::string_view> result;
        auto text = row.text;

        for (;;)
        {
            const auto comma = text.find(',');
            result.push_back(trim(text.substr(0, comma)));

            if (result.size() > maximum)
                fail(MaaErrorCode::invalid_syntax, field, "too many fields");

            if (comma == std::string_view::npos)
                break;
            text.remove_prefix(comma + 1);
        }

        if (result.size() < minimum)
            fail(MaaErrorCode::invalid_syntax, field, "missing fields");

        return result;
    }

    double number(std::string_view text, const std::string& field)
    {
        try
        {
            const double value = evaluate_expression(text, options_.expressions);
            document_.expressions[field] = {std::string(text), value};
            return value;
        }
        catch (const std::invalid_argument& error)
        {
            fail(MaaErrorCode::invalid_syntax, field, error.what());
        }
        catch (const std::out_of_range& error)
        {
            fail(MaaErrorCode::invalid_syntax, field, error.what());
        }
    }

    int integer(std::string_view text, const std::string& field, bool unsigned_value = true)
    {
        try
        {
            const int value = unsigned_value ? evaluate_unsigned_expression(text, options_.expressions)
                                             : evaluate_integer_expression(text, options_.expressions);
            document_.expressions[field] = {std::string(text), static_cast<double>(value)};
            return value;
        }
        catch (const std::invalid_argument& error)
        {
            fail(MaaErrorCode::invalid_syntax, field, error.what());
        }
        catch (const std::out_of_range& error)
        {
            fail(MaaErrorCode::invalid_syntax, field, error.what());
        }
    }

    std::size_t count(std::string_view text, std::size_t maximum, const std::string& field)
    {
        const auto value = static_cast<std::size_t>(integer(text, field));

        if (value > maximum)
            fail(MaaErrorCode::limit_exceeded, field, "storage limit exceeded");

        return value;
    }

    void parse_wires()
    {
        auto& model = document_.model;
        const auto header = fields(next("wires"), 1, 6, "wires");

        if (header.size() != 1 && header.size() != 6)
            fail(MaaErrorCode::invalid_syntax, "stack", "incomplete stack");
        const auto size = count(header[0], max_wires, "wires/count");
        auto& stack = model.stack;

        if (header.size() == 6)
        {
            stack.horizontal_count = integer(header[1], "stack/horizontal");
            stack.vertical_count = integer(header[2], "stack/vertical");
            stack.horizontal_spacing_m = number(header[3], "stack/horizontal_spacing");
            stack.vertical_spacing_m = number(header[4], "stack/vertical_spacing");
            stack.vertical_direction = integer(header[5], "stack/direction");

            if (stack.horizontal_count < 1 || stack.vertical_count < 1)
            {
                stack.horizontal_count = stack.vertical_count = 1;
            }
        }

        if (stack.horizontal_count == 1 && stack.vertical_count == 1 && model.frequency_mhz != 0)
        {
            stack.horizontal_spacing_m = stack.vertical_spacing_m = 299.8 / model.frequency_mhz;
        }

        model.wires.reserve(size);

        for (std::size_t index = 0; index < size; ++index)
        {
            const auto values = fields(next("wire"), 8, 9, "wire");
            Wire wire;
            double* coordinates[] = {&wire.x1_m, &wire.y1_m, &wire.z1_m, &wire.x2_m,
                                      &wire.y2_m, &wire.z2_m, &wire.radius_m};

            for (std::size_t column = 0; column < 7; ++column)
            {
                *coordinates[column] = number(values[column], key("wires", index, column));
            }

            wire.segmentation = integer(values[7], key("wires", index, 7), false);

            if (values.size() == 9)
            {
                const int second = integer(values[8], key("wires", index, 8), false);

                if (second != 0)
                {
                    const auto first_abs = wire.segmentation < 0 ? -static_cast<std::int64_t>(wire.segmentation)
                                                               : static_cast<std::int64_t>(wire.segmentation);
                    const auto second_abs = second < 0 ? -static_cast<std::int64_t>(second) : static_cast<std::int64_t>(second);

                    if (first_abs > 32767 || second_abs > 32767)
                        fail(MaaErrorCode::limit_exceeded, "wire/SEG", "DM exceeds 15 bits");
                    const auto bits = 0x80000000U | static_cast<std::uint32_t>(first_abs) |
                                      (static_cast<std::uint32_t>(second_abs) << 16);
                    wire.segmentation = std::bit_cast<std::int32_t>(bits);
                }
            }

            model.wires.push_back(wire);
        }
    }

    void parse_sources()
    {
        auto& model = document_.model;
        const auto header = fields(next("sources"), 1, 2, "sources");
        const auto size = count(header[0], max_sources, "sources/count");
        model.automatic_source_voltage = header.size() == 2 && integer(header[1], "sources/automatic") != 0;
        model.sources.reserve(size);

        for (std::size_t index = 0; index < size; ++index)
        {
            const auto values = fields(next("source"), 3, 3, "source");
            model.sources.push_back({std::string(values[0]), number(values[1], key("sources", index, 1)),
                                     number(values[2], key("sources", index, 2))});
        }
    }

    void parse_loads()
    {
        auto& model = document_.model;
        const auto header = fields(next("loads"), 1, 2, "loads");
        const auto size = count(header[0], max_loads, "loads/count");
        model.loads_enabled = header.size() == 2 && integer(header[1], "loads/enabled") != 0;
        model.loads.reserve(size);

        for (std::size_t index = 0; index < size; ++index)
        {
            const auto values = fields(next("load"), 2, 3 + 2 * max_load_coefficients, "load");
            Load load;
            load.position = std::string(values[0]);
            load.type = integer(values[1], key("loads", index, 1));
            const auto get = [&](std::size_t column)
            {
                return number(values[column], key("loads", index, column));
            };

            if (load.type == 0 && values.size() == 5)
            {
                load.a[0] = get(2); load.b[0] = get(3); load.a[1] = get(4);
            }
            else if (load.type == 1 && values.size() == 4)
            {
                load.a[0] = get(2); load.b[0] = get(3);
            }
            else if (load.type == 2)
            {
                for (std::size_t column = 2; column < values.size(); column += 2)
                {
                    if (values[column].empty())
                    {
                        for (std::size_t tail = column; tail < values.size(); ++tail)
                        {
                            if (!values[tail].empty())
                                fail(MaaErrorCode::invalid_syntax, "load", "data after coefficient terminator");
                        }

                        break;
                    }

                    if (column + 1 == values.size())
                        fail(MaaErrorCode::invalid_syntax, "load", "incomplete coefficient pair");

                    if (load.coefficient_count == max_load_coefficients)
                        fail(MaaErrorCode::limit_exceeded, "load", "too many coefficients");
                    load.a[load.coefficient_count] = get(column);
                    load.b[load.coefficient_count] = get(column + 1);
                    ++load.coefficient_count;
                }
            }
            else
            {
                fail(MaaErrorCode::invalid_syntax, "load", "invalid type or coefficient count");
            }

            model.loads.push_back(std::move(load));
        }
    }

    void parse_segmentation(const Record& row)
    {
        const auto values = fields(row, 3, 4, "segmentation");
        auto& segmentation = document_.model.segmentation;
        segmentation.dm1 = integer(values[0], "segmentation/dm1");
        segmentation.dm2 = integer(values[1], "segmentation/dm2");
        segmentation.growth = number(values[2], "segmentation/growth");

        if (segmentation.growth <= 1 || segmentation.growth > 3)
            segmentation.growth = 2;
        segmentation.end_count = values.size() == 4 ? integer(values[3], "segmentation/end_count") : 1;

        if (segmentation.end_count == 0)
            segmentation.end_count = 1;
    }

    void parse_environment(const Record& row)
    {
        const auto values = fields(row, 2, 7, "environment");
        auto& environment = document_.model.environment;
        environment.type = integer(values[0], "environment/type");

        if (environment.type >= 3)
            environment.type = 0;
        environment.height_m = number(values[1], "environment/height");
        environment.wire_loss = values.size() >= 3 ? integer(values[2], "environment/wire_loss") : 0;

        if (environment.wire_loss > 6)
            environment.wire_loss = 0;

        if (values.size() >= 4 && !values[2].empty() && !values[3].empty())
        {
            environment.reference_resistance_ohm = number(values[3], "environment/resistance");
            environment.back_azimuth_deg = values.size() >= 5 ? integer(values[4], "environment/azimuth") : 0;
            environment.back_elevation_deg = values.size() >= 6 ? integer(values[5], "environment/elevation") : 0;

            if (values.size() == 7 && !values[6].empty())
            {
                environment.reference_reactance_ohm = number(values[6], "environment/reactance");
            }
        }
    }

    void parse_composites()
    {
        const auto size = count(next("composite/count").text, max_composite_wires, "composite/count");
        auto& composites = document_.model.composite_wires;

        for (std::size_t index = 0; index < size; ++index)
        {
            const auto values = fields(next("composite"), 2, 3 + 2 * max_composite_sections, "composite");
            CompositeWire composite;
            composite.reference_radius_m = number(values[0], key("composite", index, 0));
            composite.type = integer(values[1], key("composite", index, 1));

            for (std::size_t column = 2; column < values.size(); column += 2)
            {
                if (values[column].empty())
                {
                    for (std::size_t tail = column; tail < values.size(); ++tail)
                    {
                        if (!values[tail].empty())
                            fail(MaaErrorCode::invalid_syntax, "composite", "data after section terminator");
                    }

                    break;
                }

                if (column + 1 == values.size())
                    fail(MaaErrorCode::invalid_syntax, "composite", "incomplete section pair");

                if (composite.sections.size() == max_composite_sections)
                    fail(MaaErrorCode::limit_exceeded, "composite", "too many sections");
                const auto length = number(values[column], key("composite", index, column));
                const auto radius = number(values[column + 1], key("composite", index, column + 1));

                if (length == 0)
                {
                    if (composite.sections.empty())
                        composite.sections.push_back({composite_remainder_length_m, radius});
                    break;
                }

                composite.sections.push_back({length, radius});
            }

            if (composite.sections.empty())
                composite.sections.push_back({composite_remainder_length_m, 0.007});
            composite.sections.back().length_m = composite_remainder_length_m;
            double previous_radius = 0.0008;

            for (auto& section : composite.sections)
            {
                if (section.radius_m == 0)
                    section.radius_m = previous_radius;
                previous_radius = section.radius_m;
            }

            composites.push_back(std::move(composite));
        }
    }
};

} // namespace

MaaDocument parse_maa(std::string_view bytes, const MaaReadOptions& options)
{
    if (bytes.size() > maa_codec_detail::max_file_bytes)
        throw MaaError(MaaErrorCode::limit_exceeded, 0, "file", "file too large");

    maa_codec_detail::check_text(bytes, options.encoding);
    return Parser(bytes, options).parse();
}

} // namespace qmmana
