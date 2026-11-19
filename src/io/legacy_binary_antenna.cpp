// Antenna block derived from MMANA WriteAntToFp/ReadAntFromFp.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#include "legacy_binary_codec_detail.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <utility>

namespace qmmana::legacy_binary
{
namespace
{

constexpr std::size_t name_size = 129;
constexpr std::size_t position_size = 9;
constexpr std::size_t wire_size = 68;
constexpr std::size_t source_size = 32;
constexpr std::size_t load_size = 216;
constexpr std::size_t profile_size = 172;

std::string read_fixed_text(Reader& reader, std::size_t size, std::string_view field)
{
    const auto bytes = reader.bytes(size, field);
    const auto end = bytes.find('\0');

    if (end == std::string_view::npos)
        reader.fail(field, "missing NUL terminator");

    return std::string(bytes.substr(0, end));
}

void write_fixed_text(Writer& writer, std::string_view text, std::size_t size, std::string_view field)
{
    if (text.size() >= size || text.find('\0') != std::string_view::npos)
        writer.fail(field, "text does not fit the fixed string field");

    writer.bytes(text, field);
    writer.zeros(size - text.size(), field);
}

bool contains_a(const Load& load, std::size_t index)
{
    return load.type == 2 ? index < load.coefficient_count : index == 0 || (load.type == 0 && index == 1);
}

bool contains_b(const Load& load, std::size_t index)
{
    return load.type == 2 ? index < load.coefficient_count : index == 0;
}

Load read_load(Reader& reader)
{
    Load load;
    load.type = reader.i32("load.type");
    load.position = read_fixed_text(reader, position_size, "load.position");
    reader.skip(7, "load.padding_and_pulse_cache");
    const auto count = reader.count("load.coefficient_count", max_load_coefficients);
    if (load.type == 2)
        load.coefficient_count = count;

    for (std::size_t index = 0; index < max_load_coefficients; ++index)
    {
        if (contains_a(load, index))
            load.a[index] = reader.f64("load.a");
        else
            reader.skip(8, "load.inactive_a");
    }

    for (std::size_t index = 0; index < max_load_coefficients; ++index)
    {
        if (contains_b(load, index))
            load.b[index] = reader.f64("load.b");
        else
            reader.skip(8, "load.inactive_b");
    }

    return load;
}

void write_load(Writer& writer, const Load& load)
{
    writer.i32(load.type, "load.type");
    write_fixed_text(writer, load.position, position_size, "load.position");
    writer.zeros(7, "load.padding_and_pulse_cache");
    writer.count(load.type == 2 ? load.coefficient_count : 0,
                 max_load_coefficients, "load.coefficient_count");

    for (std::size_t index = 0; index < max_load_coefficients; ++index)
        writer.f64(contains_a(load, index) ? load.a[index] : missing_value, "load.a");

    for (std::size_t index = 0; index < max_load_coefficients; ++index)
        writer.f64(contains_b(load, index) ? load.b[index] : missing_value, "load.b");
}

CompositeWire read_profile(Reader& reader)
{
    CompositeWire profile;
    profile.reference_radius_m = reader.f64("profile.reference_radius");
    std::array<double, max_composite_sections> lengths{};
    std::array<double, max_composite_sections> radii{};

    for (auto& length : lengths)
        length = reader.f64("profile.length");

    for (auto& radius : radii)
        radius = reader.f64("profile.radius");

    profile.type = reader.i32("profile.type");
    for (std::size_t index = 0; index < lengths.size() && lengths[index] != 0.0; ++index)
        profile.sections.push_back({lengths[index], radii[index]});

    return profile;
}

void write_profile(Writer& writer, const CompositeWire& profile)
{
    writer.f64(profile.reference_radius_m, "profile.reference_radius");

    for (std::size_t index = 0; index < max_composite_sections; ++index)
        writer.f64(index < profile.sections.size() ? profile.sections[index].length_m : 0.0, "profile.length");

    for (std::size_t index = 0; index < max_composite_sections; ++index)
        writer.f64(index < profile.sections.size() ? profile.sections[index].radius_m : 0.0, "profile.radius");

    writer.i32(profile.type, "profile.type");
}

std::string read_comments(Reader& reader)
{
    const auto length = reader.count("comments.length", legacy_binary_max_size, 1);
    const auto bytes = reader.bytes(length, "comments");
    std::string comments;
    comments.reserve(bytes.size());

    for (std::size_t index = 0; index < bytes.size(); ++index)
    {
        const char byte = bytes[index];
        if (byte == '\r' && index + 1 < bytes.size() && bytes[index + 1] == '\n')
            continue;
        comments += byte == '\r' ? '\n' : byte;
    }

    return comments;
}

void write_comments(Writer& writer, std::string_view comments)
{
    if (comments.size() > legacy_binary_max_size)
        writer.fail("comments", "comments exceed the format limit");

    if (comments.find('\r') != std::string_view::npos)
        writer.fail("comments", "use LF for line breaks in the model");

    const auto line_breaks = static_cast<std::size_t>(std::count(comments.begin(), comments.end(), '\n'));
    const auto disk_size = comments.size() + line_breaks;
    writer.count(disk_size, legacy_binary_max_size, "comments.length");

    std::string bytes;
    bytes.reserve(disk_size);
    for (const char byte : comments)
    {
        if (byte == '\n')
            bytes += '\r';
        bytes += byte;
    }

    writer.bytes(bytes, "comments");
}

template<typename Codec>
void validate_antenna(const Codec& codec, const LegacyAntenna& antenna)
{
    if (!std::isfinite(antenna.working_frequency_mhz))
        codec.fail("working_frequency", "value must be finite");

    for (const auto& issue : validate_antenna_model(antenna.model))
    {
        // The binary name has an explicit fixed-width slot, including for names starting with '*'.
        if (issue.field != "name")
            codec.fail(issue.field, issue.message);
    }
}

} // namespace

LegacyAntenna read_antenna(Reader& reader, const Environment& defaults)
{
    LegacyAntenna antenna;
    auto& model = antenna.model;
    model.name = read_fixed_text(reader, name_size, "name");
    model.frequency_mhz = reader.f64("frequency");

    const auto wires = reader.count("wires", max_wires, wire_size);
    model.wires.reserve(wires);
    for (std::size_t index = 0; index < wires; ++index)
    {
        model.wires.push_back({reader.f64("wire.x1"), reader.f64("wire.y1"), reader.f64("wire.z1"),
                               reader.f64("wire.x2"), reader.f64("wire.y2"), reader.f64("wire.z2"),
                               reader.f64("wire.radius"), reader.i32("wire.segmentation")});
        reader.skip(8, "wire.pulse_cache");
    }

    antenna.working_frequency_mhz = reader.f64("working_frequency");
    const auto sources = reader.count("sources", max_sources, source_size);
    model.automatic_source_voltage = reader.i32("automatic_source_voltage") != 0;
    model.sources.reserve(sources);
    for (std::size_t index = 0; index < sources; ++index)
    {
        auto position = read_fixed_text(reader, position_size, "source.position");
        reader.skip(7, "source.padding_and_pulse_cache");
        const auto voltage = reader.f64("source.voltage");
        const auto phase = reader.f64("source.phase");
        model.sources.push_back({std::move(position), phase, voltage});
    }

    model.loads_enabled = reader.i32("loads_enabled") != 0;
    const auto loads = reader.count("loads", max_loads, load_size);
    model.loads.reserve(loads);
    for (std::size_t index = 0; index < loads; ++index)
        model.loads.push_back(read_load(reader));

    model.segmentation = {reader.i32("segmentation.dm1"), reader.i32("segmentation.dm2"),
                          reader.f64("segmentation.growth"), reader.i32("segmentation.end_count")};

    model.stack.vertical_direction = reader.i32("stack.vertical_direction");
    model.stack.vertical_count = reader.i32("stack.vertical_count");
    model.stack.horizontal_count = reader.i32("stack.horizontal_count");
    model.stack.vertical_spacing_m = reader.f64("stack.vertical_spacing");
    model.stack.horizontal_spacing_m = reader.f64("stack.horizontal_spacing");

    auto& env = model.environment;
    if (defaults.media.size() > max_media)
        reader.fail("environment.media", "default media exceed the format limit");
    env = defaults;
    env.type = reader.i32("environment.type");
    env.height_m = reader.f64("environment.height");
    env.wire_loss = reader.i32("environment.wire_loss");
    env.reference_resistance_ohm = reader.f64("environment.reference_resistance");
    env.reference_reactance_ohm = reader.f64("environment.reference_reactance");
    const auto back_angles = std::bit_cast<std::uint32_t>(reader.i32("environment.back_angles"));
    env.back_azimuth_deg = static_cast<int>(back_angles & 0xffffU);
    env.back_elevation_deg = static_cast<int>(back_angles >> 16U);

    const auto profiles = reader.count("profiles", max_composite_wires, profile_size);
    model.composite_wires.reserve(profiles);
    for (std::size_t index = 0; index < profiles; ++index)
        model.composite_wires.push_back(read_profile(reader));

    reader.skip((max_composite_wires - profiles) * profile_size, "inactive_profiles");
    model.comments = read_comments(reader);
    validate_antenna(reader, antenna);
    return antenna;
}

void write_antenna(Writer& writer, const LegacyAntenna& antenna)
{
    validate_antenna(writer, antenna);
    const auto& model = antenna.model;
    write_fixed_text(writer, model.name, name_size, "name");
    writer.f64(model.frequency_mhz, "frequency");

    writer.count(model.wires.size(), max_wires, "wires");
    for (const auto& wire : model.wires)
    {
        writer.f64(wire.x1_m, "wire.x1");
        writer.f64(wire.y1_m, "wire.y1");
        writer.f64(wire.z1_m, "wire.z1");
        writer.f64(wire.x2_m, "wire.x2");
        writer.f64(wire.y2_m, "wire.y2");
        writer.f64(wire.z2_m, "wire.z2");
        writer.f64(wire.radius_m, "wire.radius");
        writer.i32(wire.segmentation, "wire.segmentation");
        writer.zeros(8, "wire.pulse_cache");
    }

    writer.f64(antenna.working_frequency_mhz, "working_frequency");
    writer.count(model.sources.size(), max_sources, "sources");
    writer.i32(model.automatic_source_voltage, "automatic_source_voltage");
    for (const auto& source : model.sources)
    {
        write_fixed_text(writer, source.position, position_size, "source.position");
        writer.zeros(7, "source.padding_and_pulse_cache");
        writer.f64(source.voltage, "source.voltage");
        writer.f64(source.phase_deg, "source.phase");
    }

    writer.i32(model.loads_enabled, "loads_enabled");
    writer.count(model.loads.size(), max_loads, "loads");
    for (const auto& load : model.loads)
        write_load(writer, load);

    const auto& segmentation = model.segmentation;
    writer.i32(segmentation.dm1, "segmentation.dm1");
    writer.i32(segmentation.dm2, "segmentation.dm2");
    writer.f64(segmentation.growth, "segmentation.growth");
    writer.i32(segmentation.end_count, "segmentation.end_count");

    const auto& stack = model.stack;
    writer.i32(stack.vertical_direction, "stack.vertical_direction");
    writer.i32(stack.vertical_count, "stack.vertical_count");
    writer.i32(stack.horizontal_count, "stack.horizontal_count");
    writer.f64(stack.vertical_spacing_m, "stack.vertical_spacing");
    writer.f64(stack.horizontal_spacing_m, "stack.horizontal_spacing");

    const auto& env = model.environment;
    writer.i32(env.type, "environment.type");
    writer.f64(env.height_m, "environment.height");
    writer.i32(env.wire_loss, "environment.wire_loss");
    writer.f64(env.reference_resistance_ohm, "environment.reference_resistance");
    writer.f64(env.reference_reactance_ohm, "environment.reference_reactance");
    const auto back_angles = static_cast<std::uint32_t>(env.back_azimuth_deg)
        | (static_cast<std::uint32_t>(env.back_elevation_deg) << 16U);
    writer.i32(std::bit_cast<std::int32_t>(back_angles), "environment.back_angles");

    writer.count(model.composite_wires.size(), max_composite_wires, "profiles");
    for (const auto& profile : model.composite_wires)
        write_profile(writer, profile);

    writer.zeros((max_composite_wires - model.composite_wires.size()) * profile_size, "inactive_profiles");
    write_comments(writer, model.comments);
}

} // namespace qmmana::legacy_binary
